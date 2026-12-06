/**
 * @file os_chapter11_acpi_rsdp.cpp
 * @brief Chapter 11.5: ACPI PM Timer Motivation, UEFI ConfigurationTable, and RSDP Validation (`osbook_day11e`) C++20 Verification
 *
 * Verifies every specification, binary layout invariant, checksum property, and boot handoff in `osbook_day11e`:
 * 1. Exact diff invariants from `osbook_day11d` -> `osbook_day11e` (8 files, +115 / -18 lines).
 * 2. Why LAPIC timer alone cannot measure wall-clock seconds across heterogeneous bus frequencies (24MHz..1GHz),
 *    motivating the fixed 3.579545 MHz ACPI PM Timer.
 * 3. UEFI `EFI_GUID` (16B) & `EFI_CONFIGURATION_TABLE` (24B) scan for `gEfiAcpiTableGuid` (ACPI 2.0+),
 *    contrast with `gEfiAcpi10TableGuid` and Legacy BIOS 0xE0000..0xFFFFF scan.
 * 4. Packed 36-byte `acpi::RSDP` layout (`sizeof == 36`, `alignof == 1`, all 9 `offsetof` checks),
 *    contrasted with unpacked struct (`sizeof == 40`, 4B tail padding) and `XSDT` offset-36 unaligned entries.
 * 5. `SumBytes<T>` template + explicit specialization `SumBytes<uint8_t>`, 8-bit modular checksum math,
 *    and `RSDP::IsValid()` fault injections (bad signature, NUL vs space, revision != 2, 20B fail, 36B fail,
 *    and compensating +1/-1 double-byte error demonstrating additive checksum limitation).
 * 6. `acpi::Initialize()` and System V AMD64 ABI 3-argument handoff (`RDI`, `RSI`, `RDX`) through `KernelMain`.
 */

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::study::ch11_5 {

// =============================================================================
// 1. MikanOS `osbook_day11d` -> `osbook_day11e` Diff Invariants
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
};

constexpr std::array<DiffEntry, 8> kDay11eDiffs{{
    {"MikanLoaderPkg/Loader.inf", 3, 0},
    {"MikanLoaderPkg/Main.c", 14, 2},
    {"kernel/Makefile", 1, 1},
    {"kernel/acpi.hpp", 29, 0},
    {"kernel/acpi.cpp", 60, 0},
    {"kernel/main.cpp", 8, 5},
    {"kernel/timer.cpp", 0, 4},
    {"kernel/timer.hpp", 0, 6},
}};

// =============================================================================
// 2. UEFI GUID & ConfigurationTable Lookup Model (`MikanLoaderPkg/Main.c`)
// =============================================================================

struct EfiGuid {
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    std::array<uint8_t, 8> data4;

    constexpr bool operator==(const EfiGuid& rhs) const noexcept = default;
};

static_assert(sizeof(EfiGuid) == 16);
static_assert(alignof(EfiGuid) == 4);

// UEFI Spec: EFI_ACPI_20_TABLE_GUID / gEfiAcpiTableGuid
inline constexpr EfiGuid kEfiAcpiTableGuid{
    0x8868e871u, 0xe4f1u, 0x11d3u, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};

// UEFI Spec: EFI_ACPI_TABLE_GUID (ACPI 1.0)
inline constexpr EfiGuid kEfiAcpi10TableGuid{
    0xeb9d2d30u, 0x2d88u, 0x11d3u, {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};

// Sample unrelated GUIDs present in UEFI SystemTable->ConfigurationTable
inline constexpr EfiGuid kEfiSmbios3TableGuid{
    0xf2fd1544u, 0x9794u, 0x4a2cu, {0x99, 0x2e, 0xe5, 0xbb, 0xcf, 0x20, 0xe3, 0x94}};

inline constexpr EfiGuid kEfiFileInfoGuid{
    0x09576e92u, 0x6d3fu, 0x11d2u, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};

struct EfiConfigurationTable {
    EfiGuid vendor_guid;
    const void* vendor_table;
};

static_assert(sizeof(EfiConfigurationTable) == 24);
static_assert(alignof(EfiConfigurationTable) == 8);

[[nodiscard]] const void* FindAcpiTable(
    std::span<const EfiConfigurationTable> config_tables,
    const EfiGuid& target_guid = kEfiAcpiTableGuid) noexcept {
    for (const auto& entry : config_tables) {
        if (entry.vendor_guid == target_guid) {
            return entry.vendor_table;
        }
    }
    return nullptr;
}

// =============================================================================
// 3. MikanOS `acpi.hpp` / `acpi.cpp` Faithful Host Model (`osbook_day11e`)
// =============================================================================

namespace {

template <typename T>
uint8_t SumBytes(const T* data, std::size_t bytes) noexcept {
    return SumBytes(reinterpret_cast<const uint8_t*>(data), bytes);
}

template <>
uint8_t SumBytes<uint8_t>(const uint8_t* data, std::size_t bytes) noexcept {
    uint8_t sum = 0;
    for (std::size_t i = 0; i < bytes; ++i) {
        sum = static_cast<uint8_t>(sum + data[i]);
    }
    return sum;
}

/** @brief Modern C++20 std::span cross-check for bytewise modular sum. */
[[nodiscard]] uint8_t SumBytesSpan(std::span<const std::byte> data) noexcept {
    uint8_t sum = 0;
    for (const std::byte b : data) {
        sum = static_cast<uint8_t>(sum + std::to_integer<uint8_t>(b));
    }
    return sum;
}

}  // namespace

struct RSDP {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    char reserved[3];

    [[nodiscard]] bool IsValid(std::string* reason = nullptr) const noexcept;
} __attribute__((packed));

static_assert(sizeof(RSDP) == 36, "ACPI 2.0+ RSDP must be exactly 36 bytes");
static_assert(alignof(RSDP) == 1, "__attribute__((packed)) gives 1-byte alignment");
static_assert(offsetof(RSDP, signature) == 0);
static_assert(offsetof(RSDP, checksum) == 8);
static_assert(offsetof(RSDP, oem_id) == 9);
static_assert(offsetof(RSDP, revision) == 15);
static_assert(offsetof(RSDP, rsdt_address) == 16);
static_assert(offsetof(RSDP, length) == 20);
static_assert(offsetof(RSDP, xsdt_address) == 24);
static_assert(offsetof(RSDP, extended_checksum) == 32);
static_assert(offsetof(RSDP, reserved) == 33);

/** @brief Counterexample: RSDP missing `__attribute__((packed))` gains 4B tail padding! */
struct UnpackedRSDP {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    char reserved[3];
};

static_assert(sizeof(UnpackedRSDP) == 40, "Unpacked RSDP inflates to 40 bytes (4B tail padding)");
static_assert(alignof(UnpackedRSDP) == 8);

/** @brief Preview of ACPI DescriptionHeader & XSDT alignment trap (Chapter 12.1). */
struct DescriptionHeader {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed));

static_assert(sizeof(DescriptionHeader) == 36);

struct XsdtPreview {
    DescriptionHeader header;
    uint64_t first_entry;
} __attribute__((packed));

static_assert(offsetof(XsdtPreview, first_entry) == 36, "XSDT entries start at offset 36 (36 % 8 == 4, unaligned!)");

bool RSDP::IsValid(std::string* reason) const noexcept {
    if (std::strncmp(this->signature, "RSD PTR ", 8) != 0) {
        if (reason) *reason = "invalid signature";
        return false;
    }
    if (this->revision != 2) {
        if (reason) *reason = "ACPI revision must be 2";
        return false;
    }
    if (const auto sum = SumBytes(this, 20); sum != 0) {
        if (reason) *reason = "sum of 20 bytes must be 0 (got " + std::to_string(sum) + ")";
        return false;
    }
    if (const auto sum = SumBytes(this, 36); sum != 0) {
        if (reason) *reason = "sum of 36 bytes must be 0 (got " + std::to_string(sum) + ")";
        return false;
    }
    if (reason) *reason = "valid";
    return true;
}

[[nodiscard]] bool InitializeAcpi(const RSDP& rsdp, std::string* log_out = nullptr) noexcept {
    std::string reason;
    if (!rsdp.IsValid(&reason)) {
        if (log_out) {
            *log_out = "ERROR: RSDP is not valid (" + reason + ") -> exit(1)";
        }
        return false;
    }
    if (log_out) {
        *log_out = "OK: RSDP validated (revision=2, 20B & 36B checksums == 0)";
    }
    return true;
}

/** @brief Construct a mathematically valid ACPI 2.0+ RSDP with exact checksums. */
[[nodiscard]] RSDP MakeValidRsdp(
    std::string_view oem_id = "BOCHS ",
    uint32_t rsdt_addr = 0x07FE1000u,
    uint64_t xsdt_addr = 0x0000000007FE2000ULL,
    uint8_t revision = 2) noexcept {
    RSDP rsdp{};
    std::memcpy(rsdp.signature, "RSD PTR ", 8);
    std::memset(rsdp.oem_id, ' ', 6);
    std::memcpy(rsdp.oem_id, oem_id.data(), std::min<std::size_t>(6, oem_id.size()));
    rsdp.revision = revision;
    rsdp.rsdt_address = rsdt_addr;
    rsdp.length = 36;
    rsdp.xsdt_address = xsdt_addr;

    // Solve checksum over bytes [0..19]: checksum = (256 - sum_without_checksum) mod 256
    rsdp.checksum = 0;
    const uint8_t sum19 = SumBytes(&rsdp, 20);
    rsdp.checksum = static_cast<uint8_t>(0u - sum19);

    // Solve extended_checksum over bytes [0..35]: extended_checksum = (256 - sum35) mod 256
    rsdp.extended_checksum = 0;
    const uint8_t sum35 = SumBytes(&rsdp, 36);
    rsdp.extended_checksum = static_cast<uint8_t>(0u - sum35);

    return rsdp;
}

// =============================================================================
// 4. Verification Routines
// =============================================================================

void VerifyDiffInvariantsAndTimerMotivation() {
    int total_add = 0;
    int total_del = 0;
    for (const auto& d : kDay11eDiffs) {
        total_add += d.added;
        total_del += d.deleted;
    }
    assert(total_add == 115);
    assert(total_del == 18);
    assert(total_add - total_del == 97);

    // Heterogeneous LAPIC bus frequency spread for 100 ticks at initial_count = 0x1000000u
    constexpr double kInitialCount = static_cast<double>(0x1000000u);  // 16,777,216
    constexpr double kQemuHz = 1.0e9;                                  // 1 GHz
    constexpr double kLowBusHz = 24.0e6;                               // 24 MHz (modern Intel crystal)
    const double t100_qemu_s = 100.0 * kInitialCount / kQemuHz;
    const double t100_low_s = 100.0 * kInitialCount / kLowBusHz;
    assert(t100_qemu_s > 1.67 && t100_qemu_s < 1.68);
    assert(t100_low_s > 69.90 && t100_low_s < 69.91);
    assert(t100_low_s / t100_qemu_s > 41.6);  // Over 41x discrepancy without calibration!

    // ACPI PM Timer fixed frequency: 3.579545 MHz
    constexpr uint64_t kAcpiPmFreqHz = 3579545ULL;
    constexpr double kTicksPer100Ms = static_cast<double>(kAcpiPmFreqHz) * 0.1;
    assert(kTicksPer100Ms > 357954.0 && kTicksPer100Ms < 357955.0);

    std::cout << "[PASS] osbook_day11e diff (+115/-18), LAPIC heterogeneity (41.7x), and 3.579545 MHz PM Timer math verified\n";
}

void VerifyUefiConfigurationTableLookup() {
    const RSDP valid_rsdp = MakeValidRsdp();
    const uint64_t dummy_acpi10 = 0x000E0000ULL;
    const uint64_t dummy_smbios = 0x07FD0000ULL;

    const std::array<EfiConfigurationTable, 3> tables{{
        {kEfiSmbios3TableGuid, &dummy_smbios},
        {kEfiAcpi10TableGuid, &dummy_acpi10},
        {kEfiAcpiTableGuid, &valid_rsdp},
    }};

    const void* found = FindAcpiTable(tables, kEfiAcpiTableGuid);
    assert(found == &valid_rsdp);

    // Ensure ACPI 1.0 GUID does NOT confuse ACPI 2.0 lookup
    const std::array<EfiConfigurationTable, 2> legacy_only{{
        {kEfiSmbios3TableGuid, &dummy_smbios},
        {kEfiAcpi10TableGuid, &dummy_acpi10},
    }};
    assert(FindAcpiTable(legacy_only, kEfiAcpiTableGuid) == nullptr);
    assert(FindAcpiTable(legacy_only, kEfiAcpi10TableGuid) == &dummy_acpi10);

    std::cout << "[PASS] UEFI ConfigurationTable GUID scan (`gEfiAcpiTableGuid` vs `gEfiAcpi10TableGuid`) verified\n";
}

void VerifyRsdpLayoutAndChecksums() {
    const RSDP rsdp = MakeValidRsdp("BOCHS ", 0x07FE1000u, 0x0000000007FE2000ULL, 2);

    // Cross-check SumBytes<T> vs std::span bytewise sum
    const auto raw_bytes = std::as_bytes(std::span<const RSDP, 1>(&rsdp, 1));
    assert(raw_bytes.size() == 36);
    assert(SumBytes(&rsdp, 20) == 0);
    assert(SumBytes(&rsdp, 36) == 0);
    assert(SumBytesSpan(raw_bytes.first(20)) == 0);
    assert(SumBytesSpan(raw_bytes) == 0);
    // Corollary: sum of upper 16 bytes [20..35] must also be 0 mod 256
    assert(SumBytesSpan(raw_bytes.subspan(20, 16)) == 0);

    std::string reason;
    assert(rsdp.IsValid(&reason));
    assert(reason == "valid");

    std::string init_log;
    assert(InitializeAcpi(rsdp, &init_log));
    assert(init_log.find("OK:") == 0);

    std::cout << "[PASS] 36-byte packed RSDP layout, SumBytes<uint8_t> specialization, and 20B/36B checksums verified\n";
    std::cout << "  RSDP Dump (36 bytes): ";
    for (std::size_t i = 0; i < raw_bytes.size(); ++i) {
        std::cout << std::hex << std::setw(2) << std::setfill('0')
                  << static_cast<unsigned>(std::to_integer<uint8_t>(raw_bytes[i]))
                  << (i + 1 == raw_bytes.size() ? "" : " ");
    }
    std::cout << std::dec << "\n";
}

void VerifyRsdpFaultInjections() {
    std::string reason;
    std::string log;

    // 1. Fault: Bad signature (last char replaced by '\0' instead of ' ')
    //    Demonstrates why strncmp(..., 8) is critical rather than strcmp()!
    {
        RSDP bad_sig = MakeValidRsdp();
        bad_sig.signature[7] = '\0';
        assert(!bad_sig.IsValid(&reason));
        assert(reason == "invalid signature");
        assert(!InitializeAcpi(bad_sig, &log));
    }

    // 2. Fault: ACPI 1.0 revision (0) fails MikanOS `revision != 2` check
    {
        RSDP rev0 = MakeValidRsdp("BOCHS ", 0x07FE1000u, 0ULL, 0);
        assert(!rev0.IsValid(&reason));
        assert(reason == "ACPI revision must be 2");
    }

    // 3. Fault: 1-bit corruption in bytes [0..19] (caught by 20B checksum)
    {
        RSDP corrupt_20 = MakeValidRsdp();
        corrupt_20.oem_id[2] = static_cast<char>(corrupt_20.oem_id[2] ^ 0x01);
        assert(SumBytes(&corrupt_20, 20) != 0);
        assert(!corrupt_20.IsValid(&reason));
        assert(reason.find("sum of 20 bytes must be 0") != std::string::npos);
    }

    // 4. Fault: 1-bit corruption in bytes [20..35] (`xsdt_address` bit flip):
    //    20-byte checksum PASSES, 36-byte extended checksum CATCHES it!
    {
        RSDP corrupt_36 = MakeValidRsdp();
        corrupt_36.xsdt_address ^= 0x0000000000001000ULL;
        assert(SumBytes(&corrupt_36, 20) == 0);
        assert(SumBytes(&corrupt_36, 36) != 0);
        assert(!corrupt_36.IsValid(&reason));
        assert(reason.find("sum of 36 bytes must be 0") != std::string::npos);
    }

    // 5. Mathematical Limitation: Compensating +1 / -1 double-byte error in [0..19]
    //    Evades additive mod-256 checksum despite corrupting `rsdt_address`!
    {
        RSDP compensated = MakeValidRsdp();
        const uint32_t orig_rsdt = compensated.rsdt_address;
        // Increment byte [16] (LSB of rsdt_address) and decrement byte [9] (oem_id[0])
        auto* raw = reinterpret_cast<uint8_t*>(&compensated);
        raw[16] = static_cast<uint8_t>(raw[16] + 1u);
        raw[9] = static_cast<uint8_t>(raw[9] - 1u);
        assert(compensated.rsdt_address != orig_rsdt);
        assert(compensated.IsValid(&reason));  // Passes additive checksum despite corruption!
    }

    std::cout << "[PASS] RSDP fault injections (bad sig/NUL, rev!=2, 20B fail, 36B fail, +1/-1 collision) verified\n";
}

}  // namespace mikanos::study::ch11_5

int main() {
    using namespace mikanos::study::ch11_5;
    VerifyDiffInvariantsAndTimerMotivation();
    VerifyUefiConfigurationTableLookup();
    VerifyRsdpLayoutAndChecksums();
    VerifyRsdpFaultInjections();
    std::cout << "\nAll C++20 Chapter 11.5 Assertions PASSED Successfully!\n";
    return 0;
}

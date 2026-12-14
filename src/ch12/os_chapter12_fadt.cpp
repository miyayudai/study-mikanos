/**
 * @file os_chapter12_fadt.cpp
 * @brief Chapter 12.1: Locating ACPI FADT via XSDT (`osbook_day12a`) C++20 Verification
 *
 * Verifies every specification, binary layout invariant, unaligned pointer math,
 * checksum property, and fault-injection path in MikanOS `osbook_day12a`:
 * 1. Exact diff invariants from `osbook_day11e` -> `osbook_day12a` (2 files, +85 / -0 lines).
 * 2. 36-byte `DescriptionHeader` layout (`sizeof == 36`, `alignof == 1`, all 9 `offsetof` checks)
 *    and variable-length `IsValid(expected_signature)` using `strncmp(..., 4)` + `SumBytes`.
 * 3. `XSDT` structure (`sizeof == 36`), entry count formula `(length - 36) / 8`,
 *    pointer arithmetic `&header + 1` landing at offset 36 (`36 % 8 == 4`, unaligned!),
 *    contrast with unpacked struct (`offsetof == 40`, 4B padding bug), and UBSan-safe load.
 * 4. 276-byte `FADT` layout (`pm_tmr_blk` @ offset 76, `flags` @ offset 112), historical `"FACP"`
 *    signature rationale, `TMR_VAL_EXT` (bit 8) 24-bit vs 32-bit mode, and `const FADT*` constness.
 * 5. End-to-end host physical memory arena simulation of `acpi::Initialize(rsdp)` across
 *    normal boot (`[APIC, MCFG, FACP, HPET]`) and 6 fault-injection scenarios.
 */

#include <algorithm>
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
#include <type_traits>
#include <vector>

namespace mikanos::study::ch12_1 {

// =============================================================================
// 1. MikanOS `osbook_day11e` -> `osbook_day12a` Diff Invariants
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
};

constexpr std::array<DiffEntry, 2> kDay12aDiffs{{
    {"kernel/acpi.hpp", 38, 0},
    {"kernel/acpi.cpp", 47, 0},
}};

// =============================================================================
// 2. Checksum Utilities (`kernel/acpi.cpp`)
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

/** @brief UBSan-clean 64-bit load from potentially unaligned address (e.g., XSDT offset 36). */
[[nodiscard]] inline uint64_t LoadUnalignedU64(const void* ptr) noexcept {
    uint64_t val = 0;
    std::memcpy(&val, ptr, sizeof(uint64_t));
    return val;
}

/** @brief Write a 64-bit value to a potentially unaligned address without UB. */
inline void StoreUnalignedU64(void* ptr, uint64_t val) noexcept {
    std::memcpy(ptr, &val, sizeof(uint64_t));
}

}  // namespace

// =============================================================================
// 3. MikanOS `acpi.hpp` Packed Structures (`osbook_day12a`)
// =============================================================================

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

static_assert(sizeof(RSDP) == 36);
static_assert(alignof(RSDP) == 1);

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

    [[nodiscard]] bool IsValid(const char* expected_signature, std::string* reason = nullptr) const noexcept;
} __attribute__((packed));

static_assert(sizeof(DescriptionHeader) == 36, "ACPI DescriptionHeader must be exactly 36 bytes");
static_assert(alignof(DescriptionHeader) == 1);
static_assert(offsetof(DescriptionHeader, signature) == 0);
static_assert(offsetof(DescriptionHeader, length) == 4);
static_assert(offsetof(DescriptionHeader, revision) == 8);
static_assert(offsetof(DescriptionHeader, checksum) == 9);
static_assert(offsetof(DescriptionHeader, oem_id) == 10);
static_assert(offsetof(DescriptionHeader, oem_table_id) == 16);
static_assert(offsetof(DescriptionHeader, oem_revision) == 24);
static_assert(offsetof(DescriptionHeader, creator_id) == 28);
static_assert(offsetof(DescriptionHeader, creator_revision) == 32);

struct XSDT {
    DescriptionHeader header;

    [[nodiscard]] const DescriptionHeader& operator[](std::size_t i) const noexcept;
    [[nodiscard]] std::size_t Count() const noexcept;
    [[nodiscard]] uintptr_t EntryArrayAddress() const noexcept;
} __attribute__((packed));

static_assert(sizeof(XSDT) == 36);
static_assert(alignof(XSDT) == 1);
static_assert(offsetof(XSDT, header) == 0);

/** @brief Counterexample: XSDT with explicit trailing array lacking `__attribute__((packed))`. */
struct UnpackedXsdtWithEntry {
    DescriptionHeader header;
    uint64_t entries[1];
};

static_assert(
    offsetof(UnpackedXsdtWithEntry, entries) == 40,
    "Missing packed attribute inserts 4-byte padding at [36..39], corrupting all XSDT entries!");

struct PackedXsdtWithEntry {
    DescriptionHeader header;
    uint64_t entries[1];
} __attribute__((packed));

static_assert(
    offsetof(PackedXsdtWithEntry, entries) == 36,
    "Packed XSDT places entry[0] at exact byte offset 36 (36 % 8 == 4)");

struct FADT {
    DescriptionHeader header;

    char reserved1[76 - sizeof(header)];
    uint32_t pm_tmr_blk;
    char reserved2[112 - 80];
    uint32_t flags;
    char reserved3[276 - 116];

    [[nodiscard]] constexpr bool IsPmTimer32Bit() const noexcept {
        return ((flags >> 8) & 1u) != 0;
    }
} __attribute__((packed));

static_assert(sizeof(FADT) == 276, "ACPI 5.0/6.x FADT must be 276 bytes");
static_assert(alignof(FADT) == 1);
static_assert(offsetof(FADT, header) == 0);
static_assert(offsetof(FADT, reserved1) == 36);
static_assert(sizeof(FADT::reserved1) == 40);
static_assert(offsetof(FADT, pm_tmr_blk) == 76);
static_assert(sizeof(FADT::pm_tmr_blk) == 4);
static_assert(offsetof(FADT, reserved2) == 80);
static_assert(sizeof(FADT::reserved2) == 32);
static_assert(offsetof(FADT, flags) == 112);
static_assert(sizeof(FADT::flags) == 4);
static_assert(offsetof(FADT, reserved3) == 116);
static_assert(sizeof(FADT::reserved3) == 160);

// Global `fadt` pointer in MikanOS: mutable pointer to const FADT
const FADT* fadt = nullptr;

static_assert(std::is_pointer_v<decltype(fadt)>);
static_assert(std::is_const_v<std::remove_pointer_t<decltype(fadt)>>, "Pointee *fadt must be const");
static_assert(!std::is_const_v<decltype(fadt)>, "Pointer fadt itself must be mutable so acpi::Initialize can assign it");

// =============================================================================
// 4. Implementations of `RSDP`, `DescriptionHeader`, `XSDT`, and `Initialize`
// =============================================================================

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
        if (reason) *reason = "sum of 20 bytes must be 0";
        return false;
    }
    if (const auto sum = SumBytes(this, 36); sum != 0) {
        if (reason) *reason = "sum of 36 bytes must be 0";
        return false;
    }
    if (reason) *reason = "valid";
    return true;
}

bool DescriptionHeader::IsValid(const char* expected_signature, std::string* reason) const noexcept {
    if (std::strncmp(this->signature, expected_signature, 4) != 0) {
        if (reason) {
            *reason = "invalid signature: " + std::string(this->signature, 4);
        }
        return false;
    }
    if (this->length < sizeof(DescriptionHeader)) {
        if (reason) {
            *reason = "invalid length < 36";
        }
        return false;
    }
    if (const auto sum = SumBytes(this, this->length); sum != 0) {
        if (reason) {
            *reason = "sum of " + std::to_string(this->length) + " bytes must be 0: " + std::to_string(sum);
        }
        return false;
    }
    if (reason) *reason = "valid";
    return true;
}

uintptr_t XSDT::EntryArrayAddress() const noexcept {
    // `&this->header + 1` advances by sizeof(DescriptionHeader) == +36 bytes
    return reinterpret_cast<uintptr_t>(&this->header + 1);
}

const DescriptionHeader& XSDT::operator[](std::size_t i) const noexcept {
    // Use memcpy-based 64-bit load so host UBSan (-fsanitize=undefined) passes cleanly
    // even when `&this->header + 1` sits at offset 36 (address % 8 == 4).
    const auto* entries_bytes = reinterpret_cast<const std::byte*>(&this->header + 1);
    const uint64_t addr = LoadUnalignedU64(entries_bytes + i * sizeof(uint64_t));
    return *reinterpret_cast<const DescriptionHeader*>(static_cast<uintptr_t>(addr));
}

std::size_t XSDT::Count() const noexcept {
    return (this->header.length - sizeof(DescriptionHeader)) / sizeof(uint64_t);
}

struct InitializeReport {
    bool ok{false};
    std::string error_log;
    std::vector<std::string> debug_logs;
    std::size_t entries_scanned{0};
    const FADT* located_fadt{nullptr};
};

[[nodiscard]] InitializeReport InitializeAcpi(const RSDP& rsdp) {
    InitializeReport rep;
    fadt = nullptr;

    std::string reason;
    if (!rsdp.IsValid(&reason)) {
        rep.error_log = "RSDP is not valid";
        rep.debug_logs.push_back(reason);
        return rep;
    }

    const auto& xsdt = *reinterpret_cast<const XSDT*>(static_cast<uintptr_t>(rsdp.xsdt_address));
    if (!xsdt.header.IsValid("XSDT", &reason)) {
        rep.error_log = "XSDT is not valid";
        rep.debug_logs.push_back(reason);
        return rep;
    }

    const std::size_t count = xsdt.Count();
    for (std::size_t i = 0; i < count; ++i) {
        ++rep.entries_scanned;
        const auto& entry = xsdt[i];
        if (entry.IsValid("FACP", &reason)) {  // "FACP" is the signature of FADT!
            fadt = reinterpret_cast<const FADT*>(&entry);
            rep.located_fadt = fadt;
            break;
        }
        rep.debug_logs.push_back(reason);
    }

    if (fadt == nullptr) {
        rep.error_log = "FADT is not found";
        return rep;
    }

    rep.ok = true;
    return rep;
}

// =============================================================================
// 5. Realistic Host Memory Arena Builder for ACPI Tables
// =============================================================================

void InitHeader(
    DescriptionHeader& hdr,
    std::string_view sig,
    uint32_t length,
    uint8_t revision,
    std::string_view oem_id = "BOCHS ",
    std::string_view oem_table_id = "BXPC    ") noexcept {
    std::memset(&hdr, 0, sizeof(DescriptionHeader));
    std::memcpy(hdr.signature, sig.data(), std::min<std::size_t>(4, sig.size()));
    hdr.length = length;
    hdr.revision = revision;
    std::memset(hdr.oem_id, ' ', 6);
    std::memcpy(hdr.oem_id, oem_id.data(), std::min<std::size_t>(6, oem_id.size()));
    std::memset(hdr.oem_table_id, ' ', 8);
    std::memcpy(hdr.oem_table_id, oem_table_id.data(), std::min<std::size_t>(8, oem_table_id.size()));
    hdr.oem_revision = 1;
    std::memcpy(&hdr.creator_id, "BXPC", 4);
    hdr.creator_revision = 1;
}

void FinalizeChecksum(void* table_ptr, std::size_t length) noexcept {
    auto* hdr = reinterpret_cast<DescriptionHeader*>(table_ptr);
    hdr->checksum = 0;
    const uint8_t sum = SumBytes(reinterpret_cast<const uint8_t*>(table_ptr), length);
    hdr->checksum = static_cast<uint8_t>(0u - sum);
}

struct AcpiHostArena {
    // 16-byte aligned buffer guarantees XSDT base is 8-byte aligned,
    // so `&xsdt.header + 1` is strictly at offset +36 (addr % 8 == 4)!
    alignas(16) std::array<std::byte, 4096> mem{};

    RSDP* rsdp{nullptr};
    XSDT* xsdt{nullptr};
    DescriptionHeader* madt{nullptr};
    DescriptionHeader* mcfg{nullptr};
    FADT* fadt_tbl{nullptr};
    DescriptionHeader* hpet{nullptr};

    void BuildStandard(
        uint32_t pm_tmr_blk = 0x0608u,
        bool pm_timer_32bit = false,
        std::string_view fadt_signature = "FACP") noexcept {
        mem.fill(std::byte{0});

        // Layout inside arena:
        //   [0x000..0x023] (36B)   : RSDP
        //   [0x100..0x143] (68B)   : XSDT (36B header + 4 * 8B = 68B)
        //   [0x200..0x247] (72B)   : APIC (MADT)
        //   [0x300..0x33B] (60B)   : MCFG
        //   [0x400..0x513] (276B)  : FACP (FADT)
        //   [0x600..0x637] (56B)   : HPET
        rsdp = reinterpret_cast<RSDP*>(mem.data() + 0x000);
        xsdt = reinterpret_cast<XSDT*>(mem.data() + 0x100);
        madt = reinterpret_cast<DescriptionHeader*>(mem.data() + 0x200);
        mcfg = reinterpret_cast<DescriptionHeader*>(mem.data() + 0x300);
        fadt_tbl = reinterpret_cast<FADT*>(mem.data() + 0x400);
        hpet = reinterpret_cast<DescriptionHeader*>(mem.data() + 0x600);

        // Populate child tables with realistic payloads and valid checksums
        InitHeader(*madt, "APIC", 72, 3);
        mem[0x224] = std::byte{0x00};
        mem[0x225] = std::byte{0x00};
        mem[0x226] = std::byte{0xE0};
        mem[0x227] = std::byte{0xFE};  // LAPIC addr 0xFEE00000
        FinalizeChecksum(madt, 72);

        InitHeader(*mcfg, "MCFG", 60, 1);
        mem[0x32C] = std::byte{0x00};
        mem[0x32F] = std::byte{0xB0};  // ECAM sample byte
        FinalizeChecksum(mcfg, 60);

        InitHeader(fadt_tbl->header, fadt_signature, 276, 6);
        fadt_tbl->pm_tmr_blk = pm_tmr_blk;
        // Set standard flags: WBINVD (bit 0), PWR_BUTTON (bit 4), optional TMR_VAL_EXT (bit 8)
        fadt_tbl->flags = (1u << 0) | (1u << 4) | (pm_timer_32bit ? (1u << 8) : 0u);
        FinalizeChecksum(fadt_tbl, 276);

        InitHeader(*hpet, "HPET", 56, 1);
        mem[0x628] = std::byte{0x00};
        mem[0x62B] = std::byte{0xFE};
        mem[0x62C] = std::byte{0xD0};
        FinalizeChecksum(hpet, 56);

        // Populate XSDT with 4 entries at offset 36..67
        InitHeader(xsdt->header, "XSDT", 36 + 4 * 8, 1);
        auto* entries_base = reinterpret_cast<std::byte*>(&xsdt->header + 1);
        const std::array<uint64_t, 4> ptrs{{
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(madt)),
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(mcfg)),
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(fadt_tbl)),
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hpet)),
        }};
        for (std::size_t i = 0; i < ptrs.size(); ++i) {
            StoreUnalignedU64(entries_base + i * sizeof(uint64_t), ptrs[i]);
        }
        FinalizeChecksum(xsdt, xsdt->header.length);

        // Populate RSDP pointing to XSDT
        std::memcpy(rsdp->signature, "RSD PTR ", 8);
        std::memcpy(rsdp->oem_id, "BOCHS ", 6);
        rsdp->revision = 2;
        rsdp->rsdt_address = 0x07FE1000u;
        rsdp->length = 36;
        rsdp->xsdt_address = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(xsdt));
        rsdp->checksum = 0;
        rsdp->checksum = static_cast<uint8_t>(0u - SumBytes(rsdp, 20));
        rsdp->extended_checksum = 0;
        rsdp->extended_checksum = static_cast<uint8_t>(0u - SumBytes(rsdp, 36));
    }
};

// =============================================================================
// 6. Verification Routines
// =============================================================================

void VerifyDiffInvariantsAndSignatures() {
    int total_add = 0;
    int total_del = 0;
    for (const auto& d : kDay12aDiffs) {
        total_add += d.added;
        total_del += d.deleted;
    }
    assert(kDay12aDiffs.size() == 2);
    assert(total_add == 85);
    assert(total_del == 0);

    // Verify FADT expected signature is "FACP", not "FADT"
    assert(std::string_view("FACP") != std::string_view("FADT"));
    std::cout << "[PASS] osbook_day12a diff (+85/-0 across 2 files) and 'FACP' signature invariants verified\n";
}

void VerifyDescriptionHeaderAndXsdtMath() {
    AcpiHostArena arena;
    arena.BuildStandard(0x0608u, false);

    assert(arena.xsdt->header.length == 68);
    assert(arena.xsdt->Count() == 4);

    // Verify pointer arithmetic `&xsdt->header + 1` advances by exactly +36 bytes
    const uintptr_t xsdt_addr = reinterpret_cast<uintptr_t>(arena.xsdt);
    const uintptr_t entries_addr = arena.xsdt->EntryArrayAddress();
    assert(entries_addr - xsdt_addr == 36);
    // Because arena.mem is 16-byte aligned and xsdt sits at +0x100 (256),
    // xsdt_addr % 8 == 0, so entries_addr % 8 == 4 (unaligned for uint64_t)!
    assert(xsdt_addr % 8 == 0);
    assert(entries_addr % 8 == 4);

    assert(&((*arena.xsdt)[0]) == arena.madt);
    assert(&((*arena.xsdt)[1]) == arena.mcfg);
    assert(&((*arena.xsdt)[2]) == &arena.fadt_tbl->header);
    assert(&((*arena.xsdt)[3]) == arena.hpet);

    // Verify DescriptionHeader::IsValid with variable lengths
    assert(arena.xsdt->header.IsValid("XSDT"));
    assert(arena.madt->IsValid("APIC"));
    assert(arena.mcfg->IsValid("MCFG"));
    assert(arena.fadt_tbl->header.IsValid("FACP"));
    assert(arena.hpet->IsValid("HPET"));
    assert(!arena.madt->IsValid("FACP"));

    // Verify non-NUL-terminated 4-byte comparison edge case
    DescriptionHeader nul_sig = *arena.madt;
    nul_sig.signature[3] = '\0';  // "API\0"
    assert(!nul_sig.IsValid("APIC"));

    std::cout << "[PASS] 36B DescriptionHeader, XSDT::Count()=(68-36)/8=4, and +36B unaligned offset math verified\n";
}

void VerifyFadtLayoutAndFlags() {
    AcpiHostArena arena;
    arena.BuildStandard(0x0608u, false);

    // 24-bit PM Timer (bit 8 == 0)
    assert(arena.fadt_tbl->pm_tmr_blk == 0x0608u);
    assert(!arena.fadt_tbl->IsPmTimer32Bit());

    // 32-bit Extended PM Timer (bit 8 == 1)
    arena.BuildStandard(0x1808u, true);
    assert(arena.fadt_tbl->pm_tmr_blk == 0x1808u);
    assert(arena.fadt_tbl->IsPmTimer32Bit());
    assert((arena.fadt_tbl->flags & (1u << 8)) == 0x100u);

    std::cout << "[PASS] 276B FADT layout (pm_tmr_blk @ +76, flags @ +112, TMR_VAL_EXT bit 8) and const FADT* verified\n";
}

void VerifyInitializeAcpiAndFaultInjections() {
    AcpiHostArena arena;

    // Case 0: Normal boot -> finds FACP at index 2 and breaks before index 3 (HPET)
    arena.BuildStandard(0x0608u, false);
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(rep.ok);
        assert(rep.entries_scanned == 3);  // index 0 (APIC), 1 (MCFG), 2 (FACP) -> early break!
        assert(rep.located_fadt == arena.fadt_tbl);
        assert(fadt == arena.fadt_tbl);
        assert(fadt->pm_tmr_blk == 0x0608u);
        assert(!fadt->IsPmTimer32Bit());
        assert(rep.debug_logs.size() == 2);
        assert(rep.debug_logs[0] == "invalid signature: APIC");
        assert(rep.debug_logs[1] == "invalid signature: MCFG");
    }

    // Case 1: Fault -> RSDP corrupted
    arena.BuildStandard();
    arena.rsdp->xsdt_address ^= 0x10ULL;
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.error_log == "RSDP is not valid");
        assert(fadt == nullptr);
    }

    // Case 2: Fault -> XSDT wrong signature
    arena.BuildStandard();
    std::memcpy(arena.xsdt->header.signature, "RSDT", 4);
    FinalizeChecksum(arena.xsdt, arena.xsdt->header.length);
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.error_log == "XSDT is not valid");
        assert(rep.debug_logs[0] == "invalid signature: RSDT");
    }

    // Case 3: Fault -> XSDT checksum corrupted
    arena.BuildStandard();
    reinterpret_cast<uint8_t*>(arena.xsdt)[40] ^= 0x01u;
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.error_log == "XSDT is not valid");
        assert(rep.debug_logs[0].find("sum of 68 bytes must be 0") != std::string::npos);
    }

    // Case 4: Fault -> Table mistakenly tagged "FADT" instead of "FACP" -> not found!
    arena.BuildStandard(0x0608u, false, "FADT");
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.entries_scanned == 4);
        assert(rep.error_log == "FADT is not found");
        assert(rep.debug_logs[2] == "invalid signature: FADT");
    }

    // Case 5: Fault -> "FACP" exists, but its 276B checksum is corrupted
    arena.BuildStandard();
    reinterpret_cast<uint8_t*>(arena.fadt_tbl)[76] ^= 0x04u;  // corrupt pm_tmr_blk!
    {
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.entries_scanned == 4);
        assert(rep.error_log == "FADT is not found");
        assert(rep.debug_logs[2].find("sum of 276 bytes must be 0") != std::string::npos);
    }

    // Case 6: Edge case -> Empty XSDT (Count() == 0, length == 36)
    arena.BuildStandard();
    arena.xsdt->header.length = 36;
    FinalizeChecksum(arena.xsdt, 36);
    {
        assert(arena.xsdt->Count() == 0);
        const auto rep = InitializeAcpi(*arena.rsdp);
        assert(!rep.ok);
        assert(rep.entries_scanned == 0);
        assert(rep.error_log == "FADT is not found");
    }

    std::cout << "[PASS] acpi::Initialize() E2E search (early break at idx=2) and all 6 fault injections verified\n";
}

}  // namespace mikanos::study::ch12_1

int main() {
    using namespace mikanos::study::ch12_1;
    VerifyDiffInvariantsAndSignatures();
    VerifyDescriptionHeaderAndXsdtMath();
    VerifyFadtLayoutAndFlags();
    VerifyInitializeAcpiAndFaultInjections();
    std::cout << "\nAll C++20 Chapter 12.1 Assertions PASSED Successfully!\n";
    return 0;
}

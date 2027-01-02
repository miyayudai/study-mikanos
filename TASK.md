# ゼロからのOS自作入門 (MikanOS) AI 実装・学習タスクリスト (`TASK.md`)

このドキュメントは、名著『**ゼロからのOS自作入門**』（内田公太 著、マイナビ出版 2021年）および公式リポジトリ（`uchan-nos/mikanos`）に基づき、64ビット自作OS「**MikanOS**」の理論解説、ハードウェア仕様（UEFI / x86-64 / PCI / xHCI / ページング / マルチタスク / FAT / システムコール）の導出、C++20 / Python ハイブリッド検証、図版・フレームバッファ再現、および全章末演習問題の作成・検証を管理するタスク台帳です。

> [!IMPORTANT]
> **学習者のための完全自己完結化方針**: 書籍や外部仕様書を開かなくても、**「ノートブックを読むだけで OS のハードウェア制御・メモリ構造・C++実装・落とし穴のすべてが日本語で深く理解できる」** 圧倒的な濃度の解説 Notebook を作成することを絶対要件とします。

---

## 🔒 現在の実行ステータス (Active Lock)
- **現在実行中のタスク**: なし (アイドル / Standby)
- **担当セクション**: なし
- **ステータス**: アイドル (Standby / ロック解除中)
- **直前完了タスク**: 第19章 演習問題 (`19/19_Exercises.ipynb`) (Issue #145)
※作業を開始する際は、まずこのセクションを更新し、対象タスクを `- [-]` に変更してから着手してください。

---

## 📊 全章構成・進捗概要 (Progress Summary)

| Chapter | タイトル | 節数 | 対応タグ範囲 | 主要トピック・実装機能 | 演習問題 | 状態 |
|:---:|---|:---:|:---:|---|:---:|:---:|
| **第0章** | OSって個人で作れるの？ | 5 | - | OSの役割、POSIX仕様、カーネルとドライバ、MikanOS全体アーキテクチャ | あり | 完了 (6/6) |
| **第1章** | PCの仕組みとハローワールド | 9 | - | UEFI BIOSブート、PE32+/COFFとELF、最小UEFIアプリのバイナリ構造とC実装 | あり | 完了 (10/10) |
| **第2章** | EDK II入門とメモリマップ | 9 | `day02a`–`02b` | EDK IIビルド機構、`GetMemoryMap()`、UEFIメモリディスクリプタとポインタ演算 | あり | 完了 (10/10) |
| **第3章** | 画面表示の練習とブートローダ | 7 | `day03a`–`03d` | QEMUモニタ、x86-64レジスタ、GOPフレームバッファ、ELFカーネル呼び出し、Red Zone | あり | 完了 (8/8) |
| **第4章** | ピクセル描画とmake入門 | 5 | `day04a`–`04d` | Makefile、System V AMD64 ABI、`PixelWriter`多態性とvtable、ELFセグメント配置 | あり | 完了 (6/6) |
| **第5章** | 文字表示とコンソールクラス | 6 | `day05a`–`05f` | ビットマップフォント展開、分割コンパイル、Newlib `sprintf`、`Console`と`printk` | あり | 完了 (7/7) |
| **第6章** | マウス入力とPCI | 4 | `day06a`–`06c` | マウスカーソル描画、PCIコンフィギュレーション空間探索、xHCI初期化とポーリング | あり | 完了 (5/5) |
| **第7章** | 割り込みとFIFO | 10 | `day07a`–`07b` | IDT（割り込み記述子表）、MSI割り込み、リングバッファ（`ArrayQueue`）による高速化 | あり | 完了 (11/11) |
| **第8章** | メモリ管理 | 7 | `day08a`–`08c` | GDT（セグメンテーション）、4階層ページテーブル初期設定、`BitmapMemoryManager` | あり | 完了 (8/8) |
| **第9章** | 重ね合わせ処理 | 7 | `day09a`–`09e` | `new`演算子とヒープ、`Layer`と`LayerManager`、TSC時間計測と差分描画最適化 | あり | 完了 (8/8) |
| **第10章** | ウィンドウ | 7 | `day10a`–`10g` | ウィンドウ描画、ダブルバッファリング（`ShadowBuffer`）によるチラつき解消、ドラッグ移動 | あり | 完了 (8/8) |
| **第11章** | タイマとACPI | 5 | `day11a`–`11e` | Local APICタイマ割り込み、`TimerManager`（優先度付きキュー）、RSDPとACPI PMタイマ | あり | 完了 (6/6) |
| **第12章** | キー入力 | 6 | `day12a`–`12f` | FADT解析、周波数較正、USBキーボードHIDドライバ、モディファイアキー、テキストボックス、カーソル点滅 | あり | 完了 (7/7) |
| **第13章** | マルチタスク(1) | 5 | `day13a`–`13d` | コンテキスト構造体（`TaskContext`）、`SwitchContext`アセンブリ、16バイトアライメント | あり | 完了 (6/6) |
| **第14章** | マルチタスク(2) | 5 | `day14a`–`14d` | タスクのスリープとウェイクアップ、ランキュー、マルチレベル優先度スケジューラ、`HLT`アイドル | あり | 完了 (6/6) |
| **第15章** | ターミナル | 4 | `day15a`–`15d` | 描画スレッド分離、アクティブウィンドウ制御、`Terminal`タスク、部分再描画高速化 | あり | 完了 (5/5) |
| **第16章** | コマンド | 6 | `day16a`–`16f` | キーイベント配送、`echo` / `clear` / `lspci` コマンド実装、コマンド履歴リングバッファ、省電力化（`TaskB` 削除） | あり | 完了 (7/7) |
| **第17章** | ファイルシステム | 5 | `day17a`–`17b` | FAT16/32構造、BPB（BIOS Parameter Block）、ディレクトリエントリ解析、`ls`コマンド | あり | 完了 (6/6) |
| **第18章** | アプリケーション | 4 | `day18a`–`18d` | FATクラスタチェーン追跡、ELFアプリロードと実行、C++計算機アプリ（逆ポーランド記法）、標準ライブラリリンク | あり | 完了 (5/5) |
| **第19章** | ページング | 8 | `day19a` | 48ビット仮想アドレスと4階層ページング（PML4/PDP/PD/PT）、アプリ空間分離とクリーンアップ | あり | 完了 (9/9) |
| **第20章** | システムコール | 7 | `day20a`–`20e` | 特権レベル（Ring 0 / Ring 3）、TSS、例外ハンドラ、`SYSCALL`/`SYSRET`命令とMSR設定 | あり | 未着手 (0/8) |
| **第21章** | アプリからウィンドウ | 9 | `day21a`–`21f` | IST（割り込みスタック表）、`LogString`/`PutString`、アプリ終了（`SyscallExit`）、GUI API | あり | 未着手 (0/10) |
| **第22章** | グラフィックとイベント(1) | 7 | `day22a`–`22g` | `exit()`対応、点・線描画API（ブレゼンハムアルゴリズム）、`ReadEvent`によるキー入力待機 | あり | 未着手 (0/8) |
| **第23章** | グラフィックとイベント(2) | 5 | `day23a`–`23e` | マウスイベント通知、お絵描きソフト（`paint`）、アプリ用タイマ、ブロック崩し（`blocks`） | あり | 未着手 (0/6) |
| **第24章** | 複数のターミナル | 7 | `day24a`–`24g` | マルチターミナル起動、PML4のタスク独立化、アプリの非同期起動、強制終了によるOS保護 | あり | 未着手 (0/8) |
| **第25章** | アプリでファイル読み込み | 3 | `day25a`–`25c` | サブディレクトリ探索、`open`/`read`システムコール（Newlib連携）、`grep`正規表現検索 | あり | 未着手 (0/4) |
| **第26章** | アプリでファイル書き込み | 6 | `day26a`–`26d` | ファイルディスクリプタ抽象化、標準入力、EOF/EOT、FATクラスタ割り当てとファイル書き込み | あり | 未着手 (0/7) |
| **第27章** | アプリのメモリ管理 | 4 | `day27a`–`27d` | デマンドページング（`sbrk`とPage Fault）、`mmap`、メモリ使用量計測、Copy-on-Write (CoW) | あり | 未着手 (0/5) |
| **第28章** | 日本語表示とリダイレクト | 3 | `day28a`–`28c` | UTF-8デコード（バイト列解析）、FreeTypeによる日本語フォント描画、標準出力リダイレクト（`>`） | あり | 未着手 (0/4) |
| **第29章** | アプリ間通信 | 9 | `day29a`–`29d` | 終了コード、パイプ（`PipeDescriptor`と`|`）、`sort`コマンド、共有メモリ | あり | 未着手 (0/10) |
| **第30章** | おまけアプリ | 6 | `day30a`–`30f` | `PATH`解決、`more`/`cat`コマンド、閉じるボタン、テキストビューア（`tview`）、画像表示（`gview`） | あり | 未着手 (0/7) |
| **第31章・付録** | これからの道 & 付録 A〜F | 7 | `v1.0` | OS自作の発展テーマ、QEMU/WSL環境、Git差分調査、EDK II構成、C++テンプレート、iPXE起動 | なし | 未着手 (0/7) |
| **合計** | **全32章構成 (0〜31章+付録)** | **197節** | **`day02a`–`day30f`** | **64-bit UEFI GUI マルチタスクOS 完全網羅** | **全31章分** | **144 / 228 ユニット完了** |

---

## 📋 Task Queue (全章・全節タスクリスト)

### 第0章 OSって個人で作れるの？ (`0/`)
- [x] **0.1 OSの作り方** (`0/0.1_How_to_Build_an_OS.ipynb`)
  - 既存OSの改造 vs フルスクラッチ自作、Linux 0.01・はりぼてOS・MikanOSの規模比較と可視化
- [x] **0.2 そもそもOSって何？ (含 コラム0.1: OSの仕様とPOSIX)** (`0/0.2_What_is_an_OS_and_POSIX.ipynb`)
  - ハードウェア抽象化、リソース管理、カーネルとシェル・アプリの関係、POSIX規格の意義
- [x] **0.3 OS自作の手順** (`0/0.3_Steps_to_Build_an_OS.ipynb`)
  - ソースコードから機械語バイナリ（コンパイル・アセンブル・リンク）、ブートメディア作成と起動フロー
- [x] **0.4 OS自作の楽しみ方** (`0/0.4_How_to_Enjoy_OS_Development.ipynb`)
  - スモールステップ開発、エミュレータ（QEMU）と実機動作、デバッグの思考法
- [x] **0.5 OS自作の全体像** (`0/0.5_Big_Picture_of_MikanOS.ipynb`)
  - MikanOS全30章のアーキテクチャロードマップ、UEFI・x86-64・C++17採用の技術的理由
- [x] **第0章 演習問題** (`0/0_Exercises.ipynb`)

### 第1章 PCの仕組みとハローワールド (`1/`)
- [x] **1.1 ハローワールド** (`1/1.1_Hello_World_Binary.ipynb`)
  - バイナリエディタによる最小UEFIアプリケーション（`BOOTX64.EFI`）の16進数ダンプ解析と構造検証
- [x] **1.2 USBメモリのデバイス名の探し方** (`1/1.2_Finding_USB_Device_Names.ipynb`)
  - Linuxにおけるブロックデバイス管理（`/dev/sdX`, `lsblk`, `dmesg`）とFATファイルシステムへの配置
- [x] **1.3 WSLでのやり方** (`1/1.3_Working_with_WSL.ipynb`)
  - Windows Subsystem for Linux (WSL2) とホストファイルシステム・ドライブマウントの仕組み
- [x] **1.4 エミュレータでのやり方** (`1/1.4_Running_on_QEMU_OVMF.ipynb`)
  - QEMUとOVMF（Open Virtual Machine Firmware: UEFIファームウェア）による仮想PCブートの仕組み
- [x] **1.5 結局、何をやったのか？** (`1/1.5_What_Actually_Happened.ipynb`)
  - CPUリセットベクタからUEFIファームウェア初期化、`/EFI/BOOT/BOOTX64.EFI` 自動検出までのシーケンス
- [x] **1.6 とにかく手を動かそう** (`1/1.6_Hands_On_Mindset.ipynb`)
  - 低レイヤ学習における実験・観察サイクルとバイナリ検証手法
- [x] **1.7 UEFI BIOSによる起動** (`1/1.7_Booting_with_UEFI_BIOS.ipynb`)
  - レガシーBIOS（16ビットリアルモード・MBR 512バイト制限）とUEFI（64ビットLong Mode・GPT/FAT）の決定的な違い
- [x] **1.8 OSを作る道具** (`1/1.8_Tools_for_OS_Development.ipynb`)
  - クロスコンパイラ（Clang/LLVM）、リンカ（LLD）、ヘッダ・ライブラリ非依存（Freestanding環境）の仕組み
- [x] **1.9 C言語でハローワールド (含 コラム1.1: PEとCOFFとELF)** (`1/1.9_Hello_World_in_C_and_PE_COFF_ELF.ipynb`)
  - `EfiMain` と `EFI_SYSTEM_TABLE`、`ConOut->OutputString` の構造体ポインタ呼び出し、PE32+/COFFヘッダとELFのバイナリ構造比較
- [x] **第1章 演習問題** (`1/1_Exercises.ipynb`)

### 第2章 EDK II入門とメモリマップ (`2/`)
- [x] **2.1 EDK II入門** (`2/2.1_Introduction_to_EDK2.ipynb`)
  - UEFI公式開発キット EDK II のアーキテクチャ、パッケージ（`.dec`, `.dsc`, `.inf`）の役割
- [x] **2.2 EDK IIでハローワールド (`osbook_day02a`) (含 コラム2.1: インクルード)** (`2/2.2_Hello_World_with_EDK2.ipynb`)
  - `MikanLoaderPkg` の構成、`UefiMain` 実装とプリプロセッサ `#include` の展開動作
- [x] **2.3 メインメモリ** (`2/2.3_Main_Memory_Architecture.ipynb`)
  - 物理アドレス空間、RAMとMMIO（Memory-Mapped I/O）領域、ファームウェア予約領域の配置
- [x] **2.4 メモリマップ** (`2/2.4_UEFI_Memory_Map_Concept.ipynb`)
  - `EFI_MEMORY_DESCRIPTOR` 構造体のビットレイアウト、`EFI_MEMORY_TYPE` の分類とOSにとっての意味
- [x] **2.5 メモリマップの取得 (`osbook_day02b`)** (`2/2.5_Getting_Memory_Map.ipynb`)
  - `gBS->GetMemoryMap()` の引数仕様、バッファサイズ不足エラー（`EFI_BUFFER_TOO_SMALL`）への対処とMapKey
- [x] **2.6 メモリマップのファイルへの保存** (`2/2.6_Saving_Memory_Map_to_File.ipynb`)
  - `EFI_SIMPLE_FILE_SYSTEM_PROTOCOL` と `EFI_FILE_PROTOCOL` を用いたCSV出力処理
- [x] **2.7 メモリマップの確認** (`2/2.7_Analyzing_Memory_Map_Output.ipynb`)
  - 出力されたメモリマップCSVのパース、空き領域（`EfiConventionalMemory`）の集計とメモリ配置マップ可視化
- [x] **2.8 ポインタ入門(1)：アドレスとポインタ** (`2/2.8_Pointers_Part1_Address_and_Pointer.ipynb`)
  - 64ビットアドレス空間におけるポインタ変数、アドレス演算子 `&` と間接参照演算子 `*` のメモリモデル
- [x] **2.9 ポインタとアロー演算子 (含 コラム2.2: ポインタのポインタ)** (`2/2.9_Pointers_and_Arrow_Operator.ipynb`)
  - 構造体ポインタ `->` のオフセット計算と、UEFI APIで頻出する二重ポインタ（`void**`）の完全図解
- [x] **第2章 演習問題** (`2/2_Exercises.ipynb`)
  - EDK IIビルド体系・メモリディスクリプタ・空きRAM集計・ポインタ算術・アライメント・二重ポインタC++20検証・10問自己採点テスト・レーダーチャート

### 第3章 画面表示の練習とブートローダ (`3/`)
- [x] **3.1 QEMUモニタ** (`3/3.1_QEMU_Monitor_and_Debugging.ipynb`)
  - `info registers`, `xp` 等による物理メモリ・CPU状態の検査手法
- [x] **3.2 レジスタ** (`3/3.2_x86_64_Registers.ipynb`)
  - 汎用レジスタ（`RAX`〜`R15`）、命令ポインタ（`RIP`）、スタックポインタ（`RSP`）、制御レジスタ（`CR0`〜`CR4`）
- [x] **3.3 初めてのカーネル (`osbook_day03a`) (含 コラム3.1: レッドゾーン)** (`3/3.3_First_Kernel_and_Red_Zone.ipynb`)
  - ブートローダでのカーネル読み込み、`ExitBootServices`、関数ポインタによるジャンプ、System V ABI Red Zone（128バイト）の罠と `-mno-red-zone`
- [x] **3.4 ブートローダからピクセルを描く (`osbook_day03b`)** (`3/3.4_Drawing_Pixels_from_Bootloader.ipynb`)
  - UEFI GOP (`EFI_GRAPHICS_OUTPUT_PROTOCOL`) によるフレームバッファベースアドレスと解像度の取得
- [x] **3.5 カーネルからピクセルを描く (`osbook_day03c`)** (`3/3.5_Drawing_Pixels_from_Kernel.ipynb`)
  - ブートローダからカーネルへのフレームバッファ情報の引き渡しと、ピクセルフォーマット別描画
- [x] **3.6 エラー処理をしよう (`osbook_day03d`) (含 コラム3.2: ポインタのキャスト)** (`3/3.6_Error_Handling_and_Pointer_Casts.ipynb`)
  - `EFI_STATUS` のエラーチェック機構、`reinterpret_cast` とCスタイルキャストの違い
- [x] **3.7 ポインタ入門(2)：ポインタとアセンブリ言語** (`3/3.7_Pointers_Part2_Assembly_Level.ipynb`)
  - ポインタ操作が x86-64 アセンブリ（`MOV [RAX], EDX` 等）にどうコンパイルされるかの逆アセンブル検証
- [x] **第3章 演習問題** (`3/3_Exercises.ipynb`)
  - QEMUモニタ・x86-64レジスタ階層・ゼロ拡張則・Red Zone・UEFI GOPストライド数理・引数引き渡しABI・アセンブリSIB・C++20検証・10問自己採点テスト・レーダーチャート

### 第4章 ピクセル描画とmake入門 (`4/`)
- [x] **4.1 make入門 (`osbook_day04a`)** (`4/4.1_Introduction_to_Make.ipynb`)
  - 依存関係グラフ、ターゲット・必須条件・レシピ、自動変数（`$@`, `$<`, `$^`）とパターンルール
- [x] **4.2 ピクセルを自在に描く (`osbook_day04b`) (含 コラム4.1: ABI)** (`4/4.2_Drawing_Pixels_Freely_and_ABI.ipynb`)
  - `FrameBufferConfig` 構造体、System V AMD64 ABI と Microsoft x64 ABI のレジスタ渡し規則の違い
- [x] **4.3 C++の機能を使って書き直す (`osbook_day04c`) (含 コラム4.2: コンパイルエラーはお友達)** (`4/4.3_Refactoring_with_Cpp_OOP.ipynb`)
  - `PixelWriter` 基底クラスと `RGBResv8BitPerColorPixelWriter` / `BGRResv8BitPerColorPixelWriter`、配置 `new`（Placement new）
- [x] **4.4 vtable** (`4/4.4_Virtual_Method_Table_vtable.ipynb`)
  - 仮想関数テーブル（vtable）と vptr のメモリレイアウト、純粋仮想関数と `__cxa_pure_virtual`
- [x] **4.5 ローダを改良する (`osbook_day04d`)** (`4/4.5_Loading_ELF_Segments_Properly.ipynb`)
  - ELF形式（`Elf64_Ehdr`, `Elf64_Phdr`）の解析、`PT_LOAD` セグメントの配置と `.bss` ゼロクリア処理
- [x] **第4章 演習問題** (`4/4_Exercises.ipynb`)
  - Makefile DAG自動変数・ベアメタルフラグ・FrameBufferConfig座標変換数理・System V vs MS x64 ABI・PixelWriter多態性と配置new・vtableメモリレイアウト・純粋仮想関数トラップ・ELF64 PT_LOADと.bssゼロクリア・10問自己採点テスト・レーダーチャート

### 第5章 文字表示とコンソールクラス (`5/`)
- [x] **5.1 文字を書いてみる (`osbook_day05a`) (含 コラム5.1: 参照とポインタ)** (`5/5.1_Drawing_Characters_and_References.ipynb`)
  - 8x16 ビットマップフォントのビット展開アルゴリズム、C++参照（Reference）とポインタの比較
- [x] **5.2 分割コンパイル (`osbook_day05b`)** (`5/5.2_Separate_Compilation_and_Linking.ipynb`)
  - ヘッダファイル（宣言）とソースファイル（定義）、インクルードガード（`#pragma once`）、シンボル解決
- [x] **5.3 フォントを増やそう (`osbook_day05c`)** (`5/5.3_Generating_Hankaku_Font_Object.ipynb`)
  - `hankaku.txt` からバイナリオブジェクト（`objcopy`）への変換とリンカシンボル（`_binary_hankaku_bin_start`）参照
- [x] **5.4 文字列描画とsprintf() (`osbook_day05d`)** (`5/5.4_String_Rendering_and_sprintf.ipynb`)
  - Newlib 標準Cライブラリのリンク、可変長引数と `sprintf` による書式整形
- [x] **5.5 コンソールクラス (`osbook_day05e`)** (`5/5.5_Implementing_Console_Class.ipynb`)
  - 25行×80列文字バッファ、改行（`\n`）処理と1行スクロール描画ロジック
- [x] **5.6 printk() (`osbook_day05f`)** (`5/5.6_Implementing_printk.ipynb`)
  - `va_list`, `va_start`, `vsnprintf` を用いたカーネル用書式付き出力関数 `printk` の実装
- [x] **第5章 演習問題** (`5/5_Exercises.ipynb`)
  - 8x16ビットマップフォント展開数理・C++参照vsポインタ・objcopyリンカシンボル・Newlib sbrkスタブ・System V AMD64 va_list ABI・Consoleスクロール数理・printkバッファ切り詰め安全性・C++20検証・10問自己採点テスト・レーダーチャート

### 第6章 マウス入力とPCI (`6/`)
- [x] **6.1 マウスカーソル (`osbook_day06a`)** (`6/6.1_Rendering_Mouse_Cursor.ipynb`)
  - デスクトップ背景描画とマウスカーソルスプライトの描画
- [x] **6.2 USBホストドライバ** (`6/6.2_USB_3_0_xHCI_Architecture.ipynb`)
  - USB 3.0 と xHCI（eXtensible Host Controller Interface）の階層構造、エンドポイントとリング構造
- [x] **6.3 PCIデバイスの探索 (`osbook_day06b`)** (`6/6.3_Scanning_PCI_Configuration_Space.ipynb`)
  - I/Oポート（`0xCF8` `CONFIG_ADDRESS`, `0xCFC` `CONFIG_DATA`）、`in`/`out` 命令によるPCIバス全探索とxHCI特定
- [x] **6.4 ポーリングでマウス入力 (`osbook_day06c`) (含 コラム6.1, 6.2)** (`6/6.4_Mouse_Input_via_xHCI_Polling.ipynb`)
  - MMIOベースアドレス（BAR0）取得、USB HID マウスドライバ登録、ポーリングによるカーソル移動とログレベル制御
- [x] **第6章 演習問題** (`6/6_Exercises.ipynb`)
  - Vector2D演算・マウスカーソル背景消去再描画数理・xHCI 16B TRBとCycle Bitトグル同期・PCI MakeAddress 32bit導出・xHCI Class Code・BAR0 MMIO 64bitアドレスデコード・符号拡張バグ防止・C++20検証・10問自己採点テスト・レーダーチャート

### 第7章 割り込みとFIFO (`7/`)
- [x] **7.1 割り込み (`osbook_day07a`)** (`7/7.1_Concept_of_Interrupts.ipynb`)
  - ポーリング方式のCPU浪費問題と、ハードウェア割り込みによるイベント駆動制御
- [x] **7.2 割り込みハンドラ** (`7/7.2_Interrupt_Handlers_and_Compiler_Attribute.ipynb`)
  - `__attribute__((interrupt))` と `InterruptFrame`、通常関数呼び出しと割り込みリターン（`IRETQ`）の違い
- [x] **7.3 割り込みベクタ** (`7/7.3_Interrupt_Vectors_in_x86_64.ipynb`)
  - CPU例外（0〜31）とユーザー定義割り込みベクタ（32〜255）の割り当て設計
- [x] **7.4 割り込み記述子の設定** (`7/7.4_Configuring_IDT_Descriptors.ipynb`)
  - 16バイト IDT エントリ（`InterruptDescriptor`）のビット構造と `LIDT` 命令による登録
- [x] **7.5 MSI割り込み** (`7/7.5_Configuring_PCI_MSI_Interrupts.ipynb`)
  - PCIケーパビリティリスト走査、MSI（Message Signaled Interrupts）のアドレス・データレジスタ設定（`0xFEE00000`）
- [x] **7.6 割り込みのまとめ** (`7/7.6_Interrupt_Flow_Summary.ipynb`)
  - マウス移動から xHCI → MSI → Local APIC → CPU → IDT → ハンドラ起動までの完全トレース
- [x] **7.7 割り込みハンドラの高速化 (`osbook_day07b`)** (`7/7.7_Fast_Interrupt_Handling_Top_Bottom_Half.ipynb`)
  - 割り込みハンドラ内で重い処理（描画等）を行う危険性と、遅延処理への分離
- [x] **7.8 FIFOとFILO** (`7/7.8_FIFO_vs_FILO_Data_Structures.ipynb`)
  - イベント処理順序を保証するキュー（FIFO）とスタック（FILO）の比較
- [x] **7.9 キューの実装** (`7/7.9_Implementing_Ring_Buffer_ArrayQueue.ipynb`)
  - リングバッファ `ArrayQueue<T>` のポインタ・インデックス循環ロジックと満杯/空判定
- [x] **7.10 キューを使った割り込み高速化** (`7/7.10_Event_Loop_with_Interrupt_Queue.ipynb`)
  - `CLI` / `STI` と `STI; HLT` による競合回避（Race Condition防止）とイベントループの完成
- [x] **第7章 演習問題** (`7/7_Exercises.ipynb`)
  - x86-64割り込みスタックフレーム・ベクタ空間・IDT記述子分解・PCI MSIレジスタ導出・FIFO vs FILO挙動シミュレーション・ArrayQueue循環数理・CLI/STIとSTI;HLT割り込みシャドウ・C++20単体検証・10問自己採点テスト・10軸レーダーチャート

### 第8章 メモリ管理 (`8/`)
- [x] **8.1 メモリ管理** (`8/8.1_Role_of_OS_Memory_Management.ipynb`)
  - なぜUEFI任せのままではいけないのか、物理メモリ管理と仮想メモリ管理の全体像
- [x] **8.2 UEFIメモリマップ (`osbook_day08a`)** (`8/8.2_Inspecting_UEFI_Memory_Map_in_Kernel.ipynb`) (Issue #66)
  - カーネル内での `MemoryMap` 走査と利用可能物理メモリ領域の特定
- [x] **8.3 データ構造の移動 (`osbook_day08b`)** (`8/8.3_Relocating_Kernel_Data_Structures.ipynb`) (Issue #67)
  - UEFI領域にあるデータの危険性と、カーネル管理下のメモリ領域への退避
- [x] **8.4 スタック領域の移動** (`8/8.4_Switching_Kernel_Stack.ipynb`) (Issue #68)
  - `.bss` 領域への1MiB独自カーネルスタック確保とアセンブリによる `RSP` 切り替え
- [x] **8.5 セグメンテーションの設定** (`8/8.5_Setting_Up_GDT_Segmentation.ipynb`) (Issue #69)
  - x86-64 における GDT（Global Descriptor Table）、コードセグメント記述子（DPL, Lビット）と `LGDT`
- [x] **8.6 ページングの設定** (`8/8.6_Setting_Up_Identity_Paging.ipynb`) (Issue #70)
  - PML4 / PDP / PD による 2MiB ページ単位の 64GiB 恒等マッピング（Identity Mapping）と `CR3` 設定
- [x] **8.7 メモリ管理に挑戦 (`osbook_day08c`)** (`8/8.7_Implementing_BitmapMemoryManager.ipynb`) (Issue #71)
  - 4KiB ページフレーム単位のビットマップ管理 `BitmapMemoryManager`（First-Fit 探索・確保・解放）の実装と検証
- [x] **第8章 演習問題** (`8/8_Exercises.ipynb`) (Issue #72)
  - PMM vs VMM数理・UEFIメモリマップ48B走査とOff-by-8防止・過渡的メモリ退避・.bss 1MiBスタックとSystem V ABI 16B整合・GDT 64bit CSとiretqスタック偽装切替・2MiB Huge Page 64GiB恒等ページング・BitmapMemoryManager First-Fit O(N)スキップ最適化・C++20単体検証・10問自己採点テスト・7軸レーダーチャート

### 第9章 重ね合わせ処理 (`9/`)
- [x] **9.1 重ね合わせ処理 (`osbook_day09a`)** (`9/9.1_Introduction_to_Layer_Compositing.ipynb`) (Issue #73)
  - マウス移動時に背景が消える問題の解決と、レイヤ（層）モデルの設計
- [x] **9.2 new演算子** (`9/9.2_Enabling_Dynamic_Allocation_sbrk.ipynb`) (Issue #74)
  - `BitmapMemoryManager` によるヒープ領域確保と Newlib `sbrk()` 実装による `new` / `std::vector` の有効化
- [x] **9.3 重ね合わせ処理の原理 (含 コラム9.1: スマートポインタ)** (`9/9.3_Window_Layer_and_LayerManager.ipynb`) (Issue #75)
  - `Window`（透過色付きバッファ）、`Layer`、`LayerManager`、および `std::shared_ptr` / `std::unique_ptr` による所有権管理
- [x] **9.4 重ね合わせ処理の時間計測 (`osbook_day09b`)** (`9/9.4_Profiling_Compositing_Performance.ipynb`) (Issue #76)
  - Local APIC (LAPIC) タイマ MMIO レジスタ（DCR, LVT, ICR, CCR）、分周比 1:1、ワンショット時間計測、全画面再描画のボトルネックとマウス遅延・キュー滞留の定量解析
- [x] **9.5 重ね合わせ処理の高速化 (`osbook_day09c`)** (`9/9.5_Optimizing_Layer_Redraw_Bounding_Box.ipynb`) (Issue #77)
  - FrameBuffer クラス導入、シャドウバッファによる透過色なしレイヤのライン一括 memcpy 転送、2次元幾何クリッピング座標数理導出と120倍超の爆速化実証
- [x] **9.6 スクロール処理の時間計測 (`osbook_day09d`)** (`9/9.6_Measuring_Console_Scroll_Time.ipynb`) (Issue #78)
  - `printk` 内での Local APIC タイマ計測、スクロール時の 256,000ピクセル消去＋1,920文字再展開による 57倍遅延の定量解剖とボトルネック特定
- [x] **9.7 スクロール処理の高速化 (`osbook_day09e`)** (`9/9.7_Optimizing_Scroll_with_memcpy.ipynb`) (Issue #79)
  - ピクセルバッファの `memcpy` / `memmove` 一括転送によるスクロール劇的高速化
- [x] **第9章 演習問題** (`9/9_Exercises.ipynb`) (Issue #80)
  - ペインター則と透過色合成数理・Newlib `sbrk`動的ヒープと4KiBページ切り上げ・`LayerManager`スマートポインタ所有権・Local APICタイマMMIOワンショット計測・2次元幾何クリッピング交差数理・走査線一括`memcpy`・スクロール重複判定と高速シフト数理・C++20単体検証・10問自己採点テスト・7軸レーダーチャート

### 第10章 ウィンドウ (`10/`)
- [x] **10.1 もっとマウス (`osbook_day10a`)** (`10/10.1_Refactoring_Mouse_Class.ipynb`) (Issue #81)
  - `Mouse` クラスの分離とボタン状態・座標クリッピング処理
- [x] **10.2 はじめてのウィンドウ (`osbook_day10b`)** (`10/10.2_Drawing_First_GUI_Window.ipynb`) (Issue #82)
  - タイトルバー・閉じるボタン・枠線を持つ GUI ウィンドウの描画ロジック
- [x] **10.3 高速カウンタ (`osbook_day10c`)** (`10/10.3_High_Speed_Counter_Flicker_Problem.ipynb`) (Issue #83)
  - ループ内での連続再描画と、画面のチラつき（Flickering / Tearing）が発生するメカニズム
- [x] **10.4 チラチラ解消 (`osbook_day10d`)** (`10/10.4_Eliminating_Flicker_with_Partial_Draw.ipynb`) (Issue #84)
  - 指定レイヤより上のレイヤだけを描画する `Draw(id)` 改良と限界
- [x] **10.5 バックバッファ (`osbook_day10e`)** (`10/10.5_Double_Buffering_and_Shadow_Buffer.ipynb`) (Issue #85)
  - `FrameBuffer` クラスとシャドウバッファ（VRAM直接読み書き回避＋オフスクリーン合成）による完全なチラつき解消
- [x] **10.6 ウィンドウのドラッグ移動 (`osbook_day10f`)** (`10/10.6_Dragging_Windows_with_Mouse.ipynb`) (Issue #86)
  - マウス左ボタン押下判定、最前面を除くレイヤ探索（`FindLayerByPosition`）と追従移動
- [x] **10.7 ウィンドウだけドラッグ移動 (`osbook_day10g`)** (`10/10.7_Draggable_Layer_Flags.ipynb`) (Issue #87)
  - デスクトップ背景レイヤがドラッグされてしまうバグの修正（`draggable_` フラグ設計）
- [x] **第10章 演習問題** (`10/10_Exercises.ipynb`) (Issue #88)
  - 境界クランプ・透過クリッピング・3DベベルGUI・帯域浪費・3重交差・BackBufferストライド正規化・ドラッグFSMとSRP遮蔽・C++20単体検証・10問自己採点テスト・7軸レーダーチャート

### 第11章 タイマとACPI (`11/`)
- [x] **11.1 ソースコード整理 (`osbook_day11a`)** (`11/11.1_Kernel_Modularization.ipynb`) (Issue #89)
  - 肥大化した `main.cpp`（375→126行・66.4%削減）を9つの `Initialize*()` サブシステムへ分離、`message.hpp` 新設と `ArrayQueue` (`queue.hpp`) 廃止→`std::deque<Message>` 移行（fill-constructor `(32)` 罠の解剖）、`Mouse` クラス化＋`shared_ptr` ラムダ捕捉、13段階初期化依存 DAG 検証
- [x] **11.2 タイマ割り込み (`osbook_day11b`)** (`11/11.2_Local_APIC_Timer_Interrupts.ipynb`) (Issue #90)
  - Local APIC タイマ MMIO レジスタ（LVT Timer `0xFEE00320` を `0x00010020`→`0x00020041` Periodic/Unmasked 化、DCR `0b1011` `1:1` 分周、`kCountMax` `0xFFFFFFFF` による約4.295秒周期数理）、`InterruptVector::kLAPICTimer = 0x41` 優先度調停 (`0x41 > 0x40`)、IDT Interrupt Gate `0x8E00` 排他制御と EOI (`0xFEE000B0`) 忘れデッドロック Fault Injection、C++20/Python 検証・3図版再現
- [x] **11.3 細かく時間を計る (`osbook_day11c`) (含 コラム11.1: volatileの必要性)** (`11/11.3_Tick_Counter_and_Volatile_Keyword.ipynb`) (Issue #91)
  - `initial_count = 0x1000000u`（1GHzバス時約 16.777ms / 59.60Hz・256倍細粒度化）、`TimerManager` 導入（`volatile unsigned long tick_{0}` 64bit LP64 寿命と `new TimerManager` 先行生成不変条件）、`LAPICTimerOnInterrupt()` によるキュー非経由直接更新、`cli`/`CurrentTick()`/`sti` + `%010lu` 表示と `sti\n\thlt` Interrupt Shadow 省電力ループ・Lost Wakeup 実証、コラム11.1（`volatile` の LICM 無限ループ・空ループ消滅防止を GCC 13 `-std=c++20 -O2` 実アセンブリ比較・`-Wvolatile`・`std::atomic` 対比で検証）、C++20/Python 検証・3図版再現
- [x] **11.4 複数のタイマとタイムアウト通知 (`osbook_day11d`)** (`11/11.4_Priority_Queue_TimerManager.ipynb`) (Issue #92)
  - `osbook_day11c` → `osbook_day11d` 全5ファイル差分（`+83 / -15`）、`Timer` クラスと反転 `operator<`（`lhs.Timeout() > rhs.Timeout()`）による $\mathcal{O}(1)$ 参照 / $\mathcal{O}(\log N)$ 二分 Min-Heap と Strict Weak Ordering・Max-Heap 餓死バグ実証、番兵 `Timer{ULONG_MAX, -1}` による空チェック排除、`Message::kTimerTimeout` 24B タグ付き共用体、`TimerManager::Tick()` の `while (true)` 同刻全消化（`t=600` で `value=6` と `-1` 同時通知）・Use-After-Pop 防止・`AddTimer`/再入保護、ゼロドリフト周期再登録（`msg.arg.timer.timeout + 100` vs `CurrentTick() + 100`）、C++20/Python 検証・3図版再現
- [x] **11.5 ACPI PMタイマとRSDP (`osbook_day11e`)** (`11/11.5_ACPI_Tables_and_RSDP_Validation.ipynb`) (Issue #93)
  - `osbook_day11d` → `osbook_day11e` 全8ファイル差分（`+115 / -18`）、LAPICバス周波数依存性（41.7倍環境差）と 3.579545 MHz ACPI PM タイマ基準時計の動機、UEFI `ConfigurationTable` での `gEfiAcpiTableGuid` 探索と System V AMD64 ABI (`RDX`) 経由 `KernelMainNewStack` 引数渡し、36B `__attribute__((packed))` `RSDP` 構造体と40B末尾パディング罠・`XSDT` 36B非整列、8bit剰余チェックサム（`SumBytes<T>`/`SumBytes<uint8_t>`特殊化・20B/36B二重検証・`strncmp(..., 8)`・相殺エラー限界）、C++20/ASan/UBSan検証・Python再現・3図版生成
- [x] **第11章 演習問題** (`11/11_Exercises.ipynb`) (Issue #94)
  - 第11章全5節＋コラム11.1総合演習：13段階初期化DAG・`deque(32)`罠・`Mouse` `shared_ptr`寿命、LVT Timer `0x00020041`/DCR `0b1011`・EOI忘れデッドロック、256倍細粒度化・`sti;hlt` Interrupt Shadow・`volatile` LICM防止、Min-Heap反転 `operator<`・番兵 `ULONG_MAX`・24B `Message`・ゼロドリフト再登録、3.579545MHz ACPI PM・UEFI GUID探索・36B `RSDP` 20B/36Bチェックサム、C++20/ASan/UBSan検証・10問自己採点テスト・5軸レーダーチャート

### 第12章 キー入力 (`12/`)
- [x] **12.1 FADTを探す (`osbook_day12a`)** (`12/12.1_Locating_ACPI_FADT.ipynb`) (Issue #95)
  - `osbook_day11e` → `osbook_day12a` 差分（`kernel/acpi.hpp` +38 / `kernel/acpi.cpp` +47）、36B `DescriptionHeader` (`strncmp(..., 4)`・`%.4s`・可変長 `SumBytes`)、`XSDT` 走査 (`Count()=(length-36)/8`、`&header+1` +36B 非整列オフセット `36%8==4` と UBSan 回避 `std::memcpy`)、276B `FADT`（歴史的署名 `"FACP"`・`pm_tmr_blk` @ +76・`flags` @ +112 `TMR_VAL_EXT` Bit 8・`extern const FADT* fadt`）、6大 Fault Injection を C++20/ASan/UBSan・Python・300 DPI 図版 3 枚で検証完了
- [x] **12.2 ACPI PMタイマを使う (`osbook_day12b`)** (`12/12.2_Calibrating_LAPIC_Timer_with_ACPI_PM.ipynb`) (Issue #96)
  - `osbook_day12a` → `osbook_day12b` 全7ファイル差分 (`+40 / -23`、`81df70c` タグ整理含む)、NTSC由来 `kPMTimerFreq = 3579545` Hz と PMIO `IoIn32(fadt->pm_tmr_blk)`、`acpi::WaitMilliseconds(unsigned long msec)` の 64bit 型昇格・100ms 量子化誤差 (`357,954 ticks`, `-1.4 ppm`)・24bit (`4.687s`) / 32bit (`1200s`) ラップアラウンド 2段階待機 (`end &= 0x00ffffffu`, `if (end < start)`)、`InitializeLAPICTimer()` による `lapic_timer_freq = static_cast<unsigned long>(elapsed) * 10` 較正と `kTimerFreq = 100` Hz (`10ms/tick`) 正規化（24MHz〜1GHz 41.7倍差の解消）を C++20 (`static_assert` 28件・ASan/UBSan)・Python・300 DPI 図版 3 枚で検証完了
- [x] **12.3 USBキーボードドライバ (`osbook_day12c`)** (`12/12.3_USB_HID_Keyboard_Driver.ipynb`) (Issue #97)
  - `osbook_day12b` → `osbook_day12c` 全9ファイル差分 (`+67 / -16`・機能変更5ファイル + タグ整理4ファイル)、USB HID Boot Protocol (`Class=3, SubClass=1, Protocol=1`, `SET_PROTOCOL(0)`) と 8B 入力レポート (Byte 0 Modifier / Byte 1 Reserved / Bytes 2..7 6KRO & `0x01 ErrorRollOver`)、`HIDKeyboardDriver::OnDataReceived()` のスロットシフト耐性と `prev_buf.begin()` Byte 0 誤爆落とし穴 (`LAlt+'a'`, `LGUI+'e'`)、`keycode_map[256]` (71キー変換 & `0x29`/`0x2A→0x08` 挙動)、`Message::kKeyPush` 24B共用体不変性、`InitializeKeyboard(*main_queue)` 非同期初期化順序不変条件を C++20 (`static_assert` 27件・ASan/UBSan)・Python・300 DPI 図版 3 枚で検証完了
- [x] **12.4 モディファイアキー (`osbook_day12d`)** (`12/12.4_Handling_Modifier_Keys_Shift_Ctrl.ipynb`) (Issue #98)
  - `osbook_day12c` → `osbook_day12d` 全4ファイル差分 (`+51 / -9`、実コード `+41 / -9`)、`HIDKeyboardDriver::ObserverType` (`void(uint8_t modifier, uint8_t keycode)`) 拡張と `SubscribeKeyPush(ObserverType)` 統一、`prev_buf.begin() + 2` 修正による Byte 0 衝突（`RShift(0x20)+'3'(0x20)→'#'`, `LAlt+'a'`, `LGUI+'e'`, `RCtrl+'m'`）根治、`kLControlBitMask`〜`kRGUIBitMask` 8種ビットマスクと `keycode_map_shifted[256]`（48キー変化・23キー不変・`0x32`/`0x35→'~'`）、`Message::arg.keyboard.modifier` 24B不変拡張と `main.cpp` 無修正互換を C++20 (`static_assert` 37件・ASan/UBSan)・Python・300 DPI 図版 3 枚で検証完了
- [x] **12.5 テキストボックス (`osbook_day12e`)** (`12/12.5_Drawing_Interactive_Textbox.ipynb`) (Issue #99)
  - `osbook_day12d` → `osbook_day12e` 全7ファイル差分 (`+80 / -29`、実コード `+68 / -11`・タグ整理 `-18 / +12`)、`ToColor(uint32_t)` の `kernel/graphics.hpp` 昇格と `constexpr` ODR 回避、`DrawTextbox(writer, pos, size)` の凹み 3D ベベル (`0x848484` / `0xc6c6c6` / `0xffffff`) と `{0, size.y}` / `{size.x, 0}` 1px 境界幾何、`InitializeTextWindow()` (`160×52` `"Text Box Test"`, `{350, 200}`, `SetDraggable(true)`, 左右 3px パディング対称)、`InputTextWindow(char)` (`max_chars=18`, `'\b'` 白塗り消去, `c >= ' '` 制御文字ガード, `1ceef4e` `text_window_value[18]` 削除, `Draw(text_window_layer_id)` 部分再描画) を C++20 (`static_assert` 28件・ASan/UBSan)・Python・300 DPI 図版 3 枚で検証完了
- [x] **12.6 カーソル (`osbook_day12f`)** (`12/12.6_Blinking_Text_Cursor_with_Timer.ipynb`) (Issue #100)
  - `osbook_day12e` → `osbook_day12f` 3コミット（`cb8a4b2`, `7c1d20c`, `d4cc19f`）・3ファイル差分 (`+36 / -13`, 実コード `+28 / -1`)、`DrawTextCursor(bool)` (`{8+8*i, 29}`, `{7, 15}`, 非XOR黒/白描画と `y=29` 1pxはみ出し残像防止)、`max_chars=(Width-16)/8-1=17` 境界と `18` 枠破壊Fault、0.5秒周期 `kTextboxCursorTimer=1`/`kTimer05Sec=50` ゼロドリフト再登録 (`msg.arg.timer.timeout + kTimer05Sec`)、`textbox_cursor_visible` 非同期状態の無害性、`cli`/`sti` による `TimerManager::AddTimer` 競合保護を C++20 検証ソース (`static_assert`・CMake登録)・Python・300 DPI 図版 3 枚で検証完了（※ホスト `g++`/ASan/UBSan/`cmake` 実行コマンドは権限プロンプトのタイムアウトにより未実行）
- [x] **第12章 演習問題** (`12/12_Exercises.ipynb`) (Issue #101)
  - 第12章全6節（`osbook_day12a`〜`12f`）総合演習：36B `DescriptionHeader`・XSDT非整列+36B (`std::memcpy`)・276B `FADT` `'FACP'`、3.579545MHz PMタイマ24/32bitラップ2段階待機と4環境100Hz正規化、USB HID Boot 8B 6KRO・スロットシフト耐性・71キー写像・24B `Message`、`prev_buf.begin()+2` 衝突4件根治・8bitマスク・48キー変化、`constexpr ToColor`・凹み3Dベベル `DrawTextbox`・`InputTextWindow` FSM、`DrawTextCursor` `{8+8*i,29}` `{7,15}`・`max_chars=17`・0.5sゼロドリフト・`cli`/`sti` 保護、E2E統合、C++20/ASan/UBSan検証、12問自己採点テスト・6軸レーダーチャート

### 第13章 マルチタスク(1) (`13/`)
- [x] **13.1 マルチタスクとコンテキスト** (`13/13.1_Multitasking_and_CPU_Context.ipynb`) (Issue #102)
  - `osbook_day12f` 単一イベントループの限界（Head-of-Line ブロッキング・`180ms` 処理で 17 ticks 遅延）、並行 vs 並列、時分割多重数理（$T_q=20\text{ms}, T_{\text{sw}}=5\mu\text{s}$ で $\eta=99.975\%$, $L_{\max}(N=3)=40.015\text{ms}$）、協調的 vs プリエンプティブ、MikanOS `TaskContext` (704B = `0x2C0`, `alignas(16)`, `fxsave_area` @ `0xC0`, `MXCSR=0x1F80` @ `0xD8`, `RFLAGS=0x0202`)、タスク独立スタックの必然性、5状態遷移 FSM、5大 Fault Injection を Python シミュレーション・300 DPI 図版 3 枚（目視確認済）・Notebook 全セル実行ゼロエラー・`pytest` 単体テスト・C++20 検証コード (`src/ch13/os_chapter13_multitasking_intro.cpp`, CMake 登録済 ※ホスト `g++` コンパイル実行はコマンド権限拒否により未実行) で完了
- [x] **13.2 コンテキストの切り替えに挑戦 (`osbook_day13a`) (含 コラム13.1: スタックのアライメント制約)** (`13/13.2_Manual_Context_Switch_and_Stack_Alignment.ipynb`) (Issue #103)
  - `osbook_day12f` → `osbook_day13a` 全3ファイル差分 (`+161 / -11`, 全9コミット進化 `bafc937`→`bd7c64e`)、`GetCR3` / `SwitchContext` アセンブリ（`lea rax,[rsp+8]`・`fxsave`/`fxrstor`・5ワード `o64 iret` フレーム・`rdi` 最終復元・`mov ax,cs` 上位48bit残骸挙動）、`alignas(16)` 必須性（`__attribute__((packed))` で `alignof==1`、16B vs 64B 整理）と `MXCSR=0x1F80`（`38ac202`）、コラム 13.1 `task_b_ctx.rsp = (task_b_stack_end & ~0xflu) - 8`（`RSP % 16 == 8` / `movaps` `#GP(0)` 回避）、協調的ピンポン停止現象を C++20/ASan/UBSan/CMake/ctest（警告ゼロ）・Python・300 DPI 図版 3 枚（目視確認済）・Notebook 全 11 セル実行ゼロエラーで完了
- [x] **13.3 コンテキストスイッチの自動化 (`osbook_day13b`)** (`13/13.3_Preemptive_Multitasking_with_Timer.ipynb`) (Issue #104)
  - `osbook_day13a` → `osbook_day13b` 全4コミット・8ファイル差分 (`+100 / -35`)、`kernel/task.hpp` / `task.cpp` 分離（`Makefile` `+task.o`・無名名前空間 `current_task`・`rsi=42→43` `9475ec7`）、20ms 周期タイマ（`kTaskTimerPeriod=2`, `kTaskTimerValue=INT32_MIN`, IEEE 754 `freq*0.02` 切り捨て検証）、`TimerManager::Tick()` の `bool` 戻り値化と同刻タイマ（`tick=50` カーソル点滅）同時消化＋自己再登録、`NotifyEndOfInterrupt()` 先行移動の必然性（`ISR[0x41]` デッドロック防止）、`Interrupt Gate 0x8E00` 下の `RFLAGS.IF` 二段ライフサイクル・独立スタックフレーム凍結、`sti\n\thlt` 復帰と `day13a` vs `day13b` 比較（`draw_race_hits=40`）、6大 Fault Injection を C++20/ASan/UBSan/CMake/ctest（警告ゼロ）・Python・300 DPI 図版 3 枚（目視確認済）・Notebook 全 11 セル実行エラーゼロで完了
- [x] **13.4 マルチタスクの検証 (`osbook_day13c`)** (`13/13.4_Verifying_Concurrent_Execution.ipynb`) (Issue #105)
  - `osbook_day13b` → `osbook_day13c` 1コミット・1行差分（`3744ab7`: `kTaskTimerPeriod` `0.02`→`1.0` / `2`→`100` ticks・次タグ `6bf6757` で Revert）、最大入力遅延 `20ms→1000ms`・`Hello Window` `+101` tick 階段ジャンプ・`kTimer05Sec=50` カーソル二重反転エイリアシング（6.0s 中 2 回消費）、実ウィンドウ幾何（既定 `40px` ギャップ / `dx≥41px` 重複）、共有 `mutable LayerManager::back_buffer_` ティアリング（非保護 `40/120` 破壊 vs `Draw()` 全体 `cli/sti` `500μs`・xHCI `120` 欠落 vs 第15章 `kLayer` キュー）、共有リソース 6 点監査、非原子的 RMW ロストアップデート (`500/2000`)、`sti` 忘れ永久フリーズ、`console` 混線を C++20/ASan/UBSan/CMake/ctest（警告ゼロ）・Python・300 DPI 図版 3 枚（目視確認済）・Notebook 全 11 セル実行エラーゼロで完了
- [x] **13.5 タスクを増やす (`osbook_day13d`)** (`13/13.5_Implementing_Task_and_TaskManager.ipynb`) (Issue #106)
  - `osbook_day13c` → `osbook_day13d` 全4コミット（`6bf6757`〜`0ce101b`）・5ファイル差分 (`+110 / -48`, `kTaskTimerPeriod` `1.0s→0.02s` Revert 含む)、`Task` クラス（`kDefaultStackBytes=4096`, `alignas(16)`, `TaskFunc = void(uint64_t, int64_t)`）、`TaskManager`（`std::vector<std::unique_ptr<Task>>` アドレス安定性 0 回移動 vs `vector<Task>` 4 回再確保 / 15 ステップ無効化、Task #1 Main 遅延キャプチャ、Fluent Interface）、同一 `TaskIdle` 関数共有（`0xdeadbeef` / `0xcafebabe` と `int32` 負数化回避）、$N=4$ ラウンドロビン（周期 80ms・最悪遅延 60ms・`HLT` アイドル 50%）・$N=1$ 自己スイッチ・$N=1\sim16$ スケーリング、5 大落とし穴（`#include <memory>` 欠落 GCC 13 実エラー再現・4KiB スタック +84B 超過リスク・`SwitchContext` 後 `index` 更新 3/4 破壊・`&stack_[stack_size]` 境界外 UB・`sti` 後 `NewTask()` 再確保 2 回）を C++20/ASan/UBSan/`-Werror`/CMake/ctest（警告ゼロ）・Python・300 DPI 図版 3 枚（目視確認済）・Notebook 全 11 セル実行エラーゼロ・`pytest` 全 835 件パスで完了
- [x] **第13章 演習問題** (`13/13_Exercises.ipynb`) (Issue #107)
  - 第13章全5節＋コラム13.1（`osbook_day12f` → `osbook_day13a`〜`13d`）総合演習：704B `TaskContext`/`FXSAVE`/`MXCSR=0x1F80`/時分割効率99.975%/5状態FSM、`SwitchContext`/`o64 iret`/上位48bit残骸/コラム13.1 `RSP%16==8`、20msプリエンプティブ周期タイマ/`INT32_MIN`/`tick=50`同刻消化/先行EOI、`day13c` `1.0s`エイリアシング/40px幾何/`back_buffer_`3方式/RMWロストアップデート(`500/2000`)、`Task`/`TaskManager`/`unique_ptr`安定性(`0`移動 vs `4`再確保/`15`ステップ無効化)/`N=4` 80msラウンドロビン(HLT 50%)/5大落とし穴、E2E 5段階進化、C++20/CMake/`ctest`/`-Werror`警告ゼロ検証（全6テストパス※MSYS2はlibasan/libubsan未同梱のためASan/UBSanスキップ）、300 DPI 図版2枚（視覚検収済）、Notebook 全22セル実行エラーゼロ、10問自己採点テスト(100%)・5軸レーダーチャート、`tests/test_ch13_exercises.py` (9/9) & Ch13全40件パス

### 第14章 マルチタスク(2) (`14/`)
- [x] **14.1 スリープしてみる (`osbook_day14a`)** (`14/14.1_Task_Sleep_and_Run_Queue.ipynb`) (Issue #108)
  - `osbook_day13d` → `osbook_day14a` 全5コミット（`216e3e2`, `e790ec9`, `4a22c5f`, `fae3c5d`, `591b74c`）・4ファイル差分 (`+108 / -33`, 正味 `+75`)、`tasks_` 所有プールと `running_` (`std::deque<Task*>`) 分離、`Error::kNoSuchTask` (22)、`Task::ID()`/`Sleep()`/`Wakeup()` Fluent Interface (`Task&`)、`SwitchTask(bool current_sleep = false)`、`Sleep` 3分岐・`Wakeup` 冪等性、`e790ec9` 先頭スリープ・ダブルポップバグ vs `4a22c5f` 修正 (`N=1..4`)、`fae3c5d` `taskb_id` 動的取得、4タスク 80ms→3タスク 60ms / TaskB 25%→0% / HLT 50%→66.7%、6大落とし穴監査を C++20/GCC 15.2 `-Werror`/CMake/`ctest`（警告ゼロ）・Python・300 DPI 図版 3 枚（視覚検収済）・Notebook 全 11 セル実行エラーゼロ・`pytest`（`tests/test_ch14_task_sleep.py` 5/5 & 関連26/26パス）で完了
- [x] **14.2 イベントが来たら起床する (`osbook_day14b`)** (`14/14.2_Per_Task_Event_Queue_and_Wakeup.ipynb`) (Issue #109)
  - `osbook_day14a` → `osbook_day14b` 全6コミット（`fb32b7a`, `cc6d2fd`, `ffe05c3`, `f43c13b`, `9a850e6`, `69c48c9`）・9ファイル差分 (`+93 / -62`, 正味 `+31`)、グローバル `::main_queue = new std::deque<Message>(32)` 廃止（起動時偽 `kInterruptXHCI` `32→0` 件解消）とタスク固有 `Task::msgs_{}` (`std::deque<Message>{}`)、`Task::SendMessage(msg)` (`push_back` + 自動 `Wakeup()` 冪等性) / `ReceiveMessage()` (`std::optional<Message>`)、`TaskManager::SendMessage(id, msg)` (`Error::kNoSuchTask`) / `CurrentTask()`、3 通知元（`IntHandlerXHCI` / `HIDKeyboardDriver` ステートレスラムダ / `TimerManager::Tick`）の `SendMessage(1, ...)` 統一と初期化シグネチャ簡素化、`cli`〜`ReceiveMessage()`〜`main_task.Sleep()`〜復帰後 `sti` による Lost Wakeup 防止と `hlt` 不要化、初期化順序 4 コミット進化（`f43c13b` xHCI 後置 / `69c48c9` 冗長 `sti` 削除）、500 ms 25 スロット比較（Main 無駄ポーリング `7→0`, TaskB `6→9`, HLT `12→16`）と 6 大落とし穴監査を C++20/GCC 15.2 `-Werror`/CMake/`ctest`（警告ゼロ・LP64 `sizeof(Message)==24` 検証）・Python・300 DPI 図版 3 枚（視覚検収済）・Notebook 全 11 セル実行エラーゼロ・`pytest`（`tests/test_ch14_per_task_event_queue.py` 5/5 & Ch14 全 10/10 パス）で完了
- [x] **14.3 性能測定** (`14/14.3_Benchmarking_Task_Sleep_Efficiency.ipynb`) (Issue #110)
  - 新規タグなし（`osbook_day13d` 常駐RR vs `osbook_day14b` `Main` イベント駆動スリープの定量比較・`14.4`/`14.5` 優先度上限プレビュー）、$S_{\text{13d}}(N_{\text{idle}})=1/(2+N_{\text{idle}})$ vs $S_{\text{14b}}(N_{\text{idle}})=1/(1+N_{\text{idle}})$ 導出（`N_idle=2` で `0 Hz` 理論 `4/3=1.333×` / `2 Hz` カーソル込 `160/125=1.280×` / 優先度上限 `480/125=3.840×`）、4指標分離（スケジューラ枠% vs HW稼働% `50%→36%`/`4%` vs 有効仕事 vs `Main` 起床レイテンシ `40〜60 ms`）、`Main` 再描画トラフィック `208.00→0.67 MB` (`312.5×` 削減)・ポアソン到着率臨界 `14.38 Hz`・`TaskB` 反復コスト分解（`Draw(160×52)` `66,560 B`）・6大落とし穴 M1〜M6（100ms量子化最大40% vs 10s 0.40%・`printk` 30.8倍・`int32` 0.60h・`HLT` 10ms tick起床）を C++20/GCC 15.2 `-Wall -Wextra -Wpedantic`/CMake/`ctest`（警告ゼロ・ホストマイクロベンチマーク `4.01 ms` vs `6.27 ms` 実測）・Python・300 DPI 図版 3 枚（視覚検収済）・Notebook 全 12 セル実行エラーゼロ・`pytest`（`tests/test_ch14_benchmark_sleep.py` 5/5 & Ch14 全 15/15 パス）で完了
- [x] **14.4 タスクに優先度を付ける (`osbook_day14c`)** (`14/14.4_Multi_Level_Priority_Scheduling.ipynb`) (Issue #111)
  - `osbook_day14b` → `osbook_day14c` 全5コミット（`a6d2e58`, `3b5d0c8`, `bd8f004`, `b859136`, `60cbd9a`）・5ファイル差分 (`+122 / -41`, 正味 `+81`・`kernel/main.cpp` は機能変更ゼロで `Main=lv3`, `TaskB/Idle1/Idle2=lv1`)、`Task::kDefaultLevel=1` / `TaskManager::kMaxLevel=3`、`std::array<std::deque<Task*>, 4> running_`・`current_level_`・`level_changed_`、`SwitchTask()` 定常 $\mathcal{O}(1)$ / 再探索 $\mathcal{O}(L)$、`Sleep()` 冪等化 & C++17 互換 `Erase()` (`b859136`)、`Wakeup(level=-1)` レベル保持と `ChangeLevelRunning()` 3分岐（自己降格 `push_front` + `current_level_` 即時更新）、`3b5d0c8` 実バグ2件（実行中 `Wakeup` キュー未移動 / `empty()` 誤判定）と 6大落とし穴 P1〜P6（`level > kMaxLevel` 上限欠落・餓死・全タスク睡眠 UB）、`Main` 起床遅延 `40〜60 ms → 0〜20 ms`（平均 `10 ms`）・`TaskB` `day14c=32.0%` vs `day14d` 予告 `96.0%` (`3.00×` / `day13d` 比 `3.84×`) を C++20/GCC 15.2 `-Werror`/CMake/`ctest`（警告ゼロ）・Python・300 DPI 図版 3 枚（`fig14_10`〜`fig14_12` 視覚検収済）・Notebook 全 12 セル実行エラーゼロ・`pytest`（`tests/test_ch14_priority_scheduling.py` 5/5 & Ch14 全 20/20 パス）で完了
- [x] **14.5 アイドルタスク (`osbook_day14d`)** (`14/14.5_Idle_Task_with_HLT.ipynb`) (Issue #112)
  - `osbook_day14c` → `osbook_day14d`（1コミット `67b7722` `2019-09-17`・3ファイル生差分 `+14/-21` / 純機能差分 `+10/-7`、`kernel/task.hpp` 機能変更なし）、`TaskIdle` の `kernel/task.cpp` 無名名前空間移設（`printk` 削除で共有 `console` 競合と 4KiB スタック浪費回避）と `TaskManager()` での最低優先度 `level 0` 番兵常駐登録（`task_manager == nullptr` 回避 & `kDefaultLevel=1` 誤登録防止のため `SetLevel(0).SetRunning(true)` + `running_[0].push_back(&idle)`）、`TaskID` 採番シフト（`Main=1`, `Idle=2`, `TaskB=3`）と 14.1 `fae3c5d` 動的 `taskb_id` の伏線回収、`TaskContext` 704B（`align=16`, `RSP%16==8`, `RFLAGS=0x0202`, `MXCSR=0x1F80`, `rdi=2`, `rsi=0`）、10s 500スロット（2Hz カーソル）`TaskB` 稼働時 `96.0%`（`day14c` 比 `3.00×` / `day13d` 比 `3.84×`）・`'s'` 睡眠時 `Idle(HLT)` `96.0%`（非 HLT 稼働 `4.0%`）・動的 `'s'→HLT→'w'`（`19/19/19`）・100Hz 周期ティック起床（`1,000` vs Tickless `20`, `50×`）・6大落とし穴 I1〜I6 を C++20/GCC 15.2 `-Werror`/CMake/`ctest`（ch14 5/5 パス）・Python・300 DPI 図版 3 枚（`fig14_13`〜`fig14_15` 視覚検収済）・Notebook 全 12 セル（コード 6 セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch14_idle_task.py` 5/5 & Ch14 全 25/25 パス）で完了
- [x] **第14章 演習問題** (`14/14_Exercises.ipynb`) (Issue #113)
  - 第14章全5節（`osbook_day13d` → `day14a`〜`14d`）総合演習：ランキュー分離・`kNoSuchTask(22)`・`e790ec9` ダブルポップ修正 (`4a22c5f`)・`fae3c5d` 動的 `taskb_id`、偽32件廃止・`Task::msgs_`・`cli`/`sti` Lost Wakeup 防止、$S_{\text{13d}}$ vs $S_{\text{14b}}$・`0 Hz` `1.333×` / `2 Hz` `1.280×` / 優先度上限 `3.840×`・再描画転送量 `208.00→0.67 MB` (`312.5×` 削減)・M1〜M6、4段優先度キュー・定常 $\mathcal{O}(1)$/再探索 $\mathcal{O}(L)$・`Erase()`・`ChangeLevelRunning()` 自己降格・`3b5d0c8` 実バグ2件・起床遅延 `40〜60→0〜20 ms`（平均 `10 ms`）・餓死実証、`TaskIdle` `level 0` 番兵・IDシフト (`Main=1, Idle=2, TaskB=3`)・`TaskB` 稼働 `96%` vs `'s'` 睡眠 `HLT` `96%`・動的 `'s'→HLT→'w'` (`19/19/19`)・100Hz 起床 `1,000` vs Tickless `20` (`50×`)・I1〜I6、E2E進化比較、C++20 検証コード (`src/ch14/os_chapter14_exercises.cpp`, `CMakeLists.txt` 登録済 ※ホスト `g++`/ASan/UBSan/`cmake`/`ctest` は権限プロンプトタイムアウトのため未実行)、300 DPI 図版2枚（`fig14_ex1`/`fig14_ex2` 視覚検収済・警告ゼロ）、Notebook 全22セル実行エラーゼロ、`pytest` Ch14 `32 passed, 1 skipped`（警告ゼロ）、10問自己採点テスト(100%)・5軸レーダーチャート

### 第15章 ターミナル (`15/`)
- [x] **15.1 ウィンドウ描画はメインスレッドで (`osbook_day15a`)** (`15/15.1_Delegating_Window_Draw_to_Main_Task.ipynb`) (Issue #114)
  - `osbook_day14d` → `osbook_day15a` 全2コミット（`2ac44ab` レビュータグ削除 `+0/-6` + `a0615ac` 機能本体4ファイル `+75/-1`）、LP64 `Message` `24B→32B`（`src_task@8`, `arg.layer` 16B で共用体拡大ゼロ）、`ProcessLayerMessage`（`Move`/`MoveRelative` 2回描画 vs `Draw` 1回描画）、`kLayer`→`kLayerFinish` 同期ハンドシェイクによる `back_buffer_` 競合 `40/40→0/40` 解消（`2 ctx_sw/frame`, IRQ 禁止時間増大回避）、6大落とし穴 L1〜L6（`TaskB` 内側 `sti` 漏れ `IF=0` リーク `9/10`・シャドーイング・`ID=1` ハードコード・ウィンドウ単位ティアリング・`Move` NULL 逆参照 & 返信忘れデッドロック・`message.hpp` `<cstdint>` 欠落）を C++20/GCC 13.3 `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・1/1 パス）・Python・300 DPI 図版3枚（視覚検収済・警告ゼロ）・Notebook 全12セル実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch15_layer_message.py` 5/5 警告ゼロ・全体 882/882 パス）で完了
- [x] **15.2 アクティブウィンドウ (`osbook_day15b`) (含 コラム15.1)** (`15/15.2_Active_Window_Focus_Management.ipynb`) (Issue #115)
  - `osbook_day15a` → `osbook_day15b` 全12コミット（`fcfd28b`〜`02e2095`）・8ファイル生差分 `+241/-59` / 機能差分7ファイル `+213/-47`、`Window` 仮想デストラクタ & 仮想 `Activate()`/`Deactivate()`、`ToplevelWindow` & `InnerAreaWriter`/`InnerSize()=(152,24)`/`max_chars=17`（`day12e`/`12f`/`14d`/`15a` 座標完全一致）、`DrawWindowTitle`（`#000084`/`#848484`）、`LayerManager::GetHeight()` & `ActiveLayer`（`GetHeight(mouse_layer_)-1` 昇格・背景 `Activate(0)`・同一レイヤ早期リターン）、`kKeyPush` フォーカスルーティング、**コラム15.1**（`title_` `std::string` 化・SSO 15B 境界 `12/13/12 B`・`newlib_support.c` 6スタブ＋`<sys/stat.h>` `90dfdf0`）、実バグ F1（`InitializeMouse()` 前 `Activate()` で `Hide()`＋未初期化 `window_area` UB）＋6大落とし穴 F1〜F6（F3 `UpDown` イテレータ無効化修正済）を C++20 検証コード (`src/ch15/os_chapter15_active_window.cpp`, `CMakeLists.txt` 登録済 ※ホスト `g++` コマンドは権限プロンプトタイムアウトのため未実行)・Python・300 DPI 図版3枚（`fig15_4`〜`fig15_6` 視覚検収済・警告ゼロ）・Notebook 全13セル実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch15_active_window.py` 5/5・Ch15 10/10・全体 `887/887` パス）で完了
- [x] **15.3 ターミナルウィンドウ (`osbook_day15c`)** (`15/15.3_Creating_Terminal_Task_and_Window.ipynb`) (Issue #116)
  - `osbook_day15b` → `osbook_day15c` 全3コミット（`a4e7774` レビュータグ削除 `+0/-28`, `9cc6ac4` Terminal追加 `+150/-14`, `4724bbc` `kLayer(Draw)` 委譲 `+10/-2`）・9ファイル raw 差分 `+158/-42`（純増 `+116`）、`ToplevelWindow::kMarginX=8`/`kMarginY=28`、`Terminal`（`60×15` 文字・外枠 `496×276` / 内枠 `488×248`・カーソル `{4+8c,5+16r}` `7×15` px）、共通 `DrawTextbox` 抽出と `DrawTerminal` 1px 範囲外クリップ（`x=488, y=248` 計 `736 px`・背景 `0xc6c6c6` 残存）、`text_window` `{350,200}→{500,100}` 退避による4ウィンドウ重なり0、`TaskTerminal` (ID 4, Lv 1) と `Main` (Lv 3) の起動順妙、`9cc6ac4` 直接描画→`4724bbc` `kLayer(Draw)` 委譲と 6大落とし穴 T1〜T6（`if (!msg)` 後 `sti` 漏れ `IF=0` リーク `10/10`・`kLayerFinish` 無視による 2 回起床 `20`・変数 `msg` シャドーイング・`>` は `16.1` 実装の正確な注記）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・3/3 パス）・Python・300 DPI 図版3枚（`fig15_7`〜`fig15_9` 視覚検収済・警告ゼロ）・Notebook 全13セル実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch15_terminal_window.py` 5/5・Ch15 15/15・全体 `892/892` パス）で完了
- [x] **15.4 描画の高速化 (`osbook_day15d`)** (`15/15.4_Partial_Area_Redraw_in_LayerMessage.ipynb`) (Issue #117)
  - `osbook_day15c` → `osbook_day15d` 全4コミット（`b588db9`, `c13501c`, `cff2059`, `e48f900`）・5ファイル net `+50/-9`（per-commit raw `+57/-16`）、`LayerOperation::DrawArea` & `Message::arg.layer.{w, h}` 拡張（LP64 `32B→40B` / `arg.layer=24B` / `std::deque` 512B チャンク `16→12`）、`constexpr MakeLayerMessage()`、`LayerManager::Draw(id, area)`（全画面センチネル `{-1,-1}`・`area.pos += window_pos`・`operator&` 2D 交差クリッピング）、`Terminal::BlinkCursor()` の `b588db9` `y=4` オフバイワン残像バグ（最下行 7 px 残存）→ `e48f900` `y=5` 修正（残像 0 px）、`MikanTerm` `496×276 (136,896 px) → 7×15 (105 px)` による **`1,303.77×` 削減（99.923%・60s R+W `250.7 MiB → 196.9 KiB`）**、6大落とし穴 D1〜D6（未初期化 `window_area` UB・`||` 半側負センチネル・`IF=0` リーク継続・透過マウス層全走査・`<cstdint>` 欠落）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・4/4 パス）・Python・300 DPI 図版3枚（`fig15_10`〜`fig15_12` 視覚検収済・警告ゼロ）・Notebook 全13セル実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch15_partial_redraw.py` 5/5・Ch15 20/20・全体 `897/897` パス）で完了
- [x] **第15章 演習問題** (`15/15_Exercises.ipynb`) (Issue #118)
  - 第15章 15.1〜15.4 + コラム15.1（`osbook_day14d` → `day15a`〜`15d`、全21コミット・落とし穴24件）総合演習：LP64 `Message` `24B→32B→40B`（`deque` 512B チャンク `21/16/12`、`static_assert` と実行時実測一致）、`kLayer`/`kLayerFinish` 描画委譲（競合 `40→0/40`・`L1` `IF=0` リーク `9/10`）、`ToplevelWindow`/`InnerAreaWriter` (`152×24`/`max_chars=17`)・`ActiveLayer`・実バグ `F1`・コラム15.1 (`std::string` SSO 15B 境界・Newlib 6スタブ `EBADF/-1`)、`MikanTerm` (`60×15`・`496×276`/`488×248`)・1px クリップ `736 px`・無重複配置・`4724bbc` `T1`/`T2`（起床 `20`/無視 `10`/リーク `10`）、`DrawArea`・`MakeLayerMessage()`・`b588db9` `y=4` 残像 `7 px` → `e48f900` `y=5` 修正 `0 px`・**`1,303.77×` 削減（99.923%）**、E2E 比較、C++20/GCC 13.3 `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・5/5 パス）、300 DPI 図版2枚（`fig15_ex1`/`fig15_ex2` 視覚検収済・フォント警告ゼロ）、Notebook 全20セル実行エラーゼロ、`MPLBACKEND=Agg pytest`（Ch15 `27/27`・全体 `904/904` パス）、10問自己採点テスト(100%)・5軸レーダーチャート

### 第16章 コマンド (`16/`)
- [x] **16.1 ターミナルでキー入力 (`osbook_day16a`)** (`16/16.1_Routing_Key_Events_to_Active_Window.ipynb`) (Issue #119)
  - `osbook_day15d` → `osbook_day16a` 全8コミット（`a2576e3`〜`f894326`）・8ファイルネット差分 `+113/-38`（コミット生合計 `+133/-58`）、`layer_task_map` (`std::map<unsigned int, uint64_t>*`) による `active_layer`→担当タスク配送（`main.cpp` 4分岐・`TaskTerminal` 起動時 `cli/sti` 登録）、`CalcCursorPos()` 抽出（`y=5→4` 統一）、`InputKey(modifier, keycode, ascii)`（通常文字・`'\b'`・`'\n'`）・`Scroll1()`（`{{8,44},{480,224}} → {8,28}`＋最下行クリア）・`DrawArea(16×16=256 px, 534.75×)` 削減（Enter `488×248=121,024 px`）、実バグ修正（`b79354a` 配列61 vs 上限126 → `2d6e7fc` 128B修正・`6e3c92a` 末尾LF格納 → `f894326` NUL終端のみ）＋6大落とし穴 `K1`〜`K6` を C++20/GCC 13.3 `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・1/1 パス）・Python・300 DPI 図版3枚（`fig16_1`〜`fig16_3` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_key_routing.py` 5/5 警告ゼロ・全体 `909/909` パス）で完了
- [x] **16.2 echoコマンド (`osbook_day16b`)** (`16/16.2_Command_Line_Parsing_and_Echo.ipynb`) (Issue #120)
  - `osbook_day16a` → `osbook_day16b` 全7コミット（`57f770f`〜`1c63f62`）・4ファイル net `+67/-21`（raw `+72/-26`）、`Terminal::Terminal()` 初期プロンプト `">"`（1行入力上限58文字）、`ExecuteLine()` `strchr(&linebuf_[0], ' ')` in-place 分割（ヒープ割当ゼロ）& 4分岐（`echo <args>` / 引数なし `echo` / 空行抑止 `342393c` / `no such command` `c166c93`）、`Terminal::Print(const char* s)`（`newline` ラムダ・60列折り返し・`Scroll1()` 連動）、実バグ修正（`c166c93→1c63f62` 引数なし `echo` NULL 逆参照 `E1`）＋6大落とし穴 `E1`〜`E6`（`cursor_visible_` 不整合/`strchr` 空白境界/60文字+`'\n'`二重改行/BSで`'>'`消去/`DrawCursor`10回・Enter `121,024 px`）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・2/2 パス）・Python・300 DPI 図版3枚（`fig16_4`〜`fig16_6` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_echo_command.py` 5/5 警告ゼロ・Ch16 10/10・全体 `914/914` パス）で完了
- [x] **16.3 clearコマンド (`osbook_day16c`)** (`16/16.3_Implementing_Clear_Command.ipynb`) (Issue #121)
  - `osbook_day16b` → `osbook_day16c` 全2コミット（`8f31848` `-8`, `240c745` `+6`）・`kernel/terminal.cpp` 1ファイル net `+6/-8` (`197→195`行)、`FillRectangle(*window_->InnerWriter(), {4, 4}, {8*kColumns, 16*kRows}, {0, 0, 0}); cursor_.y = 0;`、`InnerSize (488×248 = 121,024 px)` の厳密4分割（`115,200` 消去 + `4,356` 黒余白 + `735` 暗枠 + `733` 未描画端）、6大落とし穴 `C1`〜`C6`（`cursor_.x=0` 暗黙依存/余剰引数・先頭空白/破壊的消去と転送帯域 `450 KiB`+`472.75 KiB`/`cursor_visible_` 位相/`C5 Writer()` 混同によるタイトルバー `8,160 px`・閉じるボタン `126 px`・未消去 `12,384 px` (`11,520`下+`864`右)/`strcmp` 線形コスト $\mathcal{O}(K)$）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・3/3 パス）・Python・300 DPI 図版3枚（`fig16_7`〜`fig16_9` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_clear_command.py` 5/5 警告ゼロ・Ch16 15/15・全体 `919/919` パス）で完了
- [x] **16.4 lspciコマンド (`osbook_day16d`)** (`16/16.4_Implementing_lspci_Command.ipynb`) (Issue #122)
  - `osbook_day16c` → `osbook_day16d` 全2コミット（`ab7ee99` `+12/-2`, `c68deff` `+5/-4`）・`kernel/terminal.cpp` 1ファイル net `+13/-2`（raw `+17/-6`, `195→206`行）、`pci::MakeAddress()` 32-bit ビット符号化と `CONFIG_ADDRESS (0x0cf8)`/`CONFIG_DATA (0x0cfc)` 実時間読取、`pci::ClassCode` (3 B) / `pci::Device` (7 B, `alignof=1`, `vendor_id` 未保持) / `devices[32]` (224 B)、出力書式比較（`ab7ee99` 33文字/34B vs `c68deff` 41文字/42B・最悪43文字/44B/64B・余裕20B）、6大落とし穴 `P1`〜`P6`（`P1` 非原子ペア競合と `IF=0` リークの皮肉・`P2` `sprintf` 境界・`P3` `<cstdio>` 欠落・`P4` 3引数呼出・`P5` `InitializePCI()` `%08x` LE 逆転 `0x0030030c`・`P6` 60×15 表示上限14台/32台上限 `kFull`/`2N` カーソル描画）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・4/4 パス）・Python・300 DPI 図版3枚（`fig16_10`〜`fig16_12` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_lspci_command.py` 5/5・Ch16 20/20・全体 `924/924` パス）で完了
- [x] **16.5 コマンド履歴 (`osbook_day16e`)** (`16/16.5_Command_History_with_Up_Down_Keys.ipynb`) (Issue #123)
  - `osbook_day16d` → `osbook_day16e` 全3コミット（`cfdeb11` `0/-2`, `1dfc4f3` `+51/0`, `ab695ed` `+1/-1`）・2ファイル net `+51/-2`（raw `+52/-3`、`terminal.hpp` `42→48`行 / `terminal.cpp` `206→249`行）、`cmd_history_` (`std::deque<std::array<char, 128>>`, `resize(8)` = `1,024 B`, 先頭挿入・末尾削除・添字参照すべて $\mathcal{O}(1)$ vs `vector` シフト `896 B`)、`cmd_history_index_{-1}`、USB HID `0x52`(Up→`+1`)/`0x51`(Down→`-1`, `ascii==0`)、`draw_area={{16,28+16y},{472,16}}` (`7,552 px`, `Enter` `121,024 px` 比 `1/16.03`, `'>'` 保護)、実バグ `H1`（`1dfc4f3` `linebuf_index_=0;` 先行代入で0件保存 → `ab695ed` 1行移動復旧）＋6大落とし穴 `H1`〜`H6`（`H2` `int`/`size_t` 符号混在/`H3` 空8枠と重複・再実行重複/`H4` 過大再描画・`cursor_.x` 上限未検査/`H5` `strcpy` 境界非検査と NUL 後残留バイト/`H6` 編集中入力喪失・未対応修飾キー再描画）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・5/5 パス）・Python・300 DPI 図版3枚（`fig16_13`〜`fig16_15` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_command_history.py` 5/5・Ch16 25/25・全体 `929/929` パス）で完了
- [x] **16.6 省電力化 (`osbook_day16f`)** (`16/16.6_Power_Saving_when_Inactive.ipynb`) (Issue #124)
  - `osbook_day16e` → `osbook_day16f` 全2コミット（`87a4bad` `0/-10`, `68e88c0` `0/-65`）・3ファイル net `+0/-75`（`main.cpp` `300→235` / `terminal.cpp` `249→241` / `terminal.hpp` `48→46`）、実差分は事前メモの「非アクティブカーソル停止」ではなく `TaskB` / `task_b_window` 完全削除（`S1` 明記）、`TaskTerminal` ID シフト `4→3`（`S4`）と起動直後 `MikanTerm` 初回アクティブ化、60s (6,000 ticks) 決定論的シミュレーションで HLT 滞在率 `0.00% → 98.00%`・再描画画素数 `101,849,400 → 3,007,800 px`（**`33.86×` 削減**・発展案 `bonus` はさらに **`5.88×` 削減 / `511,800 px`**）、6大監査項目 `S1`〜`S6`（`S2` `TaskTerminal` `IF=0` リーク `120`回/`S3` `main_window` 二重再描画 `240`回・`kLayerFinish` 無駄起床 `120`回/`S5` 100 Hz 割り込み継続 `6,000`回）を C++20/GCC `-Werror`/ASan/UBSan/CMake/`ctest`（警告ゼロ・6/6 パス）・Python・300 DPI 図版3枚（`fig16_16`〜`fig16_18` 視覚検収済・フォント警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`MPLBACKEND=Agg pytest`（`tests/test_ch16_power_saving.py` 5/5・Ch16 30/30・全体 `934/934` パス）で完了
- [x] **第16章 演習問題** (`16/16_Exercises.ipynb`) (Issue #125)
  - 第16章 16.1〜16.6（`osbook_day15d` → `day16a`〜`16f`、全24コミット・8ファイル net `+209/-105`・36監査項目）総合演習：`layer_task_map` キー配送・`linebuf_` 61→128 B 修正・`DrawArea(16×16=256 px, 534.75×)`、`strchr` in-place 分割・プロンプト `>` 入力上限58・`E1` NULL ガード修正、`InnerWriter()` 4分割 (`115,200+4,356+735+733=121,024 px`)・`C5 Writer()` 誤用破壊幾何 (`8,160/126/12,384 px`)、`pci::MakeAddress(0,1,0,0)=0x80000800`・LE 逆転 `0x0030030c`・`ab7ee99` 33文字→`c68deff` 41文字（防御的最悪43文字/64B余裕20B）・非原子 I/O 競合、`std::deque<std::array<char,128>>` (`1,024 B`)・HID `0x52`/`0x51`・`7,552 px` 部分再描画・`H1` 先行ゼロ代入修正、`16.6` 実差分 `TaskB`/`task_b_window` 完全削除 (`-75`行, `S1`)・IDシフト `4→3` (`S4`)・60s HLT `0.00%→98.00%`・画素数 `101,849,400→3,007,800 px` (`33.86×` 削減・発展案 `bonus` `511,800 px` / `5.88×`)・`S2` `IF=0` リーク `120`回、`src/ch16/os_chapter16_exercises.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` Ch16 `7/7` パス）、300 DPI 図版2枚（`fig16_ex1`/`fig16_ex2` 視覚検収済・警告ゼロ）、Notebook 全24セル（コード12セル）実行エラーゼロ、12問自己採点テスト(100%)・6軸レーダーチャート、`tests/test_ch16_exercises.py` (6/6) & Ch16 `36/36` パス

### 第17章 ファイルシステム (`17/`)
- [x] **17.1 ファイルとファイルシステム** (`17/17.1_Introduction_to_File_Systems_and_FAT.ipynb`) (Issue #126)
  - `ExitBootServices()` 後のファイルシステム必要性、5層抽象化スタック、セクタ/クラスタ/LBA/スラック領域数理（$C=S_c B_s$, 平均 $C/2$, `100 B × 1,000` @32 KiB = `32.77 MB` / 効率 `0.305%`）、`cluster >= 2` 起点の変換式と64bit乗算溢れ防止、FAT12/16/32 比較（`fatgen103` `CountOfClusters` `4085`/`65525`、FAT12 パック12bit往復、FAT32 実効28bit `& 0x0FFFFFFF`、EOC `>= 0x0FFFFFF8`、循環検知、ルートディレクトリ配置）、6大落とし穴 `F1`〜`F6`、`src/ch17/os_chapter17_fat_intro.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch17` 1/1 パス）、300 DPI 図版3枚（`fig17_1`〜`fig17_3` 視覚検収済・フォント警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch17_fat_intro.py` (5/5)
- [x] **17.2 BIOSパラメータブロック** (`17/17.2_FAT_BIOS_Parameter_Block_BPB.ipynb`) (Issue #127)
  - ブートセクタ（VBR 512 B）内 90 B `fat::BPB` 全27フィールド完全解析、`__attribute__((packed))` 欠落時の 6 B パディング崩壊（`90 B → 96 B`, `bytes_per_sector 11→12`, `fat_size_32 36→40`）と非整列フィールド 4箇所（`0x0B, 0x11, 0x13, 0x43`）の `std::memcpy`/`ReadLe16`/`ReadLe32` 回避、実機 `mkfs.fat -n 'MIKAN OS' -s 2 -f 2 -R 32 -F 32 -i 2323edb3` 復号とリトルエンディアン検証、FAT12/16 vs FAT32 `0x24` 以降 EBPB 分岐・`ext_flags`/`FSInfo`/`backup_boot_sector`・`0x55 0xAA`/`0x29`/`root_cluster>=2` 検証、`fatgen103` 領域オフセット導出（`FAT1=32/0x4000`, `FAT2=1,620/0xCA800`, `FirstDataSector=3,208/0x191000`, `CountOfClusters=203,196`, `fat_size_32=1,588` 検算）、`-s 2` vs `-s 8` 比較（平衡 `51.1k` / 固定 `fat_size_32` `50,799`）、FAT16 固定ルートディレクトリ（`32` sec）と 64 bit オフセット（`6,555,176,960 B`）、6大落とし穴 `B1`〜`B6`、`src/ch17/os_chapter17_fat_bpb.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch17` 2/2 パス）、300 DPI 図版3枚（`fig17_4`〜`fig17_6` 視覚検収済・フォント警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch17_fat_bpb.py` (5/5)
- [x] **17.3 ディレクトリエントリ** (`17/17.3_FAT_Directory_Entry_Structure.ipynb`) (Issue #128)
  - 32 B `fat::DirectoryEntry`（全12フィールド）と `enum class Attribute : uint8_t` 完全解析、17.2 `BPB` との整列対比（`packed`/`unpacked` ともに `32 B` だが `alignof 1→4`）、`kLongName=0x0F`（`RO|HID|SYS|VOL`）と VFAT LFN 32 B オーバーレイ（13 UTF-16LE 文字/枠・逆順格納・右ローテートチェックサム `HELLOW~1TXT → 0x1B`）、8.3 SFN `ReadName()` と特殊先頭バイト（`0x00` 終端 `break` / `0xE5` 削除 `continue`・`signed char` 罠 / `0x05→0xE5` 復号 / `0x20` 空白除去）、`FirstCluster()` 分割復元（`static_cast<uint32_t>(high) << 16` で UB 回避）、DOS 16 bit 日時 + `create_time_tenth`（`2026-12-31 14:25:45.500`）、クラスタ `#2`（32枠/クラスタ）走査と `day17b ls` 再現（`KERNEL.ELF` → `cluster=5` / `0x191C00`）、6大落とし穴 `D1`〜`D6`、`src/ch17/os_chapter17_fat_dirent.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch17` 3/3 パス）、300 DPI 図版3枚（`fig17_7`〜`fig17_9` 視覚検収済・フォント警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch17_fat_dirent.py` (5/5) & Ch17 15/15 & 全体 `955/955` パス
- [x] **17.4 ボリュームを読み出す (`osbook_day17a`) (含 コラム17.1)** (`17/17.4_Loading_FAT_Volume_into_Memory.ipynb`) (Issue #129)
  - `osbook_day16f` → `osbook_day17a` 全2コミット（`85f34e7`, `5b6c38c`）・3ファイル `+147/-22`（純増 `+125`、`Loader.inf` `+3/-0`, `Main.c` `+122/-21`, `kernel/main.cpp` `+22/-1`）、`ReadFile()` 抽出・`OpenBlockIoProtocolForLoadedImage()` 2段オープン（`LoadedImage->DeviceHandle->BlockIo`）・2経路読込（`\fat_disk` 上限なし vs `BlockIo->ReadBlocks(LBA=0)` 16 MiB 上限）・`volume_bytes = (UINTN)BlockSize * (LastBlock + 1)`、**コラム17.1**（`16 MiB` 上限で200 MiB FAT32 `-s 2` は先頭 `14,780/203,196` クラスタ `7.274%` のみ・`fatgen103` 最小 `65,525` クラスタ ≈ `32.0 MiB` のため 16 MiB 単体は FAT32 不可）、System V AMD64 ABI 第4引数 `RCX` 透過転送（`asmfunc.asm` 無修正）・`ExitBootServices()` 再試行 & `IsAvailable(kEfiLoaderData)==false` 保護、`5b6c38c` 先頭 256 B（16×16, 8+8区切り）ヘキサダンプ、6大落とし穴 `V1`〜`V6`、`src/ch17/os_chapter17_volume_load.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch17` 4/4 パス）、300 DPI 図版3枚（`fig17_10`〜`fig17_12` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch17_volume_load.py` (5/5) & Ch17 `20/20` & 全体 `960/960` パス
- [x] **17.5 lsコマンド (`osbook_day17b`)** (`17/17.5_Implementing_ls_Command.ipynb`) (Issue #130)
  - `osbook_day17a` → `osbook_day17b` 全3コミット（`c48f58f`, `befe970`, `58face1`）・7ファイル net `+179/-34`（`+145`、`kernel/fat.hpp` `+104`, `kernel/fat.cpp` `+42`, `kernel/terminal.cpp` `+28`, `kernel/main.cpp` `+4/-20`, `kernel/Makefile` `+1`, `Main.c` `-12`, `Loader.inf` `-2`）、`fat::Initialize(volume_image)`（256 B hex ダンプ撤去）・`GetClusterAddr()` 分離＋`template <class T> T* GetSectorByCluster(unsigned long)`（`58face1` 型安全化）、`ReadName()` の ADL 解決と `root_cluster` (`#2`, `0x191000`, 32 枠) 走査（`0x00` `break` / `0xE5` `continue` / `kLongName=0x0F` `continue`、`kVolumeID` 混入確認）、6大監査項目・落とし穴 `L1`〜`L6`（`L1` `cluster<2` 符号なしアンダーフロー/`L2` `kVolumeID`・Dir `/` なし/`L3` 単一クラスタ32枠制限・18.1 `NextCluster()` 解消/`L4` `signed char` `0xE5` `-27` 罠/`L5` `BPB` 未検証/`L6` `base[9]/ext[4]`・ADL・`<cstdio>` 推移依存）、`src/ch17/os_chapter17_ls_command.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch17` 5/5 パス）、300 DPI 図版3枚（`fig17_13`〜`fig17_15` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch17_ls_command.py` (5/5) & Ch17 `25/25` & 全体 `965/965` パス
- [x] **第17章 演習問題** (`17/17_Exercises.ipynb`) (Issue #131)
  - 第17章 17.1〜17.5 + コラム17.1（`osbook_day16f` → `day17a`〜`17b`、全5コミット・ユニーク7ファイル `+292/-22`・30監査項目 `F1–F6 / B1–B6 / D1–D6 / V1–V6 / L1–L6`）総合演習：スラック数理 (`100 B×1,000` @32 KiB=`32,768,000 B` / 効率 `0.305%`)・`fatgen103` `4,085/65,525`・FAT32 28bitマスク/EOC、90 B `BPB` vs 96 B 崩壊（6 B パディング）・`FAT1=0x4000`/`FAT2=0xCA800`/`FirstDataSector=3,208 (0x191000)`/`203,196` クラスタ、32 B `DirectoryEntry` (`align 1→4`)・LFN `0x0F` / チェックサム `0x1B`・DOS日時 `2026-12-31 14:25:45.500`、`day17a` `BlockIo` 16 MiB 上限 (`14,780/203,196 = 7.274%`・FAT32最小約 `32.0 MiB`)・`RCX` 第4引数・`IsAvailable(kEfiLoaderData)==false` 保護、`day17b` `fat.hpp/cpp`・`GetSectorByCluster<T>`・単一クラスタ32枠制限 (`L3`: 32 vs 36件)・`signed char 0xE5` 罠 (`L4`: `-27 != 229`)・`kVolumeID` 混入 (`L2`)、`src/ch17/os_chapter17_exercises.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` Ch17 `6/6` パス）、300 DPI 図版2枚（`fig17_ex1`/`fig17_ex2` 視覚検収済・警告ゼロ）、Notebook 全22セル（コード11セル）実行エラーゼロ、10問自己採点テスト(100%)・5軸レーダーチャート、`tests/test_ch17_exercises.py` (6/6) & Ch17 `31/31` パス

### 第18章 アプリケーション (`18/`)
- [x] **18.1 ファイルアロケーションテーブル (`osbook_day18a`)** (`18/18.1_Traversing_FAT_Cluster_Chains.ipynb`) (Issue #132)
  - `osbook_day17b` → `osbook_day18a` 全3コミット（`1e60d0b`, `6c0262f`, `6cdcc1b`）・5ファイル net `+131/-23`（正味 `+108`）、`fat::bytes_per_cluster` 初期化、`kEndOfClusterchain=0x0ffffffflu`、`NextCluster()`、`FindFile()`（複数クラスタ対応・`#2→#3` 33枠目発見）、`NameIsEqual()`（大文字小文字非区別 8.3 変換）、`cat` コマンド（断片化 `#5→#8→#6`, `2,075 B`, `DrawCursor` 2回バッチ化で `2,075×` 削減）、`Terminal::Print(char)` 抽出、6大監査項目 `C1`〜`C6`（`C1` 28-bitマスク欠落 `0x1000000B` 偽 EOC `1,024 B` vs `1,030 B` / `C2` 引数なし `cat` NULL 逆参照 / `C3` `s[64]` `48 B` 安全上限 vs `linebuf_` `123 B` / `C4` `toupper` 符号付き `char` UB・`"1234567890.TXT"→"12345678TXT"`・`"12345678901.TXT"→"12345678901"`・`"A.B.C"→"A       C  "` / `C5` `0x00`/`0xE5`/`0x0F`/循環未防御 / `C6` `ls` 単一クラスタ継続・乗算型・制御文字）、`src/ch18/os_chapter18_fat_chain.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch18` 1/1 パス）、300 DPI 図版3枚（`fig18_1`〜`fig18_3` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch18_fat_chain.py` (5/5) & 全体 `976/976` パス
- [x] **18.2 初アプリ (`osbook_day18b`)** (`18/18.2_Loading_and_Executing_First_ELF_App.ipynb`) (Issue #133)
  - `osbook_day18a` → `osbook_day18b` 全5コミット（`fd787fa`, `5fe9176`, `703790e`, `c47c6e3`, `ebac74a`）・8ファイル net `+69/-22`（正味 `+47`）、`onlyhlt`（`nasm -f bin` 3 B PIC生バイナリ `F4 EB FD` = `hlt; jmp short -3`、※ELFは `18.3` 導入であることを明記）、`Terminal::ExecuteFile()`（`std::vector<uint8_t>` ヒープ確保＋クラスタチェーン `memcpy`＋`Func*` 直実行）、`sti_after_getmsg`（`IF=0` 全OSフリーズ vs `IF=1` タイマ割り込み起床・プリエンプション継続）、`kernel/paging.cpp` `0x083`（`R/W=1, XD=0, U/S=0` の W^X/NX 違反）、`build.sh`、6大監査項目 `A1`〜`A6`、`src/ch18/os_chapter18_first_app.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch18` 2/2 パス）、300 DPI 図版3枚（`fig18_4`〜`fig18_6` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch18_first_app.py` (5/5) & Ch18 `10/10` & 全体 `981/981` パス
- [x] **18.3 C++で計算機 (`osbook_day18c`)** (`18/18.3_RPN_Calculator_App_in_Cpp.ipynb`) (Issue #134)
  - `osbook_day18b` → `osbook_day18c` 全3コミット（`3a83b01`, `44746cd`, `85ddd34`）・5ファイル net `+132/-12`（正味 `+120`）、`apps/rpn/`（`.gitignore` +2, `Makefile` +16 `--entry main -z norelro --image-base 0 --static`, `rpn.cpp` +54 freestanding C++17 RPN 計算機）、`MakeArgVector()`（`linebuf_` インプレース分割・System V AMD64 ABI `RDI=argc, RSI=argv, EAX=ret`）、`Terminal::ExecuteFile()`（`Elf64_Ehdr` 64 B マジック判定＋`onlyhlt` 後方互換＋`&file_buf[0] + e_entry` 直実行＋`sprintf(s, "app exited. ret = %d\n", ret)` 最大 31 B < 64 B）、6大監査項目 `R1`〜`R6`（`R1` 引数なし `rpn` NULL 逆参照 / `R2` `isspace` UB & `argv[argc]=nullptr` 欠落 / `R3` `.bss` 未確保・未ゼロ初期化 / `R4` 3 B `\x7fEL` `memcmp(..,4)` 範囲外読込・`e_entry>=size` 未検証 / `R5` `PT_LOAD` 無視 & W^X/Ring0 / `R6` `atol("-5")=-25`・`Pop`/`Push` 境界外・64→32bit 切捨て）、`src/ch18/os_chapter18_rpn_app.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch18` 3/3 パス）、300 DPI 図版3枚（`fig18_7`〜`fig18_9` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch18_rpn_app.py` (5/5) & Ch18 `15/15` & 全体 `986/986` パス
- [x] **18.4 標準ライブラリ (`osbook_day18d`)** (`18/18.4_Linking_Standard_Library_to_Apps.ipynb`) (Issue #135)
  - `osbook_day18c` → `osbook_day18d` 全3コミット（`eeac256`, `88322d2`, `1e9c636`）・3ファイル net `+10/-24`（正味 `-14`）、`apps/rpn/Makefile`（`-lc -lc++ -lc++abi` 追加）、`apps/rpn/rpn.cpp`（自前 `strcmp`/`atol` 削除→`<cstring>`/`<cstdlib>`）、`kernel/terminal.cpp`（`eeac256` `if (!first_arg) return argv;` で 18.3 R1 解消＋レビュータグ削除）、静的アーカイブ (`.a`) オンデマンド抽出モデル（`rpn` は 5 obj / 2,040 B で OS スタブ不要 vs `malloc`/`printf`/`exit`/`std::cout`/`__cxa_pure_virtual`）、`strcmp` 符号反転（`0x80 vs 0x7F`: `-255` vs `+1`）と `atol("-5")` (`-25`→`-5`)、GNU `ld` 単一パス vs `ld.lld` 再スキャン、6大監査項目 `S1`〜`S6`、`src/ch18/os_chapter18_stdlib_link.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch18` 4/4 パス）、300 DPI 図版3枚（`fig18_10`〜`fig18_12` 視覚検収済・`-W error::UserWarning` 警告ゼロ）、Notebook 全13セル（コード8セル）実行エラーゼロ、`tests/test_ch18_stdlib_link.py` (5/5) & Ch18 `20/20` & 全体 `991/991` パス
- [x] **第18章 演習問題** (`18/18_Exercises.ipynb`) (Issue #136)
  - 第18章 18.1〜18.4（`osbook_day17b` → `day18a`〜`18d`、全14コミット・12ファイル `+289/-28`・24監査項目 `C1`〜`C6`/`A1`〜`A6`/`R1`〜`R6`/`S1`〜`S6`）総合演習：FAT32 28-bit マスク (`C1` `0x1000000B`)・複数クラスタ `FindFile`・`Print(char)` カーソル `4,150→2` 回 (`2,075×` 削減)・`NameIsEqual` `C4`、`onlyhlt` 3 B PIC 生バイナリ (`F4 EB FD`, `rel8=-3`)・`sti_after_getmsg` (`A1` `IF=0` 永久停止防止)・`paging.cpp` `0x083` W^X 違反/Ring 0 (`A2`)、`Elf64_Ehdr` 64 B・`--image-base 0`・`MakeArgVector` (System V ABI `RDI`/`RSI`/`EAX`, `R1`/`R2`)・RPN (`R4` `\x7fEL` / `R6` `atol("-5")=-25`・64→32bit 切捨て)、`-lc -lc++ -lc++abi` オンデマンド抽出 (`rpn` 5 obj/0 OS スタブ)・`strcmp` (`-255→+1`)・`atol` (`-25→-5`)・GNU `ld` vs `ld.lld`・`eeac256` `if (!first_arg) return argv;` (`R1` 解消)、`src/ch18/os_chapter18_exercises.cpp`（GCC `-std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined` & `ctest` `ch18` 5/5 パス）、300 DPI 図版2枚（`fig18_ex1`/`fig18_ex2` 視覚検収済・警告ゼロ）、Notebook 全20セル実行エラーゼロ、12問自己採点テスト (100%)・4軸レーダーチャート、`tests/test_ch18_exercises.py` (6/6) & Ch18 `26/26` & 全体 `997/997` パス

### 第19章 ページング (`19/`)
- [x] **19.1 実行ファイルとメモリアドレス** (`19/19.1_Address_Collision_Problem_without_Paging.ipynb`) (Issue #137)
  - `osbook_day18d` 恒等マッピング（64 GiB, 2 MiB Huge Page `0x083`）の限界、`--image-base 0x100000` / `0x0` 衝突数理（6衝突ペア）、`ExecuteFile()` 生ジャンプ（`P1`: `0x0020` vs `0x1020`, `.bss` 804 B 欠落）、絶対/再配置/RIP相対（PIC）3方式比較（`P6`）、`apps/large` 3 MiB 外部断片化（`P4`: 1,276空き/最大連続256枠）、`rpn::stack[100]` 境界外破壊（`P5`: 16 B 破壊）を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`・Python・300 DPI 図版 3 枚（視覚検収済）・Notebook 全13セル実行エラーゼロ・`pytest` 全 1,003 件パスで完了
- [x] **19.2 アドレス変換 (含 コラム19.1: 事実上のアドレス)** (`19/19.2_Virtual_to_Physical_Address_Translation.ipynb`) (Issue #138)
  - MMU（Memory Management Unit）4 KiB ページング（`VPN -> PFN`, 下位12 bit無変換）、同一仮想アドレス（`0xFFFF_8000_0000_0000`）の空間隔離・非連続 3 MiB（768枚）結合、PTE保護ビット（`P`/`R/W`/`U/S`/`PWT`/`PCD`/`A`/`D`/`G`/`XD`）、コラム19.1「事実上のアドレス」（論理/リニア/仮想/物理4層、`CS/DS/ES/SS` ベース0、`FS/GS`例外、QEMU `x`/`xp`/`gva2gpa`、48-bit 正規アドレス `bits[63:48]` 符号拡張 vs 非正規 `#GP` vec 13）、TLB EAT 数理（`L=4, h=99%: 84.2 ns` vs `400 ns`, `4.75×`）・`CR3`切替/`invlpg`/`G=1`（`T6`）、境界またぎ `0x0040_1FF8+16 B`（`T3`）、監査項目 `T1`〜`T6` を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `2/2`）・Python・300 DPI図版3枚（`fig19_4`〜`fig19_6`, 視覚検収済・警告ゼロ）・Notebook全13セル（コード8セル）実行エラーゼロ・`pytest` 全 `1,008` 件（Ch19 `11/11`）パスで完了
- [x] **19.3 アプリのロードと実行 (`osbook_day19a`)** (`19/19.3_Overview_of_App_Paging_Execution.ipynb`) (Issue #139)
  - `osbook_day18d` → `osbook_day19a` 全11コミット・15ファイル差分（`+346 / -41`, 正味 `+305`）、実コード基準 `--image-base 0xffff800000000000` & `-mcmodel=large`（書籍参考例 `0xffff8000ffff0000` も同一 `PML4[256]` 槽・`d496eb8` `LoadFile` offset撤去・`apps/large` 3 MiB `.bss` 768ページ）、7段階 E2E フロー（`ExecuteLine`→`fat::LoadFile`→非ELF互換→`MakeArgVector`→`LoadELF`/`SetupPageMaps`/`.bss`ゼロクリア→`e_entry`直呼出→`CleanPageMaps`）、`Error::kInvalidFormat(23)`/`kFrameTooSmall(24)`/`kLastOfCode(25)`、管理フレーム試算（`rpn`: 5枠 / `large`: 772枠 / 16 MiB: 4,106枠）、監査項目 `E1`〜`E6`（`E2` 途中失敗131枠リーク・`E4` 2段目`PT_LOAD`すり抜け）を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `3/3`）・Python・300 DPI図版3枚（`fig19_7`〜`fig19_9`, 視覚検収済・警告ゼロ）・Notebook全13セル（コード8セル）実行エラーゼロ・`pytest` Ch19 `16/16` パスで完了
- [x] **19.4 仮想アドレスと4階層ページング** (`19/19.4_4_Level_Paging_Bit_Structure.ipynb`) (Issue #140)
  - `kernel/paging.hpp`（`d8ad9fd` / `a303187`）の `LinearAddress4Level`（48-bit `9+9+9+9+12` ビット分解・`Part(level)`・`bits[63:48]` 符号拡張・`LA57` 比較）と `PageMapEntry`（8 B × 512 = 4 KiB、`addr` 40-bit `>>12`/`<<12`、bit 7 `PS`/`PAT` 階層別意味、bit 63 `XD`/`NX`）、`CR3` 下位 12 bit マスクと 4 KiB / 2 MiB (`0x083`) / 1 GiB ページウォーク、階層間権限合成（`RW`/`US` AND, `XD` OR）、`#GP(0)` vs `#PF` エラーコード復号（`0x00`/`0x05`/`0x07`/`0x09`/`0x11`）、監査項目 `B1`〜`B6` を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `4/4`）・Python・300 DPI図版3枚（`fig19_10`〜`fig19_12`, 視覚検収済・`-W error::UserWarning` 警告ゼロ）・Notebook全13セル（コード7セル）実行エラーゼロ・`pytest` 全 `1,018` 件（Ch19 `21/21`）パスで完了
- [x] **19.5 アプリケーションを後半で動かす** (`19/19.5_Canonical_Higher_Half_Address_Space.ipynb`) (Issue #141)
  - 48-bit 正規アドレス空間の前後2分割（Lower-Half 128 TiB `PML4[0..255]` / 非正規の穴 $2^{64}-2^{48}$ B `#GP(0)` / Higher-Half 128 TiB `PML4[256..511]`）、MikanOS 逆配置の必然性（UEFI 64 GiB 恒等 `PML4[0]` 維持）vs Linux/Windows、`osbook_day19a`（`4c78f4c`, `f419146`, `203151c`）`apps/Makefile.elfapp`（`--image-base 0xffff800000000000` / `-mcmodel=large` / `-std=c++2a`→`-std=c++17`）、x86-64 コードモデル 4 種比較（`-128 TiB` が `R_X86_64_32S` 上限 2 GiB を 65,536× 超過・`movabs` 10 B vs `lea` 7 B）、書籍例 `0xffff8000ffff0000` 対比、`apps/large` 3 MiB `.bss` (`PD[0..1]`, 772枠)、`day19a` 簡易検査 vs 厳密検査、監査項目 `H1`〜`H6` を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `5/5`）・Python・300 DPI 図版 3 枚（`fig19_13`〜`fig19_15`, 視覚検収済・`-W error::UserWarning` 警告ゼロ）・Notebook 全13セル（コード7セル）実行エラーゼロ・`pytest` 全 `1,023` 件（Ch19 `26/26`）パスで完了
- [x] **19.6 アプリケーションのロード** (`19/19.6_Loading_ELF_with_Dynamic_Page_Allocation.ipynb`) (Issue #142)
  - `osbook_day19a`（`4702a59`〜`d496eb8`）の ELF プログラムヘッダ解析・`PT_LOAD` 動的展開（`fat::LoadFile` / `GetProgramHeader` / `GetFirstLoadAddress` / `LoadELF` / `CopyLoadSegments`）、`kernel/elf.hpp` `ET_*`・`kernel/error.hpp` `kInvalidFormat`/`kFrameTooSmall`、`p_filesz` `memcpy` と `.bss`（`p_memsz - p_filesz`）ゼロクリア、非整列 `p_vaddr` ページ数不足バグ（`L1`: `+0x800, 4096 B` → `day19a=1` `#PF` vs `strict=2`）、`CalcLoadAddressRange`（`4702a59` 一括）vs `CopyLoadSegments`（2 MiB ギャップで `513→3` ページ **171× 節約**）、同一ページ共有の冪等再利用、監査項目 `L1`〜`L6`（`L2` `p_memsz < p_filesz`・`L3` 境界外・`L4` 2段目前半・`L5` OOM ロールバック `3→0` 枠）を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `6/6`）・Python・300 DPI 図版 3 枚（`fig19_16`〜`fig19_18`, 視覚検収済・`-W error::UserWarning` 警告ゼロ）・Notebook 全11セル（コード6セル）実行エラーゼロ・`pytest` 全 `1,028` 件（Ch19 `31/31`）パスで完了
- [x] **19.7 階層ページング構造の設定** (`19/19.7_Implementing_SetupPageMaps.ipynb`) (Issue #143)
  - `osbook_day19a`（`4c78f4c → 4702a59 → d8ad9fd`）の 3 コミット進化、`NewPageMap` / `SetNewPageMapIfNotPresent` / 再帰 `SetupPageMap` / `SetupPageMaps` の 1 行ずつ解説、閉形式フレーム数（`rpn`: 5枠 / `apps/large`: 772枠 / `16 MiB`: 4,106枠 / PD境界跨ぎ: 8枠 / PDPT 1 GiB境界跨ぎ: 8枠）、冪等再利用、監査項目 `S1`〜`S6`（`S2` `PML4[511]` サイレント打ち切り、`S3` `SetPart(level, 0)` 欠落 510 ページ飛び、`S4` OOM リーク 4→0 枠、`S5` `CR3` 下位 12 bit マスク、`S6` `RW=1` 無条件上書き）を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `7/7`）・Python・300 DPI 図版 3 枚（`fig19_19`〜`fig19_21`, 視覚検収済・`-W error::UserWarning` 警告ゼロ）・Notebook 全11セル（コード6セル）実行エラーゼロ・`pytest` 全 `1,033` 件（Ch19 `36/36`）パスで完了
- [x] **19.8 階層ページング構造の片付け (含 コラム19.2: 構造化束縛)** (`19/19.8_Cleaning_Up_Page_Tables_and_Structured_Bindings.ipynb`) (Issue #144)
  - `osbook_day19a`（`4c78f4c → 4702a59 → d8ad9fd → 89b6e0c`）の 4 コミット進化、後順 DFS `CleanPageMap` / `CleanPageMaps` と `ExecuteFile` 連携（6 ワークロード全解放: `rpn` 5 / `large` 772 / `16 MiB` 4,106 / PD境界 8 / PDPT境界 8 / 2MiB-gap 7、`active_after=0`・`tlb_after=0`）、コラム 19.2「構造化束縛 (C++17)」（`WithError<T>` 集約型、3 対象、隠し変数 `e`、コピー vs 参照 vs const参照、C++20 ラムダ捕捉解禁、`err` シャドーイング）、監査項目 `C1`〜`C6`（`C1` `89b6e0c` `present` 消失、`C2` TLB 未フラッシュ、`C3` Pre-order UAF/3枠リーク、`C4` `LoadELF` 失敗時4枠リーク & `data=0` 再試行保護、`C5` NX bit 63 除算罠 `0x8000000000100` & `PS=1` Huge Page ガード、`C6` `CR3` 下位 12 bit マスク）を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `8/8`）・Python・300 DPI 図版 3 枚（`fig19_22`〜`fig19_24`, 視覚検収済・`-W error::UserWarning` 警告ゼロ）・Notebook 全11セル（コード6セル）実行エラーゼロ・`pytest` 全 `1,038` 件（Ch19 `41/41`）パスで完了
- [x] **第19章 演習問題** (`19/19_Exercises.ipynb`) (Issue #145)
  - 19.1〜19.8 + コラム19.1「事実上のアドレス」+ コラム19.2「構造化束縛」（`osbook_day18d → osbook_day19a` 全11コミット・15ファイル `+346/-41`・全48監査項目 `P1〜P6`/`T1〜T6`/`E1〜E6`/`B1〜B6`/`H1〜H6`/`L1〜L6`/`S1〜S6`/`C1〜C6`）総合演習：6組衝突 & `.bss` 804 B 欠落、TLB EAT `87.4` vs `401.0 ns` & 正規48bit `#GP`/`#PF`、`kInvalidFormat`/`kFrameTooSmall` & `LoadFile()` offset 撤去、`LinearAddress4Level`/`PageMapEntry`/`0x200083`、Higher-Half `0xffff800000000000` & `-mcmodel=large` & 非正規ホール `0xFFFF000000000000` B、非整列 `p_vaddr` (`1` vs `2`) & 2 MiB ギャップ節約 (`513→3`, `171×`)、`SetupPageMaps()` 閉形式枠数 (`rpn` 5 / `large` 772 / `16 MiB` 4,106 / PD 8 / PDPT 8) & 冪等再利用、`CleanPageMaps()` 後順DFS全解放 (`active=0`, `stale_tlb=0`) & NX bit 63 除算罠 (`256` 枠) を C++20/ASan/UBSan/`-Werror`/CMake/`ctest`（Ch19 `9/9`）・Python・300 DPI 図版 2 枚（`fig19_ex1_exercises_summary.png`, `fig19_ex2_ch19_mastery_radar.png`, `-W error::UserWarning` 警告ゼロ・視覚検収済）・Notebook 全18セル（コード9セル）実行エラーゼロ・16問自己採点テスト(100%)・8軸レーダーチャート・`pytest` 全 `1,043` 件（Ch19 `46/46`）パスで完了

### 第20章 システムコール (`20/`)
- [ ] **20.1 アプリがOSの機能を使う方法 (`osbook_day20a`)** (`20/20.1_How_Apps_Invoke_OS_Services.ipynb`)
  - カーネル内部関数の直接呼び出しが危険な理由と、システムコールインターフェースの役割
- [ ] **20.2 OSを守ろう(1) (`osbook_day20b`)** (`20/20.2_CPU_Privilege_Levels_Ring0_and_Ring3.ipynb`)
  - CPU特権レベル（Ring 0 カーネルモード vs Ring 3 ユーザーモード）、GDTユーザーセグメント、ページテーブルの `User` ビットと `RETFIQ` / `SYSRET`
- [ ] **20.3 TSSを設定しよう (`osbook_day20c`)** (`20/20.3_Task_State_Segment_TSS_and_Ring_Transition.ipynb`)
  - Ring 3 実行中の割り込み発生時に Ring 0 スタック（`RSP0`）へ切り替える TSS（Task State Segment）と `LTR` 命令
- [ ] **20.4 バグ発見を手伝おう (`osbook_day20d`)** (`20/20.4_CPU_Exception_Handlers_PageFault_GPF.ipynb`)
  - `#PF`（ページフォルト, 14番）や `#GP`（一般保護例外, 13番）の例外ハンドラ登録とエラーコード・`CR2` 解析
- [ ] **20.5 システムコール (`osbook_day20e`)** (`20/20.5_SYSCALL_and_SYSRET_Architecture.ipynb`)
  - 高速システムコール命令 `SYSCALL` / `SYSRET` の動作仕様とレジスタ変化（`RCX`, `R11`, `RAX`）
- [ ] **20.6 システムコールの登録処理** (`20/20.6_Configuring_MSRs_IA32_LSTAR_STAR_FMASK.ipynb`)
  - MSR（Model Specific Register: `IA32_EFER`, `IA32_LSTAR`, `IA32_STAR`, `IA32_FMASK`）への `WRMSR` 設定
- [ ] **20.7 システムコールの本体** (`20/20.7_SyscallEntry_Assembly_and_Table_Dispatch.ipynb`)
  - `SyscallEntry` アセンブリでのOSスタック切り替えと、`syscall_table` による C++ 関数ディスパッチ
- [ ] **第20章 演習問題** (`20/20_Exercises.ipynb`)

### 第21章 アプリからウィンドウ (`21/`)
- [ ] **21.1 ISTを設定しよう (`osbook_day21a`)** (`21/21.1_Interrupt_Stack_Table_IST.ipynb`)
  - システムコール処理中のタイマ割り込みでユーザースタックを破壊しないための IST（Interrupt Stack Table）設定
- [ ] **21.2 文字列表示システムコール (`osbook_day21b`)** (`21/21.2_Terminal_Print_Syscall_PutString.ipynb`)
  - アプリ標準出力を現在のターミナルウィンドウへ描画する `SyscallPutString`
- [ ] **21.3 システムコールの作成** (`21/21.3_Designing_Syscall_Arguments_and_Return.ipynb`)
  - システムコールABI（`RAX` 番号、`RDI`, `RSI`, `RDX`, `R10`, `R8`, `R9` 引数）と64ビット戻り値構造体 `SyscallResult`
- [ ] **21.4 write()の作成** (`21/21.4_Connecting_Newlib_write_to_Syscall.ipynb`)
  - Newlib システムコールスタブ `write()` から `SyscallPutString` の呼び出しと `printf` の動作完成
- [ ] **21.5 終了システムコール (`osbook_day21c`)** (`21/21.5_Implementing_SyscallExit.ipynb`)
  - アプリケーションから安全にカーネルへ制御を戻す `SyscallExit`
- [ ] **21.6 スタックポインタの復帰** (`21/21.6_Saving_and_Restoring_OS_Stack_Pointer.ipynb`)
  - `CallApp` 時のカーネルレジスタ・`os_stack_ptr` 保存と `ExitApp` による長距離ジャンプ復帰
- [ ] **21.7 コード整理 (`osbook_day21d`)** (`21/21.7_Shared_App_Support_Files.ipynb`)
  - 各アプリ共通の `syscall.asm` / `newlib_support.c` の共通ビルド化
- [ ] **21.8 ウィンドウを開く (`osbook_day21e`)** (`21/21.8_SyscallOpenWindow_for_GUI_Apps.ipynb`)
  - アプリから新規 GUI ウィンドウを生成してレイヤIDを返す `SyscallOpenWindow`
- [ ] **21.9 ウィンドウに文字を書く (`osbook_day21f`)** (`21/21.9_SyscallWinWriteString.ipynb`)
  - レイヤID指定によるアプリウィンドウへの文字列描画システムコール
- [ ] **第21章 演習問題** (`21/21_Exercises.ipynb`)

### 第22章 グラフィックとイベント(1) (`22/`)
- [ ] **22.1 exit()を使う (`osbook_day22a`)** (`22/22.1_Supporting_Standard_exit_Function.ipynb`)
  - C標準ライブラリ `exit()` と `_exit()` システムコールスタブの実装
- [ ] **22.2 点を描く (`osbook_day22b`)** (`22/22.2_SyscallWinFillRectangle_and_Pixel_Drawing.ipynb`)
  - `SyscallWinFillRectangle` とマンデルブロ集合・グラデーション描画アプリ
- [ ] **22.3 タイマ値の取得 (`osbook_day22c`)** (`22/22.3_SyscallGetCurrentTick.ipynb`)
  - OS起動からの経過ティック値を取得する `SyscallGetCurrentTick`
- [ ] **22.4 ウィンドウ描画の最適化 (`osbook_day22d`)** (`22/22.4_Deferred_Redraw_Flags_in_WinSyscalls.ipynb`)
  - ピクセル単位の再描画を防ぎ、バッチ描画後に一括 `SyscallWinRedraw` する描画最適化
- [ ] **22.5 線を引く (`osbook_day22e`)** (`22/22.5_Bresenham_Line_Drawing_Algorithm.ipynb`)
  - ブレゼンハムの線分描画アルゴリズムの数理導出と `SyscallWinDrawLine` 実装
- [ ] **22.6 ウィンドウのクローズ (`osbook_day22f`)** (`22/22.6_SyscallCloseWindow.ipynb`)
  - アプリ終了時のウィンドウレイヤ破棄処理
- [ ] **22.7 キー入力を待つ (`osbook_day22g`)** (`22/22.7_SyscallReadEvent_and_AppEvent.ipynb`)
  - アプリがキー入力イベントをブロック待機して受け取る `SyscallReadEvent` と `AppEvent` 共用体
- [ ] **第22章 演習問題** (`22/22_Exercises.ipynb`)

### 第23章 グラフィックとイベント(2) (`23/`)
- [ ] **23.1 マウス入力 (`osbook_day23a`)** (`23/23.1_Routing_Mouse_Events_to_App_Windows.ipynb`)
  - ウィンドウローカル座標への変換と、ドラッグ・ボタン押下イベントのアプリ通知
- [ ] **23.2 お絵描きソフト (`osbook_day23b`)** (`23/23.2_Building_Paint_App.ipynb`)
  - マウスイベントと線分描画を組み合わせたペイントアプリ `paint` の実装
- [ ] **23.3 タイマコマンド (`osbook_day23c`)** (`23/23.3_SyscallCreateTimer_Absolute_and_Relative.ipynb`)
  - アプリ向け相対/絶対モード対応 `SyscallCreateTimer` と `timer` コマンド
- [ ] **23.4 アニメーション (`osbook_day23d`)** (`23/23.4_Frame_Rate_Control_and_Eye_Animation.ipynb`)
  - 周期タイマイベントを用いた滑らかなアニメーション描画（`eye` アプリ）
- [ ] **23.5 ブロック崩しゲーム (`osbook_day23e`)** (`23/23.5_Building_Breakout_Game_blocks.ipynb`)
  - キー入力・タイマ・衝突判定・ビット演算ブロック管理を統合した GUI ゲーム `blocks` の実装とシミュレーション
- [ ] **第23章 演習問題** (`23/23_Exercises.ipynb`)

### 第24章 複数のターミナル (`24/`)
- [ ] **24.1 ターミナルを増やす (`osbook_day24a`)** (`24/24.1_Spawning_Multiple_Terminals_with_F2.ipynb`)
  - `F2` ショートカットキーによる新規ターミナルタスクの動的生成
- [ ] **24.2 カーソル点滅を自分で (`osbook_day24b`)** (`24/24.2_Per_Terminal_Cursor_Timer.ipynb`)
  - 各ターミナルタスクが自身のIDに紐づくタイマで独立してカーソル点滅を行う設計
- [ ] **24.3 複数アプリの同時起動 (`osbook_day24c`)** (`24/24.3_Per_Task_PML4_Page_Table_Isolation.ipynb`)
  - タスクごとに独立した PML4 テーブルを持たせることで、同一仮想アドレス空間での複数アプリ同時実行を実現
- [ ] **24.4 ウィンドウの重なりのバグ修正 (`osbook_day24d`)** (`24/24.4_Fixing_Window_Z_Order_on_Close.ipynb`)
  - ウィンドウクローズ時のアクティブウィンドウ状態・レイヤ前後関係の整合性維持
- [ ] **24.5 ターミナル無しのアプリ起動 (`osbook_day24e`)** (`24/24.5_Launching_Standalone_App_with_Shift_F2.ipynb`)
  - `Shift+F2` または `run` コマンドによるバックグラウンド/スタンドアロンアプリ起動
- [ ] **24.6 OSをフリーズさせるアプリ (`osbook_day24f`)** (`24/24.6_Denial_of_Service_by_Malicious_Apps.ipynb`)
  - `cli` 特権命令実行や無限ループ、不正ポインタ渡しによってOSがハング・クラッシュする脆弱性の検証
- [ ] **24.7 OSを守ろう(2) (`osbook_day24g`)** (`24/24.7_Protecting_Kernel_and_Force_Killing_Apps.ipynb`)
  - CPU例外発生時のアプリ強制終了、システムコール引数のポインタ境界チェック、`F4` キーによるフリーズアプリの強制キル
- [ ] **第24章 演習問題** (`24/24_Exercises.ipynb`)

### 第25章 アプリでファイル読み込み (`25/`)
- [ ] **25.1 ディレクトリ対応 (`osbook_day25a`)** (`25/25.1_Hierarchical_Directory_Path_Resolution.ipynb`)
  - スラッシュ区切りパス（`/dir/file`）の階層探索アルゴリズムとサブディレクトリ対応 `FindFile`
- [ ] **25.2 ファイル読み込み (`osbook_day25b`)** (`25/25.2_File_Descriptors_open_and_read_Syscalls.ipynb`)
  - タスクごとのファイルディスクリプタ表（`files_`）、`FileDescriptor`、`open`/`read` システムコールと `cat` アプリ
- [ ] **25.3 正規表現検索 (`osbook_day25c`)** (`25/25.3_Implementing_grep_with_std_regex.ipynb`)
  - `std::ifstream` と `std::regex` を用いたパターン検索アプリ `grep` と `posix_memalign` 対応
- [ ] **第25章 演習問題** (`25/25_Exercises.ipynb`)

### 第26章 アプリでファイル書き込み (`26/`)
- [ ] **26.1 標準入力 (`osbook_day26a`)** (`26/26.1_Standard_Input_and_Keyboard_Forwarding.ipynb`)
  - 標準入力（`fd = 0`）の概念とターミナルからの文字入力ストリーム
- [ ] **26.2 ファイルディスクリプタの抽象化** (`26/26.2_Polymorphic_FileDescriptor_Hierarchy.ipynb`)
  - `FileDescriptor` 抽象基底クラスからの `FatFileDescriptor` と `TerminalFileDescriptor` の派生設計
- [ ] **26.3 キーボード入力を受け取る** (`26/26.3_Implementing_TerminalFileDescriptor_Read.ipynb`)
  - アプリ実行中のキーイベントを `TerminalFileDescriptor::Read` で受け取る仕組み
- [ ] **26.4 EOFとEOT (`osbook_day26b`)** (`26/26.4_Handling_Ctrl_D_EOT_and_EOF.ipynb`)
  - `Ctrl+D`（End of Transmission: `0x04`）による標準入力の EOF 通知処理
- [ ] **26.5 ファイル書き込み(1) (`osbook_day26c`)** (`26/26.5_Creating_New_Files_and_FAT_Cluster_Allocation.ipynb`)
  - `O_CREAT` による新規ディレクトリエントリ作成と、空きFATクラスタ（`0x00000000`）の探索・チェーン構築
- [ ] **26.6 ファイル書き込み(2) (`osbook_day26d`)** (`26/26.6_Implementing_FatFileDescriptor_Write.ipynb`)
  - クラスタ境界をまたぐ `FatFileDescriptor::Write` の実装とファイルサイズ更新
- [ ] **第26章 演習問題** (`26/26_Exercises.ipynb`)

### 第27章 アプリのメモリ管理 (`27/`)
- [ ] **27.1 デマンドページング (`osbook_day27a`)** (`27/27.1_Demand_Paging_and_Page_Fault_Handler.ipynb`)
  - 仮想アドレス範囲のみ予約し、実際のメモリアクセスで `#PF`（Page Fault）が起きた瞬間に物理フレームを割り当てる遅延確保（Demand Paging）
- [ ] **27.2 メモリマップトファイル (`osbook_day27b`)** (`27/27.2_Memory_Mapped_Files_SyscallMapFile.ipynb`)
  - ファイルをページ単位で仮想アドレス空間に直接マッピングする `SyscallMapFile`（`mmap`）の実装
- [ ] **27.3 メモリ使用量を測ろう (`osbook_day27c`)** (`27/27.3_Measuring_Physical_Memory_Consumption_memstat.ipynb`)
  - `memstat` コマンドによる使用中フレーム数とデマンドページング節約効果の定量測定
- [ ] **27.4 コピーオンライト (`osbook_day27d`)** (`27/27.4_Copy_on_Write_CoW_Paging.ipynb`)
  - 読み取り専用共有マッピングと、書き込み時の Page Fault（エラーコード `Write` ビット）を契機とした物理ページ複製（Copy-on-Write）の完全実装
- [ ] **第27章 演習問題** (`27/27_Exercises.ipynb`)

### 第28章 日本語表示とリダイレクト (`28/`)
- [ ] **28.1 日本語と文字コード (`osbook_day28a`)** (`28/28.1_UTF8_Encoding_and_Codepoint_Decoding.ipynb`)
  - ASCII / Shift_JIS / Unicode (UTF-8) のビット構造と、1〜4バイト UTF-8 シーケンスから `char32_t` コードポイントへのデコーダ実装
- [ ] **28.2 日本語フォント (`osbook_day28b`)** (`28/28.2_Rendering_Japanese_Fonts_with_FreeType.ipynb`)
  - FreeType ライブラリと IPAexゴシック（TrueType/OpenTypeアウトラインフォント）による日本語グリフのラスタライズ描画
- [ ] **28.3 リダイレクト (`osbook_day28c`)** (`28/28.3_Standard_Output_Redirection.ipynb`)
  - シェルにおける `>` リダイレクト構文解析と、標準出力（`fd = 1`）のファイル差し替え
- [ ] **第28章 演習問題** (`28/28_Exercises.ipynb`)

### 第29章 アプリ間通信 (`29/`)
- [ ] **29.1 終了コード (`osbook_day29a`)** (`29/29.1_App_Exit_Code_Display.ipynb`)
  - アプリの終了ステータス（`exit(status)`）をターミナルで受け取り表示する仕組み
- [ ] **29.2 パイプ (`osbook_day29b`)** (`29/29.2_Concept_of_Unix_Pipes.ipynb`)
  - プロセス間通信（IPC）としてのパイプ（`|`）の動作モデルとデータストリーム接続
- [ ] **29.3 コマンドラインの解析とタスクの起動** (`29/29.3_Parsing_Pipe_Syntax_and_Subtask_Spawning.ipynb`)
  - `cmd1 | cmd2` の分割と、左右のコマンドを並行タスクとして同時起動する仕組み
- [ ] **29.4 パイプ処理の本体 PipeDescriptor** (`29/29.4_Implementing_PipeDescriptor.ipynb`)
  - メッセージキューを介してタスク間でバイト列を送受信する `PipeDescriptor`（`Read` / `Write` / `FinishWrite`）
- [ ] **29.5 ターミナルの起動と終了** (`29/29.5_Sub_Terminal_Lifecycle_for_Pipes.ipynb`)
  - 非表示サブターミナルの生成と、パイプライン完了までの同期制御
- [ ] **29.6 タスクの終了** (`29/29.6_Task_Termination_and_Wait_Synchronization.ipynb`)
  - タスクの完全消滅処理と親タスクの待機・起床通知（`finish_waiter_`）
- [ ] **29.7 sortコマンド (`osbook_day29c`)** (`29/29.7_Implementing_sort_Filter_App.ipynb`)
  - 標準入力を読み込みソートして標準出力へ流すフィルタアプリ `sort` と `ls | sort` の連携検証
- [ ] **29.8 ターミナルのバグ修正 (`osbook_day29d`)** (`29/29.8_Fixing_Redraw_after_Pipe_Completion.ipynb`)
  - パイプ実行後のウィンドウ再描画漏れバグの解析と修正
- [ ] **29.9 共有メモリ** (`29/29.9_Shared_Memory_IPC_Design.ipynb`)
  - 同一物理ページを複数タスクの仮想アドレスにマッピングする共有メモリ（Shared Memory）の設計と原理
- [ ] **第29章 演習問題** (`29/29_Exercises.ipynb`)

### 第30章 おまけアプリ (`30/`)
- [ ] **30.1 アプリにパスを通す (`osbook_day30a`)** (`30/30.1_Application_Search_Path_Apps_Dir.ipynb`)
  - ルートディレクトリだけでなく `/apps` ディレクトリからも実行ファイルを自動検索する仕組み
- [ ] **30.2 moreコマンド (`osbook_day30b`)** (`30/30.2_Implementing_more_Pager_App.ipynb`)
  - パイプ入力を受け取り、1画面ごとにキー入力を待つページャ `more` の実装
- [ ] **30.3 catを入力に対応させる (`osbook_day30c`)** (`30/30.3_Updating_cat_for_Standard_Input.ipynb`)
  - 引数省略時に標準入力から読み込む `cat` のPOSIX風改良
- [ ] **30.4 閉じるボタン (`osbook_day30d`)** (`30/30.4_Clickable_Window_Close_Button.ipynb`)
  - ウィンドウ右上の `×` ボタンのクリック領域判定とアプリ終了イベント通知
- [ ] **30.5 テキストビューア (`osbook_day30e`)** (`30/30.5_Building_GUI_Text_Viewer_tview.ipynb`)
  - `mmap` と UTF-8 デコード、矢印キーによるページスクロールを備えた GUI テキストビューア `tview`
- [ ] **30.6 画像ビューア (`osbook_day30f`)** (`30/30.6_Building_JPEG_PNG_Image_Viewer_gview.ipynb`)
  - `stb_image` を用いた JPEG/PNG デコードと GUI 画像ビューア `gview` の実装
- [ ] **第30章 演習問題** (`30/30_Exercises.ipynb`)

### 第31章・付録 これからの道 & 付録 A〜F (`31/`)
- [ ] **31.1 これからの道（OS自作の発展テーマと次なる挑戦）** (`31/31.1_Future_Directions_in_OS_Development.ipynb`)
  - マルチコア（SMP / AP起動）、ネットワークスタック（NICドライバ / TCP/IP）、永続ストレージ（NVMe / AHCI）、セキュリティへの展望
- [ ] **付録A 開発環境のインストール（QEMU / OVMF / Docker / Ubuntu 24.04対策）** (`31/A_Development_Environment_Setup.ipynb`)
- [ ] **付録B MikanOSの入手とGitバージョン間差分解析手法** (`31/B_Getting_MikanOS_and_Git_Diff_Analysis.ipynb`)
- [ ] **付録C EDK IIのファイル構成と設定ファイル詳解** (`31/C_EDK2_Configuration_Files_Reference.ipynb`)
- [ ] **付録D OS実装で活用するC++テンプレート・イディオム詳解** (`31/D_Cpp_Templates_for_OS_Kernel.ipynb`)
- [ ] **付録E iPXEによる実機ネットワークブート実践** (`31/E_Network_Booting_with_iPXE.ipynb`)
- [ ] **付録F ASCIIコード表と文字エンコーディング早見表** (`31/F_ASCII_Code_Table_and_Encoding_Reference.ipynb`)

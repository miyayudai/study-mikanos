# 🍊 MikanOS: ゼロからのOS自作入門 — 完全自己完結・理論解説 & C++/Python 検証リポジトリ (`study-mikanos`)

![Language](https://img.shields.io/badge/Language-C%2B%2B20%20%7C%20Python%203.10%2B-blue.svg)
![Architecture](https://img.shields.io/badge/Target-x86__64%20%7C%20UEFI-orange.svg)
![Tests](https://img.shields.io/badge/tests-986%20passed%20(ch18%2015%2F15)-brightgreen.svg)
![Progress](https://img.shields.io/badge/curriculum-58.3%25%20(133%2F228)-yellow.svg)
![License](https://img.shields.io/badge/license-MIT-green.svg)

---

## 📖 1. 書籍・教材概要

本リポジトリは、内田公太（uchan）氏の名著**『ゼロからのOS自作入門』（マイナビ出版, 2021年, 通称「みかん本」）**および公式リポジトリ（[`uchan-nos/mikanos`](https://github.com/uchan-nos/mikanos)）を題材とした、**完全自己完結型の現代OSアーキテクチャ・C++カーネル実装・対話型シミュレーション学習リポジトリ**です。

- **原著情報**: 内田公太 著『ゼロからのOS自作入門』（マイナビ出版, 2021年3月発売, 全31章＋付録）
- **完全自己完結保証**: 書籍や膨大なハードウェア仕様書（Intel SDM / UEFI Spec / xHCI Spec）を別途開かなくても、**各節の Jupyter Notebook を読むだけで、OSの動作原理・ビット構造・C++実装・アセンブリ連携・落とし穴のすべてが日本語で深く理解できる**ように設計されています。
- **全セル実行エラーゼロ保証**: 収録されているすべての Notebook は全セル正常実行済み（エラーゼロ）であり、対応する単体テスト（`pytest` および C++20 検証コード）が全件パスしています。

---

## 🌟 2. 主な特徴（Key Features）

1. **原著の全31章・全197節・全コラムを完全網羅する詳細 Notebook**
   - UEFI ブートローダ（EDK II）から、GOP ピクセル描画、PCI / USB 3.0 (xHCI) マウス・キーボードドライバ、IDT 割り込み、4階層ページング、マルチウィンドウ GUI、プリエンプティブ・マルチタスク、FAT ファイルシステム、ELF アプリ実行、システムコール、デマンドページング・Copy-on-Write、パイプ通信までを1節単位で徹底解剖します。
2. **Google Colab 完全対応（1クリック即時起動・自動環境セットアップ）**
   - すべてのノートブックの先頭セル（Cell 0）に **Google Colab 自動環境セットアップコード** が配備されています。バッジから開いた後、先頭セルを実行するだけで、リポジトリのクローン・依存ライブラリの導入・共通モジュールのインストール・作業ディレクトリの移動が全自動で完了し、追加のコマンド入力なしで直ちに学習を開始できます。
3. **ハードウェア構造図 & フレームバッファ出力の高解像度再現**
   - メモリマップ、ページテーブル、GDT/IDT、リングバッファ、および MikanOS の GOP フレームバッファ描画結果を `result/` ディレクトリに高解像度（DPI 300）で保存・可視化します。
4. **全章末の演習問題（Exercises）完備**
   - 各章末に理論・ビット計算・C++/Python 実装の穴埋め演習問題 Notebook（`{ch}/{ch}_Exercises.ipynb`）を配置し、`assert` による即時自己採点が可能です。
5. **共通 OS シミュレーション基盤パッケージ（`pip install -e .`）**
   - `common/` ディレクトリに GOP フレームバッファシミュレータ（`FrameBufferSimulator`）、4階層ページング計算機（`PageTableAddress`）、物理フレーム管理（`BitmapMemoryManager`）を提供しています。
6. **包括的単体テストスイート（`pytest` & Modern CMake C++20）**
   - OS コアデータ構造・アドレス計算・ビットフィールド操作の正確性を `tests/` で自動検証します。

---

## 📂 3. ディレクトリ構成

```text
study-mikanos/
├── README.md                  # 📖 公式ポータル・カリキュラム進捗・Colab直通リンク集
├── AGENT.md                   # 🤖 AIエージェント特化実行規範 (Agent.md シンボリックリンク完備)
├── TASK.md                    # 📋 全32章・228ユニット進捗台帳 & Active Lock 管理
├── CMakeLists.txt             # 🛠️ C++20 ホスト側OSコア構造検証ビルド定義
├── pyproject.toml             # 📦 Python 共通パッケージ定義 (pip install -e .)
├── requirements.txt           # 📦 Python 依存ライブラリ一覧
├── pytest.ini                 # 🧪 pytest 設定ファイル
├── common/                    # 🧩 共通 OS シミュレーション・可視化基盤パッケージ
│   ├── __init__.py
│   └── os_sim.py              #    (FrameBufferSimulator, PageTableAddress, BitmapMemoryManager)
├── src/                       # 💻 各章のスタンドアロン C++20 検証コード (src/ch00/, src/ch01/...)
├── tests/                     # ✅ 単体テストスイート (pytest & C++ 検証テスト)
│   └── test_smoke.py
└── 0/ 〜 31/                  # 📚 各章ディレクトリ (Notebook, Exercises, result/ 高解像度図版)
```

---

## 🚀 4. クイックスタート（2大導線）

### 導線 A: Google Colab によるブラウザ即時実行（環境構築ゼロ）
下の「**ノートブック一覧 & Google Colab リンク**」から読みたい節の **[![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)]** バッジをクリックし、先頭セル（Cell 0）を実行するだけで、ブラウザ上で C++20 コンパイル実行と OS シミュレーション・図版生成がすぐに行えます。

### 導線 B: ローカル環境でのセットアップ & テスト実行

```bash
# 1. リポジトリのクローン
git clone https://github.com/miyayudai/study-mikanos.git
cd study-mikanos

# 2. 依存パッケージと共通モジュールのインストール
pip install -r requirements.txt
pip install -e .

# 3. 単体テストスイートの実行
pytest tests/

# 4. C++20 スタンドアロン検証ターゲットのビルド (CMake)
cmake -B build -S .
cmake --build build
```

---

## 📊 5. 全章カリキュラムと進捗一覧

| Chapter | タイトル | 節数 | 対応タグ範囲 | 主なトピック | 演習問題 | 状態 |
|:---:|---|:---:|:---:|---|:---:|:---:|
| **第0章** | OSって個人で作れるの？ | 5 | - | OSの作り方、POSIX、ブート手順、MikanOS全体像 | [`0_Exercises.ipynb`](0/0_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第1章** | PCの仕組みとハローワールド | 9 | - | UEFIブート、PE32+/COFFとELF、最小UEFIアプリ | [`1_Exercises.ipynb`](1/1_Exercises.ipynb) | `[x]` 完了 (10/10) |
| **第2章** | EDK II入門とメモリマップ | 9 | `day02a`–`02b` | EDK II、`GetMemoryMap()`、ポインタとアロー演算子 | [`2_Exercises.ipynb`](2/2_Exercises.ipynb) | `[x]` 完了 (10/10) |
| **第3章** | 画面表示の練習とブートローダ | 7 | `day03a`–`03d` | QEMUモニタ、x86-64レジスタ、GOP描画、Red Zone | [`3_Exercises.ipynb`](3/3_Exercises.ipynb) | `[x]` 完了 (8/8) |
| **第4章** | ピクセル描画とmake入門 | 5 | `day04a`–`04d` | Makefile、System V ABI、`PixelWriter`、vtable、ELFローダ | [`4_Exercises.ipynb`](4/4_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第5章** | 文字表示とコンソールクラス | 6 | `day05a`–`05f` | ビットマップフォント、分割コンパイル、`Console`、`printk` | [`5_Exercises.ipynb`](5/5_Exercises.ipynb) | `[x]` 完了 (7/7) |
| **第6章** | マウス入力とPCI | 4 | `day06a`–`06c` | マウスカーソル、PCI探索、xHCI初期化とポーリング | [`6_Exercises.ipynb`](6/6_Exercises.ipynb) | `[x]` 完了 (5/5) |
| **第7章** | 割り込みとFIFO | 10 | `day07a`–`07b` | IDT、MSI割り込み、リングバッファ `ArrayQueue` | [`7_Exercises.ipynb`](7/7_Exercises.ipynb) | `[x]` 完了 (11/11) |
| **第8章** | メモリ管理 | 7 | `day08a`–`08c` | カーネルスタック移動、GDT、初期ページング、`BitmapMemoryManager` | [`8_Exercises.ipynb`](8/8_Exercises.ipynb) | `[x]` 完了 (8/8) |
| **第9章** | 重ね合わせ処理 | 7 | `day09a`–`09e` | `sbrk`と`new`、`LayerManager`、差分再描画・スクロール高速化 | [`9_Exercises.ipynb`](9/9_Exercises.ipynb) | `[x]` 完了 (8/8) |
| **第10章** | ウィンドウ | 7 | `day10a`–`10g` | ウィンドウ描画、シャドウバッファによるチラつき解消、ドラッグ移動 | [`10_Exercises.ipynb`](10/10_Exercises.ipynb) | `[x]` 完了 (8/8) |
| **第11章** | タイマとACPI | 5 | `day11a`–`11e` | Local APICタイマ、`TimerManager`、RSDPとACPI PMタイマ | [`11_Exercises.ipynb`](11/11_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第12章** | キー入力 | 6 | `day12a`–`12f` | FADT、タイマ較正、USBキーボードHID、テキストボックス、カーソル点滅 | [`12_Exercises.ipynb`](12/12_Exercises.ipynb) | `[x]` 完了 (7/7) |
| **第13章** | マルチタスク(1) | 5 | `day13a`–`13d` | `TaskContext`、`SwitchContext`アセンブリ、`TaskManager` | [`13_Exercises.ipynb`](13/13_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第14章** | マルチタスク(2) | 5 | `day14a`–`14d` | スリープ/起床、イベント待機、優先度スケジューラ、`TaskIdle` | [`14_Exercises.ipynb`](14/14_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第15章** | ターミナル | 4 | `day15a`–`15d` | メインタスク描画集約、アクティブウィンドウ、`Terminal`、部分再描画高速化 | [`15_Exercises.ipynb`](15/15_Exercises.ipynb) | `[x]` 完了 (5/5) |
| **第16章** | コマンド | 6 | `day16a`–`16f` | キー配送、`echo`/`clear`/`lspci`、コマンド履歴、省電力化 | [`16_Exercises.ipynb`](16/16_Exercises.ipynb) | `[x]` 完了 (7/7) |
| **第17章** | ファイルシステム | 5 | `day17a`–`17b` | FAT構造、BPB、ディレクトリエントリ、`ls`コマンド | [`17_Exercises.ipynb`](17/17_Exercises.ipynb) | `[x]` 完了 (6/6) |
| **第18章** | アプリケーション | 4 | `day18a`–`18d` | FATクラスタチェーン、ELFアプリ実行、逆ポーランド計算機 | `18_Exercises.ipynb` | `[-]` 進行中 (3/5) |
| **第19章** | ページング | 8 | `day19a` | 48bit仮想アドレス、4階層ページング構築と解放 | `19_Exercises.ipynb` | `[ ]` 未着手 (0/9) |
| **第20章** | システムコール | 7 | `day20a`–`20e` | Ring 0/3分離、TSS、CPU例外ハンドラ、`SYSCALL`/`SYSRET` | `20_Exercises.ipynb` | `[ ]` 未着手 (0/8) |
| **第21章** | アプリからウィンドウ | 9 | `day21a`–`21f` | IST、`PutString`、`SyscallExit`、スタック復帰、ウィンドウ生成API | `21_Exercises.ipynb` | `[ ]` 未着手 (0/10) |
| **第22章** | グラフィックとイベント(1) | 7 | `day22a`–`22g` | `exit()`、矩形・ブレゼンハム線分描画、`ReadEvent`キー待機 | `22_Exercises.ipynb` | `[ ]` 未着手 (0/8) |
| **第23章** | グラフィックとイベント(2) | 5 | `day23a`–`23e` | マウスイベント、ペイントソフト、タイマ、ブロック崩しゲーム | `23_Exercises.ipynb` | `[ ]` 未着手 (0/6) |
| **第24章** | 複数のターミナル | 7 | `day24a`–`24g` | 複数ターミナル、タスク別PML4分離、悪意あるアプリからのOS保護 | `24_Exercises.ipynb` | `[ ]` 未着手 (0/8) |
| **第25章** | アプリでファイル読み込み | 3 | `day25a`–`25c` | サブディレクトリ探索、`open`/`read`、`grep`正規表現検索 | `25_Exercises.ipynb` | `[ ]` 未着手 (0/4) |
| **第26章** | アプリでファイル書き込み | 6 | `day26a`–`26d` | `FileDescriptor`抽象化、標準入力、EOF、FATファイル書き込み | `26_Exercises.ipynb` | `[ ]` 未着手 (0/7) |
| **第27章** | アプリのメモリ管理 | 4 | `day27a`–`27d` | デマンドページング、`mmap`、`memstat`、Copy-on-Write (CoW) | `27_Exercises.ipynb` | `[ ]` 未着手 (0/5) |
| **第28章** | 日本語表示とリダイレクト | 3 | `day28a`–`28c` | UTF-8デコーダ、FreeType日本語フォント描画、`>`リダイレクト | `28_Exercises.ipynb` | `[ ]` 未着手 (0/4) |
| **第29章** | アプリ間通信 | 9 | `day29a`–`29d` | 終了コード、パイプ（`PipeDescriptor`）、`sort`、共有メモリ | `29_Exercises.ipynb` | `[ ]` 未着手 (0/10) |
| **第30章** | おまけアプリ | 6 | `day30a`–`30f` | `PATH`解決、`more`/`cat`、閉じるボタン、`tview`、`gview` | `30_Exercises.ipynb` | `[ ]` 未着手 (0/7) |
| **第31章・付録** | これからの道 & 付録 A〜F | 7 | `v1.0` | 発展テーマ、QEMU/Docker環境、Git差分解析、EDK II、iPXE | - | `[ ]` 未着手 (0/7) |

---

## 📓 6. ノートブック一覧 & Google Colab リンク

### 第0章 OSって個人で作れるの？ (`0/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`0.1_How_to_Build_an_OS.ipynb`](0/0.1_How_to_Build_an_OS.ipynb) | 0.1 OSの作り方（コード規模の定量比較・既存改造 vs フルスクラッチ・段階的成長曲線） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0.1_How_to_Build_an_OS.ipynb) |
| [`0.2_What_is_an_OS_and_POSIX.ipynb`](0/0.2_What_is_an_OS_and_POSIX.ipynb) | 0.2 そもそもOSって何？（ハードウェア抽象化・リソース管理・Ring 0/3 特権境界・POSIX規格とNewlib） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0.2_What_is_an_OS_and_POSIX.ipynb) |
| [`0.3_Steps_to_Build_an_OS.ipynb`](0/0.3_Steps_to_Build_an_OS.ipynb) | 0.3 OS自作の手順（ビルドパイプライン・フリースタンディング環境 `-mno-red-zone`・UEFIブートメディアとQEMUモニタデバッグ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0.3_Steps_to_Build_an_OS.ipynb) |
| [`0.4_How_to_Enjoy_OS_Development.ipynb`](0/0.4_How_to_Enjoy_OS_Development.ipynb) | 0.4 OS自作の楽しみ方（スモールステップ開発・QEMU vs 実機ハイブリッド戦略・printfのない世界の5大デバッグ思考法） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0.4_How_to_Enjoy_OS_Development.ipynb) |
| [`0.5_Big_Picture_of_MikanOS.ipynb`](0/0.5_Big_Picture_of_MikanOS.ipynb) | 0.5 OS自作の全体像（全30章・7大フェーズロードマップ・UEFI/x86-64/C++20技術的必然性と4層システムアーキテクチャ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0.5_Big_Picture_of_MikanOS.ipynb) |
| [`0_Exercises.ipynb`](0/0_Exercises.ipynb) | 第0章 演習問題（OSの役割・Ring 0/3特権分離・Freestanding検証・二分探索デバッガ・C++20ディスパッチャ・総合テスト10問） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/0/0_Exercises.ipynb) |

### 第1章 PCの仕組みとハローワールド (`1/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`1.1_Hello_World_Binary.ipynb`](1/1.1_Hello_World_Binary.ipynb) | 1.1 ハローワールド（PE32+ヘッダ構造・x86-64機械語解読・Microsoft x64呼び出し規約とスタック整列・バイナリ合成） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.1_Hello_World_Binary.ipynb) |
| [`1.2_Finding_USB_Device_Names.ipynb`](1/1.2_Finding_USB_Device_Names.ipynb) | 1.2 USBメモリのデバイス名の探し方（Linuxブロックデバイス層・dev_tビット数理・USBエニュメレーション・FAT32配置と誤破壊防止） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.2_Finding_USB_Device_Names.ipynb) |
| [`1.3_Working_with_WSL.ipynb`](1/1.3_Working_with_WSL.ipynb) | 1.3 WSLでのやり方（WSL1 vs WSL2 内部アーキテクチャ・DrvFs/9Pマウント数理・USB/IPパススルー・UEFIブート配置スクリプト） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.3_Working_with_WSL.ipynb) |
| [`1.4_Running_on_QEMU_OVMF.ipynb`](1/1.4_Running_on_QEMU_OVMF.ipynb) | 1.4 エミュレータでのやり方（QEMU仮想PCアーキテクチャ・OVMF Flash分離・仮想FAT32オンザフライ合成とUEFIブートフロー） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.4_Running_on_QEMU_OVMF.ipynb) |
| [`1.5_What_Actually_Happened.ipynb`](1/1.5_What_Actually_Happened.ipynb) | 1.5 結局、何をやったのか？（CPUリセットベクタ0xFFFFFFF0数理・UEFI PI 5大フェーズ・標準フォールバック探索決定木・PE32+再配置と画面描画トレース） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.5_What_Actually_Happened.ipynb) |
| [`1.6_Hands_On_Mindset.ipynb`](1/1.6_Hands_On_Mindset.ipynb) | 1.6 とにかく手を動かそう（実験・観察OODAループ・UTF-16LE文字列改変・ヌル終端欠落とゴミ露出・セクション超過・機械語無限ループ解除） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.6_Hands_On_Mindset.ipynb) |
| [`1.7_Booting_with_UEFI_BIOS.ipynb`](1/1.7_Booting_with_UEFI_BIOS.ipynb) | 1.7 UEFI BIOSによる起動（レガシーBIOS vs UEFI・16bitリアルモードとA20ゲート・MBR 2TiB限界 vs GPT 9.4ZB・Boot/Runtimeサービス分離） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.7_Booting_with_UEFI_BIOS.ipynb) |
| [`1.8_Tools_for_OS_Development.ipynb`](1/1.8_Tools_for_OS_Development.ipynb) | 1.8 OSを作る道具（フリースタンディング環境・クロスコンパイルとターゲットトリプル・LLVM/Clangモジュラー設計・4大必須フラグ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.8_Tools_for_OS_Development.ipynb) |
| [`1.9_Hello_World_in_C_and_PE_COFF_ELF.ipynb`](1/1.9_Hello_World_in_C_and_PE_COFF_ELF.ipynb) | 1.9 C言語でハローワールド（最小Freestanding C実装・EFI_SYSTEM_TABLE 52Bオフセット数理・Thisポインタ・PE32+ vs ELF64徹底比較） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1.9_Hello_World_in_C_and_PE_COFF_ELF.ipynb) |
| [`1_Exercises.ipynb`](1/1_Exercises.ipynb) | 第1章 演習問題（PE32+/x64 ABI理論・dev_t/LBA数理・UTF-16LE・C++20検証・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/1/1_Exercises.ipynb) |

### 第2章 EDK II入門とメモリマップ (`2/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`2.1_Introduction_to_EDK2.ipynb`](2/2.1_Introduction_to_EDK2.ipynb) | 2.1 EDK II入門（EDK IIアーキテクチャ・MdePkgとMikanLoaderPkg・DEC/INF/DSCメタ仕様・依存性注入・6段階ビルドパイプライン） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.1_Introduction_to_EDK2.ipynb) |
| [`2.2_Hello_World_with_EDK2.ipynb`](2/2.2_Hello_World_with_EDK2.ipynb) | 2.2 EDK IIでハローワールド（`osbook_day02a`・`MikanLoaderPkg`構成・`UefiMain`とABI・UTF-16LE・コラム2.1 プリプロセッサ展開と探索パス・インクルードガード） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.2_Hello_World_with_EDK2.ipynb) |
| [`2.3_Main_Memory_Architecture.ipynb`](2/2.3_Main_Memory_Architecture.ipynb) | 2.3 メインメモリ（物理アドレス空間とバス幅数理・RAM vs MMIOのメカニズム・PCIホールとメモリスパース性・レガシー1MB PCマップ・C++20/Pythonシミュレーション） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.3_Main_Memory_Architecture.ipynb) |
| [`2.4_UEFI_Memory_Map_Concept.ipynb`](2/2.4_UEFI_Memory_Map_Concept.ipynb) | 2.4 メモリマップ（メモリマップの概念と役割・EFI_MEMORY_DESCRIPTOR 40B構造体数理・EFI_MEMORY_TYPE全16種分類・ExitBootServices前後のメモリライフサイクル・属性フラグ・可変長ディスクリプタとポインタ演算の罠） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.4_UEFI_Memory_Map_Concept.ipynb) |
| [`2.5_Getting_Memory_Map.ipynb`](2/2.5_Getting_Memory_Map.ipynb) | 2.5 メモリマップの取得（`osbook_day02b`・`gBS->GetMemoryMap()`引数仕様・`EFI_BUFFER_TOO_SMALL`・`struct MemoryMap`設計・16KiB固定バッファ vs 動的確保の動く標的問題・`MapKey`と`ExitBootServices()`整合性・可変長バイトポインタ走査） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.5_Getting_Memory_Map.ipynb) |
| [`2.6_Saving_Memory_Map_to_File.ipynb`](2/2.6_Saving_Memory_Map_to_File.ipynb) | 2.6 メモリマップのファイルへの保存（`osbook_day02b`・`EFI_SIMPLE_FILE_SYSTEM_PROTOCOL`・`EFI_FILE_PROTOCOL`・`OpenRootDir`プロトコル解決チェーン・UTF-16LEパスとOpenモード・`SaveMemoryMap`・可変長バイトポインタ走査・属性マスク `& 0xffffflu`・`Close`フラッシュ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.6_Saving_Memory_Map_to_File.ipynb) |
| [`2.7_Analyzing_Memory_Map_Output.ipynb`](2/2.7_Analyzing_Memory_Map_Output.ipynb) | 2.7 メモリマップの確認（出力CSVのパース・EfiConventionalMemory空きRAM集計・ExitBootServices後のBootServicesCode/Data回収可能メモリ数理・物理アドレス断片化・MMIOホール・カーネル配置アドレス0x100000の必然性・C++20/Pythonシミュレーション） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.7_Analyzing_Memory_Map_Output.ipynb) |
| [`2.8_Pointers_Part1_Address_and_Pointer.ipynb`](2/2.8_Pointers_Part1_Address_and_Pointer.ipynb) | 2.8 ポインタ入門(1)：アドレスとポインタ（メモリバイト配列数理・64bitポインタサイズ不変性・アドレス演算子 &・リトルエンディアン・デリファレンス *・ポインタ型とアクセス幅・ポインタ算術スケーリング・メモリマップ走査キャスト・VRAM直接描画布石・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.8_Pointers_Part1_Address_and_Pointer.ipynb) |
| [`2.9_Pointers_and_Arrow_Operator.ipynb`](2/2.9_Pointers_and_Arrow_Operator.ipynb) | 2.9 ポインタとアロー演算子（構造体メモリレイアウト・自然アライメントとパディング数理・アロー演算子と(*p).member完全等価性・x86-64オフセット解決・コラム2.2 ポインタのポインタ(二重ポインタT**)・値渡しvsポインタ渡し・UEFI OpenRootDir出力引数パターン・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2.9_Pointers_and_Arrow_Operator.ipynb) |
| [`2_Exercises.ipynb`](2/2_Exercises.ipynb) | 第2章 演習問題（EDK IIビルド構成・メモリディスクリプタ・空きRAM集計・ポインタ算術・アライメント・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/2/2_Exercises.ipynb) |

### 第3章 画面表示の練習とブートローダ (`3/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`3.1_QEMU_Monitor_and_Debugging.ipynb`](3/3.1_QEMU_Monitor_and_Debugging.ipynb) | 3.1 QEMUモニタ（非侵襲ハードウェアインスペクタ・GUI/CLI操作モード・`info registers`レジスタ状態解読・`xp`物理メモリダンプとリトルエンディアン数理・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.1_QEMU_Monitor_and_Debugging.ipynb) |
| [`3.2_x86_64_Registers.ipynb`](3/3.2_x86_64_Registers.ipynb) | 3.2 レジスタ（x86-64汎用レジスタ体系・32ビットゼロ拡張の罠とアウトオブオーダー最適化・RIP/RSPスタック動作・RFLAGSフラグ演算数理・CR0/CR3/CR4・ABI呼び出し規約・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.2_x86_64_Registers.ipynb) |
| [`3.3_First_Kernel_and_Red_Zone.ipynb`](3/3.3_First_Kernel_and_Red_Zone.ipynb) | 3.3 初めてのカーネル（ブートローダからの脱皮・1MiB物理配置・ExitBootServicesの主権移譲とMapKeyリトライ・ELF64エントリポイント導出数理・コラム3.1レッドゾーンの罠・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.3_First_Kernel_and_Red_Zone.ipynb) |
| [`3.4_Drawing_Pixels_from_Bootloader.ipynb`](3/3.4_Drawing_Pixels_from_Bootloader.ipynb) | 3.4 ブートローダからピクセルを描く（`osbook_day03b`・UEFI GOPプロトコル探索とGUID解決・`LocateHandleBuffer`/`OpenProtocol`・階層モード構造体・走査線ストライド数理と斜め歪みバグ・VRAM直接ポインタ書き込みによる全画面白色描画・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.4_Drawing_Pixels_from_Bootloader.ipynb) |
| [`3.5_Drawing_Pixels_from_Kernel.ipynb`](3/3.5_Drawing_Pixels_from_Kernel.ipynb) | 3.5 カーネルからピクセルを描く（`osbook_day03c`・ブートローダ主導からカーネル自立への転換・ExitBootServices・引数引き渡し・Microsoft x64 vs System V AMD64 ABI境界問題・EFIAPI省略の奇跡・`reinterpret_cast`・`i % 256` カラーストライプとモアレ数理・HLT特権命令・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.5_Drawing_Pixels_from_Kernel.ipynb) |
| [`3.6_Error_Handling_and_Pointer_Casts.ipynb`](3/3.6_Error_Handling_and_Pointer_Casts.ipynb) | 3.6 エラー処理をしよう（`osbook_day03d`・サイレントクラッシュの撲滅・`EFI_STATUS` 64ビット構造・`EFI_ERROR` 2の補数数理・EDK II `%r` 書式指定・Graceful Degradation `\memmap` エラー無視・`HLT` 特権命令と CPU 省電力状態 `Halt()`・コラム3.2 ポインタのキャストと C++ 4大キャスト型安全性・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.6_Error_Handling_and_Pointer_Casts.ipynb) |
| [`3.7_Pointers_Part2_Assembly_Level.ipynb`](3/3.7_Pointers_Part2_Assembly_Level.ipynb) | 3.7 ポインタ入門(2)：ポインタとアセンブリ言語（CPU物理アドレッシング・MOV命令と間接参照[...]・メモリアクセスサイズ指定子・SIBハードウェア数理・LEA vs MOVの決定的な違い・スタック相対アドレッシングとダングリングポインタ・ピクセルループ逆アセンブル解析・SIMD自動ベクトル化・volatileの不可欠性・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3.7_Pointers_Part2_Assembly_Level.ipynb) |
| [`3_Exercises.ipynb`](3/3_Exercises.ipynb) | 第3章 演習問題（QEMUモニタ・x86-64レジスタ・Red Zone・UEFI GOPストライド数理・引数引き渡しABI・アセンブリSIB・C++20検証・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/3/3_Exercises.ipynb) |

### 第4章 ピクセル描画とmake入門 (`4/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`4.1_Introduction_to_Make.ipynb`](4/4.1_Introduction_to_Make.ipynb) | 4.1 make入門（`osbook_day04a`・kernel/Makefile・依存関係DAGとトポロジカルソート数理・タイムスタンプ比較則・自動変数・.PHONY保護・ベアメタルC++ビルドフラグ完全解読） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4.1_Introduction_to_Make.ipynb) |
| [`4.2_Drawing_Pixels_Freely_and_ABI.ipynb`](4/4.2_Drawing_Pixels_Freely_and_ABI.ipynb) | 4.2 ピクセルを自在に描く（`osbook_day04b`・`FrameBufferConfig`構造体・VRAM2次元座標写像数理・スキャンラインストライド・RGB/BGR画素構成・白クリア＆矩形描画・コラム4.1 ABI徹底解剖・System V vs MS x64・EFIAPI省略の真相） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4.2_Drawing_Pixels_Freely_and_ABI.ipynb) |
| [`4.3_Refactoring_with_Cpp_OOP.ipynb`](4/4.3_Refactoring_with_Cpp_OOP.ipynb) | 4.3 C++の機能を使って書き直す（`osbook_day04c`・`PixelWriter`抽象基底クラス・純粋仮想関数・継承コンストラクタ・配置new・フリースタンディング静的バッファ配置・コラム4.2 コンパイルエラーはお友達・vtable分岐予測・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4.3_Refactoring_with_Cpp_OOP.ipynb) |
| [`4.4_Virtual_Method_Table_vtable.ipynb`](4/4.4_Virtual_Method_Table_vtable.ipynb) | 4.4 vtable（仮想関数テーブル・`_vptr`とItanium C++ ABIメモリレイアウト・`mov rax, [rdi]; call [rax+16]`逆アセンブル・純粋仮想関数トラップ・`__cxa_pure_virtual`リンカ解決・ベアメタルHLT保護・ゼロオーバーヘッド原則） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4.4_Virtual_Method_Table_vtable.ipynb) |
| [`4.5_Loading_ELF_Segments_Properly.ipynb`](4/4.5_Loading_ELF_Segments_Properly.ipynb) | 4.5 ローダを改良する（`osbook_day04d`・ELF-64仕様・`Elf64_Ehdr`/`Phdr`・`PT_LOAD`セグメント配置・`.bss`ゼロクリア・二段階ロードアーキテクチャ・`AllocatePool`/`FreePool`・エントリポイント特定） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4.5_Loading_ELF_Segments_Properly.ipynb) |
| [`4_Exercises.ipynb`](4/4_Exercises.ipynb) | 第4章 演習問題（Makefile DAG自動変数・ベアメタルフラグ・FrameBufferConfig座標変換数理・System V vs MS x64 ABI・PixelWriter多態性と配置new・vtableメモリレイアウト・純粋仮想関数トラップ・ELF64 PT_LOADと.bssゼロクリア・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/4/4_Exercises.ipynb) |

### 第5章 文字表示とコンソールクラス (`5/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`5.1_Drawing_Characters_and_References.ipynb`](5/5.1_Drawing_Characters_and_References.ipynb) | 5.1 文字を書いてみる（`osbook_day05a`・8x16ビットマップフォント・`kFontA[16]`グリフデータ・左シフトビット判定数理・VRAM文字描画・文字送り+8px・コラム5.1 参照とポインタ・System V ABIレジスタ渡し・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.1_Drawing_Characters_and_References.ipynb) |
| [`5.2_Separate_Compilation_and_Linking.ipynb`](5/5.2_Separate_Compilation_and_Linking.ipynb) | 5.2 分割コンパイル（`osbook_day05b`・graphics/font/main分割・翻訳単位・宣言vs定義・ODR単一定義規則・`#pragma once`インクルードガード・シンボルテーブルT/R/D/U・LLDシンボル解決・Makefile依存関係自動生成`clang++ -MM`・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.2_Separate_Compilation_and_Linking.ipynb) |
| [`5.3_Generating_Hankaku_Font_Object.ipynb`](5/5.3_Generating_Hankaku_Font_Object.ipynb) | 5.3 フォントを増やそう（`osbook_day05c`・アスキーアート`hankaku.txt`・`makefont.py`ビット圧縮・`objcopy`生バイナリELF64化・特殊シンボル`_start`/`_end`/`_size`・絶対シンボル`&_size`落とし穴・`GetFont(c)`数理・ASCII 94文字連続描画・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.3_Generating_Hankaku_Font_Object.ipynb) |
| [`5.4_String_Rendering_and_sprintf.ipynb`](5/5.4_String_Rendering_and_sprintf.ipynb) | 5.4 文字列描画とsprintf()（`osbook_day05d`・`WriteString`文字列連続描画・等幅8px送り数理・終端ヌル文字`'\0'`走査・Newlib標準Cライブラリ静的リンク`-lc`・システムコールスタブ`sbrk`の必然性・可変長引数`va_list`とSystem V AMD64 ABIレジスタ規約・`%al`浮動小数点引数数・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.4_String_Rendering_and_sprintf.ipynb) |
| [`5.5_Implementing_Console_Class.ipynb`](5/5.5_Implementing_Console_Class.ipynb) | 5.5 コンソールクラス（`osbook_day05e`・Consoleクラス設計・80列x25行テキストバッファ`buffer_[25][81]`・MMIO Read Penalty回避と二重管理モデル・カーソル自動前進・改行`\n`処理・最下行あふれ時の4段階スクロールシーケンス・VRAM消去・行シフト`memcpy`・再描画・最下行クリア・Newlib `sbrk`スタブPOSIX準拠改善`errno=ENOMEM`・27行出力実験・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.5_Implementing_Console_Class.ipynb) |
| [`5.6_Implementing_printk.ipynb`](5/5.6_Implementing_printk.ipynb) | 5.6 printk()（`osbook_day05f`・カーネル書式付き出力printk・Linux由来命名・グローバルコンソール配置new・ベアメタル静的初期化の罠とCRT不在・可変長引数`<cstdarg>`・System V AMD64 ABI引数レジスタ規約・レジスタ退避領域`reg_save_area`・`va_list`構造体内部オフセット数理・`vsprintf`/`vsnprintf`バッファオーバーフロー保護・27行出力実験と3回スクロール検証・シリアルコンソールコラム・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5.6_Implementing_printk.ipynb) |
| [`5_Exercises.ipynb`](5/5_Exercises.ipynb) | 第5章 演習問題（8x16ビットマップフォントMSBビット展開・C++参照vsポインタ・objcopyリンカシンボル・Newlib sbrkスタブ・System V AMD64 va_list ABI・25行Consoleスクロール数理・printkバッファ切り詰め安全性・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/5/5_Exercises.ipynb) |

### 第6章 マウス入力とPCI (`6/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`6.1_Rendering_Mouse_Cursor.ipynb`](6/6.1_Rendering_Mouse_Cursor.ipynb) | 6.1 マウスカーソル（`osbook_day06a`・2次元幾何ベクトル `Vector2D<T>` ゼロオーバーヘッド構造・外枠描画 `DrawRectangle` 重複排除最適化・塗りつぶし `FillRectangle` 走査線数理・デスクトップ領域分割・アスキーアートスプライト `mouse_cursor_shape`・白黒反転HCI視覚人間工学・透過色カラーキーイング・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/6/6.1_Rendering_Mouse_Cursor.ipynb) |
| [`6.2_USB_3_0_xHCI_Architecture.ipynb`](6/6.2_USB_3_0_xHCI_Architecture.ipynb) | 6.2 USBホストドライバ（UHCI/OHCI/EHCIからxHCIへの進化・Companion Controller解消・USB階層トポロジー・4大転送モード・DCBAA・Device Context・Transfer/Command/Event 3大リング・Doorbellレジスタ・16バイト固定長TRB・Cycle Bit (PCS/CCS) ロックフリー同期数理・Link TRB Toggle Cycle・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/6/6.2_USB_3_0_xHCI_Architecture.ipynb) |
| [`6.3_Scanning_PCI_Configuration_Space.ipynb`](6/6.3_Scanning_PCI_Configuration_Space.ipynb) | 6.3 PCIデバイスの探索（`osbook_day06b`・PCIバストポロジー・PMIO vs MMIO・`in`/`out`命令と`IoIn32`/`IoOut32`・`CONFIG_ADDRESS` 0x0CF8ビット数理・Type 00h/01hヘッダ・単一/多重ファンクション走査・PCI-to-PCIブリッジ再帰探索・xHCIクラスコード`0x0C0330`特定・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/6/6.3_Scanning_PCI_Configuration_Space.ipynb) |
| [`6.4_Mouse_Input_via_xHCI_Polling.ipynb`](6/6.4_Mouse_Input_via_xHCI_Polling.ipynb) | 6.4 ポーリングでマウス入力（`osbook_day06c`・PCI BAR0 32bit/64bit数理・MMIOベースアドレス取得・コラム6.2 `static_cast<uint64_t>(0xf)` の謎と符号拡張安全性・Intel `SwitchEhci2Xhci`・xHCI初期化と`Run()`・`ConfigurePort`・HIDマウスドライバ・`MouseCursor`消去と相対移動・ポーリングイベントループ`ProcessEvent`・コラム6.1 カーネルログ関数`Log`/`SetLogLevel`・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/6/6.4_Mouse_Input_via_xHCI_Polling.ipynb) |
| [`6_Exercises.ipynb`](6/6_Exercises.ipynb) | 第6章 演習問題（Vector2D数理・マウスカーソル背景消去再描画・xHCI 16B TRBとCycle Bitトグル同期・PCI MakeAddress 32bit導出・xHCI Class Code・BAR0 MMIO 64bitアドレスデコード・符号拡張バグ防止・C++20検証・10問自己採点テスト・レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/6/6_Exercises.ipynb) |

### 第7章 割り込みとFIFO (`7/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`7.1_Concept_of_Interrupts.ipynb`](7/7.1_Concept_of_Interrupts.ipynb) | 7.1 割り込み（`osbook_day07a`・ポーリングの限界・CPU100%浪費・イベント駆動制御・HLT省電力スリープ・定量的数理モデル・x86-64割り込み例外分類・40B InterruptFrame・IRETQ復帰・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.1_Concept_of_Interrupts.ipynb) |
| [`7.2_Interrupt_Handlers_and_Compiler_Attribute.ipynb`](7/7.2_Interrupt_Handlers_and_Compiler_Attribute.ipynb) | 7.2 割り込みハンドラ（`osbook_day07a`・非同期割り込み・System V AMD64 ABI Caller-saved/Callee-saved レジスタ保護・`InterruptFrame` 40バイト物理構造・16バイトスタックアライメント制約とSSE/AVX・`__attribute__((interrupt))` 自動展開・`IRETQ` 復帰・Local APIC EOI・`IntHandlerXHCI`・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.2_Interrupt_Handlers_and_Compiler_Attribute.ipynb) |
| [`7.3_Interrupt_Vectors_in_x86_64.ipynb`](7/7.3_Interrupt_Vectors_in_x86_64.ipynb) | 7.3 割り込みベクタ（`osbook_day07a`・ベクタ0〜255空間分類・ベクタ0〜31 CPU例外・Fault/Trap/Abort動作比較・スタック上のハードウェアErrorCode有無・MikanOS `InterruptVector::kXHCI` 0x40選定設計・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.3_Interrupt_Vectors_in_x86_64.ipynb) |
| [`7.4_Configuring_IDT_Descriptors.ipynb`](7/7.4_Configuring_IDT_Descriptors.ipynb) | 7.4 割り込み記述子の設定（`osbook_day07a`・IDT割り込み記述子表・16Bゲート記述子構造・64bitアドレス3分割数理・`0x8E00`属性導出・`InterruptDescriptor`・`MakeIDTAttr`/`SetIDTEntry`・10B IDTRレジスタと`LoadIDT`/`LIDT`命令・CPUハードウェアディスパッチシーケンス・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.4_Configuring_IDT_Descriptors.ipynb) |
| [`7.5_Configuring_PCI_MSI_Interrupts.ipynb`](7/7.5_Configuring_PCI_MSI_Interrupts.ipynb) | 7.5 MSI割り込み（`osbook_day07a`・レガシーINTxの限界・MSI/MSI-Xアーキテクチャ・PCI Capabilities Pointer 0x34・単方向連結リスト走査・MSICapability構造・Local APIC 0xFEE00000 メッセージアドレス・データ 0xC040 ビット導出・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.5_Configuring_PCI_MSI_Interrupts.ipynb) |
| [`7.6_Interrupt_Flow_Summary.ipynb`](7/7.6_Interrupt_Flow_Summary.ipynb) | 7.6 割り込みのまとめ（`osbook_day07a`・マウス移動からxHCI Event Ring・PCIe MSI・Local APIC・CPU IF確認・40Bスタック退避・IDT探索・C++ハンドラ・ProcessEvent・EOI・IRETQ復帰までのE2E 12ステージ完全トレース・ハードウェア/ソフトウェア責任分界点・スタックフレーム4態推移・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.6_Interrupt_Flow_Summary.ipynb) |
| [`7.7_Fast_Interrupt_Handling_Top_Bottom_Half.ipynb`](7/7.7_Fast_Interrupt_Handling_Top_Bottom_Half.ipynb) | 7.7 割り込みハンドラの高速化（`osbook_day07b`・モノリシックハンドラの課題・IF=0下での描画危険性・割り込み遅延数理・Top Half / Bottom Halfアーキテクチャ・プリエンプション・`struct Message`・`ArrayQueue<Message>`・スリム化ハンドラ・KernelMainイベントループ・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.7_Fast_Interrupt_Handling_Top_Bottom_Half.ipynb) |
| [`7.8_FIFO_vs_FILO_Data_Structures.ipynb`](7/7.8_FIFO_vs_FILO_Data_Structures.ipynb) | 7.8 FIFOとFILO（キューvsスタック比較・因果律と打鍵順序保証・ドラッグ状態機械矛盾・飢餓現象解析・3大キュー方式比較・malloc非依存静的リングバッファ・2のべき乗ビットマスク最適化・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.8_FIFO_vs_FILO_Data_Structures.ipynb) |
| [`7.9_Implementing_Ring_Buffer_ArrayQueue.ipynb`](7/7.9_Implementing_Ring_Buffer_ArrayQueue.ipynb) | 7.9 キューの実装（`osbook_day07b`・`ArrayQueue<T>`クラステンプレート・依存性注入ゼロ動的確保・`read_pos_`/`write_pos_`/`count_`不変条件・`if`循環分岐数理とCPU除算回避・満杯/空境界判定・1スロット犠牲vs 100%利用効率・ヘッダオンリーODR設計・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.9_Implementing_Ring_Buffer_ArrayQueue.ipynb) |
| [`7.10_Event_Loop_with_Interrupt_Queue.ipynb`](7/7.10_Event_Loop_with_Interrupt_Queue.ipynb) | 7.10 キューを使った割り込み高速化（`osbook_day07b`・Top Half/Bottom Half完全分離・`struct Message`・極小化`IntHandlerXHCI`・`KernelMain`イベントループ・`CLI`クリティカルセクション保護・Lost Wakeupスリープ喪失問題とTOCTOU数理・x86-64 `STI; HLT` 割り込みシャドウハードウェア保証・イベント駆動OS状態機械・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7.10_Event_Loop_with_Interrupt_Queue.ipynb) |
| [`7_Exercises.ipynb`](7/7_Exercises.ipynb) | 第7章 演習問題（割り込みとFIFO 総合演習・スタックフレーム数理・ベクタ空間・IDT記述子分解・PCI MSIレジスタ導出・FIFO vs FILO挙動シミュレーション・ArrayQueue循環数理・CLI/STIとSTI;HLT割り込みシャドウ・C++20単体検証・10問自己採点クイズ・10軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/7/7_Exercises.ipynb) |

### 第8章 メモリ管理 (`8/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`8.1_Role_of_OS_Memory_Management.ipynb`](8/8.1_Role_of_OS_Memory_Management.ipynb) | 8.1 メモリ管理（OS自前メモリ管理の動機・`ExitBootServices`後の制約・PMM vs VMM・4KiBページフレーム数理・ビットマップvsフリーリストvsバディシステム比較・48bit正規仮想アドレス分解・MMUハードウェア保護・#PF例外・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.1_Role_of_OS_Memory_Management.ipynb) |
| [`8.2_Inspecting_UEFI_Memory_Map_in_Kernel.ipynb`](8/8.2_Inspecting_UEFI_Memory_Map_in_Kernel.ipynb) | 8.2 UEFIメモリマップ（`osbook_day08a`・System V AMD64 ABI引数引き渡し`%rdi`/`%rsi`・`MemoryMap`と`MemoryDescriptor`レイアウト・`descriptor_size=48B`と構造体サイズ40B乖離・`desc++`境界破壊Off-by-8バグ実証・`iter += descriptor_size`ポインタ数理・`ExitBootServices`後3大利用可能メモリ`Conventional`/`BootServicesCode`/`Data`回収・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.2_Inspecting_UEFI_Memory_Map_in_Kernel.ipynb) |
| [`8.3_Relocating_Kernel_Data_Structures.ipynb`](8/8.3_Relocating_Kernel_Data_Structures.ipynb) | 8.3 データ構造の移動（`osbook_day08b`・過渡的UEFIメモリの危険性・ブートローダスタックの生存期間・`ExitBootServices`後メモリ再利用による参照破壊シナリオ実証・`KernelMainNewStack`におけるコピーコンストラクタ値コピー・スタック完全分離・ディープコピーvsシャローコピー境界・走査フェーズと確保フェーズの分離数理・`IsAvailable()`カプセル化・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.3_Relocating_Kernel_Data_Structures.ipynb) |
| [`8.4_Switching_Kernel_Stack.ipynb`](8/8.4_Switching_Kernel_Stack.ipynb) | 8.4 スタック領域の移動（`osbook_day08b`・UEFIスタックの危険性・`ExitBootServices`後メモリ再利用破壊回避・`.bss`領域への1MiB独自スタック確保・x86-64 Full Descending Stack数理・`RSP = base + 1MiB`導出・System V AMD64 ABI 16バイトスタックアライメント規約・`movaps` SSE例外防止・`asmfunc.asm` `KernelMain`による`RSP`切り替え・`RDI`/`RSI`透過的フォワード・`.fin` HLT暴走ガード・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.4_Switching_Kernel_Stack.ipynb) |
| [`8.5_Setting_Up_GDT_Segmentation.ipynb`](8/8.5_Setting_Up_GDT_Segmentation.ipynb) | 8.5 セグメンテーションの設定（`osbook_day08b`/`08c`・GDT歴史的変遷・Long ModeフラットモデルとGDT残存理由・Lビット64bit動作指示・DPL特権分離Ring 0 vs Ring 3・64bit `SegmentDescriptor`ビットレイアウト数理・C++符号付きビットフィールド罠回避・16bitセグメントセレクタ導出・カーネルCS `0x08`・ユーザCS `0x13`・10B GDTRと`LoadGDT`/`LGDT`命令・`mov cs, ax`禁止理由と`iretq`スタック偽装アトミックCS切り替え・`SetDSAll(0)`ヌルセレクタ初期化・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.5_Setting_Up_GDT_Segmentation.ipynb) |
| [`8.6_Setting_Up_Identity_Paging.ipynb`](8/8.6_Setting_Up_Identity_Paging.ipynb) | 8.6 ページングの設定（`osbook_day08b`/`08c`・Long Modeとページング必須要件`CR0.PG=1`・UEFIページテーブル脱却・48bit正規仮想アドレス分解`9+9+9+9+12`・PML4/PDP/PD/PT 4階層探索・2MiB Huge PageによるPT全廃・4KiBアライメント制約`alignas(4096)`・64GiB恒等マッピング数理・128MiBから264KiBへ485倍メモリ削減・エントリフラグ`0x003`と`0x083`導出・`CR3`レジスタ設定と自動TLBフラッシュ・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.6_Setting_Up_Identity_Paging.ipynb) |
| [`8.7_Implementing_BitmapMemoryManager.ipynb`](8/8.7_Implementing_BitmapMemoryManager.ipynb) | 8.7 メモリ管理に挑戦（`osbook_day08c`・4KiBページフレーム数理・空間オーバーヘッド`0.00305%`導出・ユーザー定義リテラルと強い型付け`FrameID`/`kNullFrame`・128GiB=3355万フレーム=4MiBビットマップ・1MiBスタック溢れ回避と`.bss`配置`new`・`static_cast<MapLineType>(1)<<bit_index` 64bitシフト安全性・First-Fit `start_frame_id += i + 1` $\mathcal{O}(N)$ スキップ証明・`Free()`自動合体と外部断片化・UEFI `MemoryMap`走査初期化3大不変条件・ホスト単体テスト`CppUTest`全7ケース・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8.7_Implementing_BitmapMemoryManager.ipynb) |
| [`8_Exercises.ipynb`](8/8_Exercises.ipynb) | 第8章 演習問題（メモリ管理総合演習・PMM vs VMM数理・UEFIメモリマップ48B走査とOff-by-8防止・過渡的メモリ退避・.bss 1MiBスタックとSystem V ABI 16B整合・GDT 64bit CSとiretqスタック偽装切替・2MiB Huge Page 64GiB恒等ページング・BitmapMemoryManager First-Fit O(N)スキップ最適化・C++20単体検証・10問自己採点テスト・7軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/8/8_Exercises.ipynb) |

### 第9章 重ね合わせ処理 (`9/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`9.1_Introduction_to_Layer_Compositing.ipynb`](9/9.1_Introduction_to_Layer_Compositing.ipynb) | 9.1 重ね合わせ処理（`osbook_day09a`・マウス移動時の背景破壊問題・画家アルゴリズム・オフスクリーンWindowと透過色カラーキーイング・`Vector2D<T>`・`Layer`・`LayerManager`重なり順スタックと`UpDown`・全画面再描画のボトルネック・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.1_Introduction_to_Layer_Compositing.ipynb) |
| [`9.2_Enabling_Dynamic_Allocation_sbrk.ipynb`](9/9.2_Enabling_Dynamic_Allocation_sbrk.ipynb) | 9.2 new演算子（`osbook_day09a`・動的メモリ確保とヒープの必要性・配置new vs 通常new・Newlibシステムコールスタブ・POSIX `sbrk`とプログラムブレーク・`InitializeHeap`による128MiB一括確保・恒等マッピング下での物理アドレス直接利用・5層メモリスタック・16Bアライメントとチャンク合体・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.2_Enabling_Dynamic_Allocation_sbrk.ipynb) |
| [`9.3_Window_Layer_and_LayerManager.ipynb`](9/9.3_Window_Layer_and_LayerManager.ipynb) | 9.3 重ね合わせ処理の原理 (含 コラム9.1: スマートポインタ)（`osbook_day09a`・Window 2Dオフスクリーンバッファと透過色カラーキーイング・内部クラスWindowWriterアダプタ・Layer座標と共有Window・LayerManager Z-orderスタックとUpDownアルゴリズム・コラム9.1 std::unique_ptr排他所有 vs std::shared_ptr制御ブロック・生ポインタ非所有参照・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.3_Window_Layer_and_LayerManager.ipynb) |
| [`9.4_Profiling_Compositing_Performance.ipynb`](9/9.4_Profiling_Compositing_Performance.ipynb) | 9.4 重ね合わせ処理の時間計測（`osbook_day09b`・Local APIC (LAPIC) タイマ MMIO レジスタ配置 `0xFEE00000`・分周比 1:1・LVT タイママスクとワンショット計測・初期値減算数理・`volatile` 修飾子の意義・全画面再描画のボトルネックとフレーム予算 16.6ms 超過・マウス遅延とキュー滞留・$\mathcal{O}(W \cdot H)$ vs $\mathcal{O}(w \cdot h)$ 1000倍の格差と次節差分再描画への展望・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.4_Profiling_Compositing_Performance.ipynb) |
| [`9.5_Optimizing_Layer_Redraw_Bounding_Box.ipynb`](9/9.5_Optimizing_Layer_Redraw_Bounding_Box.ipynb) | 9.5 重ね合わせ処理の高速化（`osbook_day09c`・FrameBufferクラス・画面VRAMとオフスクリーン抽象化・Windowシャドウバッファ`shadow_buffer_`・透過色有無によるDrawTo高速分岐・非透過レイヤのライン単位一括`memcpy`転送・2次元幾何クリッピング座標数理・120倍超の爆速化実証・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.5_Optimizing_Layer_Redraw_Bounding_Box.ipynb) |
| [`9.6_Measuring_Console_Scroll_Time.ipynb`](9/9.6_Measuring_Console_Scroll_Time.ipynb) | 9.6 スクロール処理の時間計測（`osbook_day09d`・`printk`内Local APICタイマ計測・`[%9d]`フォーマット出力・コンソールスクロール時の57倍遅延解剖・全画面256,000ピクセル消去(82.8%)と24行全文字再展開(16.5%)の二大ボトルネック特定・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.6_Measuring_Console_Scroll_Time.ipynb) |
| [`9.7_Optimizing_Scroll_with_memcpy.ipynb`](9/9.7_Optimizing_Scroll_with_memcpy.ipynb) | 9.7 スクロール処理の高速化（`osbook_day09e`・`FrameBuffer::Move`重複領域走査方向数理・`Window::Move`とシャドウバッファ連携・384ライン一括`memcpy`転送と最下行10,240ピクセルクリア・文字ビットマップ再展開ゼロ化・70倍超の劇的高速化実証・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9.7_Optimizing_Scroll_with_memcpy.ipynb) |
| [`9_Exercises.ipynb`](9/9_Exercises.ipynb) | 第9章 演習問題（重ね合わせ処理・スクロール最適化総合演習・ペインター則と透過色合成数理・Newlib `sbrk`動的ヒープと4KiBページ切り上げ・`LayerManager`スマートポインタ所有権・Local APICタイマMMIOワンショット計測・2次元幾何クリッピング交差数理・走査線一括`memcpy`・スクロール重複判定と高速シフト数理・C++20単体検証・10問自己採点テスト・7軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/9/9_Exercises.ipynb) |

### 第10章 ウィンドウ (`10/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`10.1_Refactoring_Mouse_Class.ipynb`](10/10.1_Refactoring_Mouse_Class.ipynb) | 10.1 もっとマウス（`osbook_day10a`・マウス絶対座標追跡と画面矩形クランプ数理・ホットスポット消失問題の解決・透過色レイヤの幾何交差クリッピング数理・`Window::DrawTo` 二重ループ境界不等式導出・VRAM境界外アクセス完全防止・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.1_Refactoring_Mouse_Class.ipynb) |
| [`10.2_Drawing_First_GUI_Window.ipynb`](10/10.2_Drawing_First_GUI_Window.ipynb) | 10.2 はじめてのウィンドウ（`osbook_day10b`・GUIウィンドウシステムの解剖・クライアント領域と非クライアント装飾の分離・左上平行光源モデルと3Dベベル立体枠の幾何光学数理・閉じるボタン16×14ドット絵パレット展開アルゴリズム・レイヤ登録とZオーダー繰り上がり・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.2_Drawing_First_GUI_Window.ipynb) |
| [`10.3_High_Speed_Counter_Flicker_Problem.ipynb`](10/10.3_High_Speed_Counter_Flicker_Problem.ipynb) | 10.3 高速カウンタ（`osbook_day10c`・動的描画ストレステスト・ウィンドウ160×52リファクタリング・10桁ゼロ埋め書式化とFillRectangle消去数理・ペインターズ則直接上書きと60Hz垂直走査線の競合・画面フリッカーとティアリングの物理メカニズム・全画面再描画3.14MB vs 差分5.12KBの614倍帯域浪費・CPU 100%ビジーループ解剖・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.3_High_Speed_Counter_Flicker_Problem.ipynb) |
| [`10.4_Eliminating_Flicker_with_Partial_Draw.ipynb`](10/10.4_Eliminating_Flicker_with_Partial_Draw.ipynb) | 10.4 チラチラ解消（`osbook_day10d`・レイヤ限定再描画 `LayerManager::Draw(id)`・背景およびコンソール描画スキップ・描画負荷126倍削減・FrameBuffer::Copy 3重矩形交差数理・走査線一括memcpy・レイヤ移動 Move の2段階描画カプセル化・文字フリッカー残存の限界解剖・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.4_Eliminating_Flicker_with_Partial_Draw.ipynb) |
| [`10.5_Double_Buffering_and_Shadow_Buffer.ipynb`](10/10.5_Double_Buffering_and_Shadow_Buffer.ipynb) | 10.5 バックバッファ（`osbook_day10e`・ダブルバッファリングと2段階オフスクリーンバッファ構造・`FrameBuffer::Config()` と `frame_buffer=nullptr` RAM自動確保・ストライドパディング吸収数理・`mutable FrameBuffer back_buffer_`・`Draw(area)`/`Draw(id)` オフスクリーン合成と原子的VRAM転送・マウス重なり/Move過渡フリッカー完全根絶・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.5_Double_Buffering_and_Shadow_Buffer.ipynb) |
| [`10.6_Dragging_Windows_with_Mouse.ipynb`](10/10.6_Dragging_Windows_with_Mouse.ipynb) | 10.6 ウィンドウのドラッグ移動（`osbook_day10f`・USB HID Boot Protocol 3バイトマウスレポート `buttons` 抽出と `ObserverType` 拡張・`LayerManager::FindLayerByPosition` 逆順Zオーダー走査と `exclude_id`/半開区間矩形判定・`MouseObserver` 4状態エッジ検出FSMと画面端クランプ `posdiff` 同期数理・`MoveRelative` 追従移動・背景ドラッグバグ解剖・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.6_Dragging_Windows_with_Mouse.ipynb) |
| [`10.7_Draggable_Layer_Flags.ipynb`](10/10.7_Draggable_Layer_Flags.ipynb) | 10.7 ウィンドウだけドラッグ移動（`osbook_day10g`・背景ドラッグバグ根治・`Layer::draggable_{false}` ホワイトリスト既定値と NSDMI 均一初期化・Fluent Interface `SetDraggable(bool)`/`IsDraggable()`・`MouseObserver` 短絡評価ガード `if (layer && layer->IsDraggable())`・単一責任の原則 (SRP) 遮蔽 vs Click-Through 貫通バグ解析・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10.7_Draggable_Layer_Flags.ipynb) |
| [`10_Exercises.ipynb`](10/10_Exercises.ipynb) | 第10章 演習問題（GUIウィンドウ総合演習・境界クランプ・3Dベベル・帯域浪費・3重交差・BackBuffer・ドラッグFSM/SRP・C++20単体検証・10問自己採点テスト・7軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/10/10_Exercises.ipynb) |

### 第11章 タイマとACPI (`11/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`11.1_Kernel_Modularization.ipynb`](11/11.1_Kernel_Modularization.ipynb) | 11.1 ソースコード整理（`osbook_day11a`・`main.cpp` 375→126行解体と9大サブシステム `Initialize*()` 分離・無名名前空間内部リンケージとODR・`message.hpp`分離と`ArrayQueue`廃止→`std::deque<Message>(32)` fill-constructor 罠解剖・`Mouse` クラス化と `shared_ptr` ラムダ捕捉・13段階初期化依存 DAG 検証・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11.1_Kernel_Modularization.ipynb) |
| [`11.2_Local_APIC_Timer_Interrupts.ipynb`](11/11.2_Local_APIC_Timer_Interrupts.ipynb) | 11.2 タイマ割り込み（`osbook_day11b`・Local APIC MMIOレジスタ LVT Timer `0xFEE00320` (`0x00010020`→`0x00020041` Periodic/Unmasked) と DCR `0b1011` (`1:1`分周) 導出・`kCountMax` (`0xFFFFFFFF`) による4.295秒周期数理・`InterruptVector::kLAPICTimer=0x41` 優先度調停 (`0x41 > 0x40`)・IDT Interrupt Gate `0x8E00` 排他制御・EOI忘れデッドロック Fault Injection・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11.2_Local_APIC_Timer_Interrupts.ipynb) |
| [`11.3_Tick_Counter_and_Volatile_Keyword.ipynb`](11/11.3_Tick_Counter_and_Volatile_Keyword.ipynb) | 11.3 細かく時間を計る（`osbook_day11c`・`initial_count=0x1000000u` 256倍細粒度化 (16.777ms / 59.60Hz)・`TimerManager` と `new` 先行生成不変条件・`LAPICTimerOnInterrupt()` 直接更新・`cli/sti` + `%010lu` + `sti\n\thlt` Interrupt Shadow 省電力と Lost Wakeup 防止・コラム11.1 `volatile` 必要性と GCC `-std=c++20 -O2` 実アセンブリ比較・`-Wvolatile` と `std::atomic` 対比・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11.3_Tick_Counter_and_Volatile_Keyword.ipynb) |
| [`11.4_Priority_Queue_TimerManager.ipynb`](11/11.4_Priority_Queue_TimerManager.ipynb) | 11.4 複数のタイマとタイムアウト通知（`osbook_day11d`・`Timer`クラスと反転 `operator<` Min-Heap数理・番兵 `ULONG_MAX` による空チェック排除・`Message::kTimerTimeout` 24Bタグ付き共用体・`while(true)` 同刻全消化と Use-After-Pop 防止・再入/動的確保保護・`timeout+100` ゼロドリフト周期再登録・C++20/Python検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11.4_Priority_Queue_TimerManager.ipynb) |
| [`11.5_ACPI_Tables_and_RSDP_Validation.ipynb`](11/11.5_ACPI_Tables_and_RSDP_Validation.ipynb) | 11.5 ACPI PMタイマとRSDP（`osbook_day11e`・LAPIC周波数環境差と 3.579545 MHz ACPI PMタイマの必然性・UEFI `ConfigurationTable` での `gEfiAcpiTableGuid` 探索と `RDX` ABI橋渡し・36Bパック済み `RSDP` と40B末尾パディング罠・`SumBytes<T>`/`SumBytes<uint8_t>` 特殊化と20B/36B二重チェックサム・Fault Injection・C++20/ASan検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11.5_ACPI_Tables_and_RSDP_Validation.ipynb) |
| [`11_Exercises.ipynb`](11/11_Exercises.ipynb) | 第11章 演習問題（タイマとACPI総合演習・13段階DAGと`deque(32)`罠・LVT/DCR/EOIデッドロック・`sti;hlt`と`volatile`・Min-Heap番兵とゼロドリフト・3.579545MHz ACPI PMと36B `RSDP`チェックサム・C++20/ASan単体検証・10問自己採点テスト・5軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/11/11_Exercises.ipynb) |

### 第12章 キー入力 (`12/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`12.1_Locating_ACPI_FADT.ipynb`](12/12.1_Locating_ACPI_FADT.ipynb) | 12.1 FADTを探す（`osbook_day12a`・`RSDP→XSDT→FADT` 3段ポインタ連鎖・36B `DescriptionHeader` と `strncmp(...,4)`/`%.4s`/可変長チェックサム・`XSDT::Count()=(length-36)/8` と `&header+1` +36B 非整列(`36%8==4`)/UBSan対策 `std::memcpy`・歴史的署名 `"FACP"` 由来・276B `FADT` (`pm_tmr_blk` @ +76, `flags` Bit 8 `TMR_VAL_EXT` 24bit vs 32bit, `const FADT*`)・6大 Fault Injection・C++20/ASan/UBSan検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.1_Locating_ACPI_FADT.ipynb) |
| [`12.2_Calibrating_LAPIC_Timer_with_ACPI_PM.ipynb`](12/12.2_Calibrating_LAPIC_Timer_with_ACPI_PM.ipynb) | 12.2 ACPI PMタイマを使う（`osbook_day12b`・NTSC由来 `kPMTimerFreq=3579545` Hz と `IoIn32(pm_tmr_blk)` PMIO・`WaitMilliseconds()` 型昇格と 24bit(`4.687s`)/32bit(`1200s`) 2段階ラップアラウンド待機・`end &= 0x00ffffffu` と `if(end<start)` 欠落バグ検証・`InitializeLAPICTimer()` 100ms ワンショット較正と `static_cast<unsigned long>(elapsed)*10`・24MHz〜1GHz 41.7倍ズレの `100 Hz` (`10ms/tick`) 完全正規化・C++20/ASan/UBSan検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.2_Calibrating_LAPIC_Timer_with_ACPI_PM.ipynb) |
| [`12.3_USB_HID_Keyboard_Driver.ipynb`](12/12.3_USB_HID_Keyboard_Driver.ipynb) | 12.3 USBキーボードドライバ（`osbook_day12c`・USB HID Boot Protocol (`Class=3,Sub=1,Proto=1`) `SET_PROTOCOL(0)` と 8B 入力レポート 6KRO・`HIDKeyboardDriver::OnDataReceived()` スロットシフト耐性エッジ検出と `prev_buf.begin()` Byte 0 誤爆落とし穴・`keycode_map[256]` 71キー変換と `0x29`/`0x2A→0x08` 挙動・`Message::kKeyPush` 24B共用体不変性・`InitializeKeyboard(*main_queue)` 非同期初期化順序不変条件・C++20/ASan/UBSan検証） | [![Open In Colab](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.3_USB_HID_Keyboard_Driver.ipynb) |
| [`12.4_Handling_Modifier_Keys_Shift_Ctrl.ipynb`](12/12.4_Handling_Modifier_Keys_Shift_Ctrl.ipynb) | 12.4 モディファイアキー（`osbook_day12d`・4ファイル差分 `+51/-9`・`HIDKeyboardDriver::ObserverType` `(modifier, keycode)` 拡張と `SubscribeKeyPush(ObserverType)` 統一・`prev_buf.begin()+2` 修正による `RShift+'3'('#')`/`LAlt+'a'`/`LGUI+'e'`/`RCtrl+'m'` 衝突根治・Byte 0 8ビットマスク `kLControlBitMask`〜`kRGUIBitMask` と Shift 判定 `(modifier & 0x22) != 0`・`keycode_map_shifted[256]` 48キー変化と23キー不変・`Message::arg.keyboard.modifier` 24B不変拡張と `main.cpp` 無修正互換・C++20/ASan/UBSan検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.4_Handling_Modifier_Keys_Shift_Ctrl.ipynb) |
| [`12.5_Drawing_Interactive_Textbox.ipynb`](12/12.5_Drawing_Interactive_Textbox.ipynb) | 12.5 テキストボックス（`osbook_day12e`・7ファイル差分 `+80/-29` 実コード `+68/-11`・`constexpr PixelColor ToColor(uint32_t)` の `graphics.hpp` 昇格と ODR 回避・`DrawTextbox()` 凹み 3D ベベル `0x848484`/`0xc6c6c6`/`0xffffff` と `{0,size.y}`/`{size.x,0}` 1px 境界幾何・`InitializeTextWindow()` `160×52` `"Text Box Test"` @ `(350,200)` 左右3px対称配置・`InputTextWindow(char)` `max_chars=18` 飽和/`'\b'` `0xffffff` 消去/`c>=' '` 制御文字ガード・`1ceef4e` 仮配列削除と `Draw(text_window_layer_id)` 部分再描画・C++20/ASan/UBSan検証） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.5_Drawing_Interactive_Textbox.ipynb) |
| [`12.6_Blinking_Text_Cursor_with_Timer.ipynb`](12/12.6_Blinking_Text_Cursor_with_Timer.ipynb) | 12.6 カーソル（`osbook_day12f`・3コミット `cb8a4b2`/`7c1d20c`/`d4cc19f`・3ファイル差分 `+36/-13` 実コード `+28/-1`・`DrawTextCursor(bool)` `{8+8*i,29}` `{7,15}` 非XOR黒/白描画と `y=29` 1pxはみ出し残像防止・`max_chars=(W-16)/8-1=17` 境界と `18` 枠破壊Fault・0.5秒周期 `kTextboxCursorTimer=1`/`kTimer05Sec=50` ゼロドリフト再登録 (`timeout+50`)・`textbox_cursor_visible` 非同期状態の無害性・`cli`/`sti` による `TimerManager::AddTimer` 競合保護） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12.6_Blinking_Text_Cursor_with_Timer.ipynb) |
| [`12_Exercises.ipynb`](12/12_Exercises.ipynb) | 第12章 演習問題（キー入力総合演習・36B `DescriptionHeader`/XSDT非整列+36B/276B `FADT` `'FACP'`・3.579545MHz PMタイマ24/32bitラップ待機と100Hz正規化・USB HID 8B 6KROと71キー写像・`prev_buf.begin()+2` 衝突4件根治と48キー変化・凹み3Dベベル `DrawTextbox` と `InputTextWindow` FSM・`DrawTextCursor` `{8+8*i,29}`/`max_chars=17`/0.5sゼロドリフト/`cli`/`sti`・E2E統合・C++20/ASan/UBSan検証・12問自己採点テスト・6軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/12/12_Exercises.ipynb) |

### 第13章 マルチタスク(1) (`13/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`13.1_Multitasking_and_CPU_Context.ipynb`](13/13.1_Multitasking_and_CPU_Context.ipynb) | 13.1 マルチタスクとコンテキスト（`osbook_day12f` 単一イベントループ HoL ブロッキング数理・並行 vs 並列・時分割多重 $\eta$/$L_{\max}$ トレードオフ・協調的 vs プリエンプティブ・`TaskContext` 704B/`0x2C0`/`alignas(16)`/`FXSAVE` 512B/`MXCSR=0x1F80`/`RFLAGS=0x0202`・独立スタックと5状態遷移 FSM・5大 Fault Injection・300 DPI 図版3枚・C++20 検証コード） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13.1_Multitasking_and_CPU_Context.ipynb) |
| [`13.2_Manual_Context_Switch_and_Stack_Alignment.ipynb`](13/13.2_Manual_Context_Switch_and_Stack_Alignment.ipynb) | 13.2 コンテキストの切り替えに挑戦（`osbook_day13a`・全9コミット進化・3ファイル差分 `+161/-11`・`GetCR3`/`SwitchContext` 退避復帰と `o64 iret` 5ワードフレーム・`lea rax,[rsp+8]`・`rdi` 最終復元・`mov ax,cs` 上位48bit残骸・`alignas(16)` vs 64B & `MXCSR=0x1F80`・コラム 13.1 `RSP % 16 == 8` & `movaps` `#GP(0)` 回避・協調的ピンポン停止・C++20/ASan/UBSan/CMake/ctest 検証・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13.2_Manual_Context_Switch_and_Stack_Alignment.ipynb) |
| [`13.3_Preemptive_Multitasking_with_Timer.ipynb`](13/13.3_Preemptive_Multitasking_with_Timer.ipynb) | 13.3 コンテキストスイッチの自動化（`osbook_day13b`・全4コミット・8ファイル差分 `+100/-35`・`task.hpp/.cpp` 分離・`rsi=42→43`・20ms 周期タイマ `kTaskTimerPeriod=2`/`INT32_MIN`・`Tick()` 同刻消化・`EOI` 先行移動と `ISR[0x41]` デッドロック防止・`RFLAGS.IF` 二段ライフサイクル・`sti;hlt` 復帰・6大 Fault Injection・C++20/ASan/UBSan/CMake/ctest 検証・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13.3_Preemptive_Multitasking_with_Timer.ipynb) |
| [`13.4_Verifying_Concurrent_Execution.ipynb`](13/13.4_Verifying_Concurrent_Execution.ipynb) | 13.4 マルチタスクの検証（`osbook_day13c`・`3744ab7` 1行差分 `kTimerFreq * 0.02→1.0` と `6bf6757` Revert 理由・最大遅延 `20ms→1000ms`・`Hello Window` `+101` tick 階段ジャンプ・`0.5s` カーソル二重反転エイリアシング・実ウィンドウ `40px` ギャップ / `dx≥41px` 重複・共有 `mutable back_buffer_` ティアリングと 3 方式比較・共有リソース 6 点監査・非原子的 RMW ロストアップデート・`sti` 忘れ永久フリーズ・C++20/ASan/UBSan/CMake/ctest 検証・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13.4_Verifying_Concurrent_Execution.ipynb) |
| [`13.5_Implementing_Task_and_TaskManager.ipynb`](13/13.5_Implementing_Task_and_TaskManager.ipynb) | 13.5 タスクを増やす（`osbook_day13d`・全4コミット・5ファイル差分 `+110/-48`・`kTaskTimerPeriod` `1.0s→0.02s` Revert・`Task`/`TaskManager`・`std::vector<std::unique_ptr<Task>>` アドレス安定性 vs `vector<Task>` 4回再確保/15ステップ無効化・Task #1 遅延キャプチャ・Fluent Interface・同一 `TaskIdle` (`0xdeadbeef`/`0xcafebabe`)・$N=4$ 80ms ラウンドロビン / HLT 50%・5大落とし穴 (`#include <memory>` 欠落 GCC 13 実エラー・4KiB スタック +84B 超過・`SwitchContext` 後更新 3/4 破壊・境界外 UB・`sti` 後再確保)・C++20/ASan/UBSan/`-Werror`/CMake/ctest・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13.5_Implementing_Task_and_TaskManager.ipynb) |
| [`13_Exercises.ipynb`](13/13_Exercises.ipynb) | 第13章 演習問題（マルチタスク(1) 総合演習・`TaskContext` 704B/`MXCSR=0x1F80`/時分割効率99.975%/5状態FSM・`SwitchContext`/`o64 iret`/上位48bit残骸/コラム13.1 `RSP%16==8`・20msタイマ/`INT32_MIN`/`tick=50`同刻消化/先行EOI・`day13c` `1.0s`エイリアシング/40px幾何/`back_buffer_`3方式/RMW競合・`Task`/`TaskManager`/`unique_ptr`安定性/`N=4` HLT 50%/5大落とし穴・E2E進化・C++20検証・10問自己採点テスト・5軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/13/13_Exercises.ipynb) |

### 第14章 マルチタスク(2) (`14/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`14.1_Task_Sleep_and_Run_Queue.ipynb`](14/14.1_Task_Sleep_and_Run_Queue.ipynb) | 14.1 スリープしてみる（`osbook_day14a`・全5コミット・4ファイル差分 `+108/-33`・`tasks_` 所有プールと `running_` `deque` 分離・`Error::kNoSuchTask`・`SwitchTask(bool current_sleep)`・`Sleep` 3分岐/`Wakeup` 冪等性・`e790ec9` 先頭スリープ・ダブルポップバグ vs `4a22c5f` 修正・`fae3c5d` `taskb_id` 動的取得・周期 80ms→60ms / TaskB 25%→0% / HLT 50%→66.7%・6大落とし穴・C++20/GCC 15.2 `-Werror`/CMake/`ctest`・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14.1_Task_Sleep_and_Run_Queue.ipynb) |
| [`14.2_Per_Task_Event_Queue_and_Wakeup.ipynb`](14/14.2_Per_Task_Event_Queue_and_Wakeup.ipynb) | 14.2 イベントが来たら起床する（`osbook_day14b`・全6コミット・9ファイル差分 `+93/-62`・`main_queue = deque(32)` 廃止（偽通知 `32→0`）と `Task::msgs_{}`・`SendMessage`/`ReceiveMessage` (`std::optional<Message>`)・`CurrentTask()`・3通知元 `SendMessage(1,...)` 統一・`cli`〜`Sleep()`〜復帰後 `sti` による Lost Wakeup 防止と `hlt` 不要化・初期化順序 4コミット進化 (`f43c13b`/`69c48c9`)・500ms 25スロット比較（Main `7→0`/TaskB `6→9`/HLT `12→16`）・6大落とし穴・C++20/GCC 15.2 `-Werror`/CMake/`ctest`・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14.2_Per_Task_Event_Queue_and_Wakeup.ipynb) |
| [`14.3_Benchmarking_Task_Sleep_Efficiency.ipynb`](14/14.3_Benchmarking_Task_Sleep_Efficiency.ipynb) | 14.3 性能測定（新規タグなし・`osbook_day13d` vs `osbook_day14b` 比較・$S_{\text{13d}}=1/(2+N_{\text{idle}})$ vs $S_{\text{14b}}=1/(1+N_{\text{idle}})$・`0 Hz` 理論 `4/3=1.333×` / `2 Hz` カーソル込 `160/125=1.280×` / 14.4-14.5 優先度上限 `3.840×`・4指標分離（枠% vs HW稼働% vs 有効仕事 vs 起床レイテンシ `40〜60 ms`）・`Main` 再描画転送量 `208.00→0.67 MB` (`312.5×` 削減)・ポアソン到着率臨界 `14.38 Hz`・`Draw(160×52)` `66,560 B` コスト分解・6大落とし穴 M1〜M6（100ms 40% vs 10s 0.40%・`printk` 30.8倍・`int32` 0.60h）・C++20/GCC 15.2 マイクロベンチマーク実測・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14.3_Benchmarking_Task_Sleep_Efficiency.ipynb) |
| [`14.4_Multi_Level_Priority_Scheduling.ipynb`](14/14.4_Multi_Level_Priority_Scheduling.ipynb) | 14.4 タスクに優先度を付ける（`osbook_day14c`・全5コミット・5ファイル差分 `+122/-41`・`main.cpp` 無変更で `Main=lv3`/`TaskB,Idle=lv1`・4段 `running_` 配列と `current_level_`/`level_changed_`・定常 $\mathcal{O}(1)$/再探索 $\mathcal{O}(L)$・C++17 `Erase()` (`b859136`)・`Sleep()` 冪等化と `ChangeLevelRunning()` 自己降格 `push_front`・`3b5d0c8` 実バグ2件と6大落とし穴 P1〜P6・起床遅延 `40〜60→0〜20 ms`（平均 `10 ms`）・`TaskB` `32%` vs `14.5` 予告 `96%` (`3.00×`/`3.84×`)・餓死実証・C++20/GCC 15.2 `-Werror`/CMake/`ctest`・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14.4_Multi_Level_Priority_Scheduling.ipynb) |
| [`14.5_Idle_Task_with_HLT.ipynb`](14/14.5_Idle_Task_with_HLT.ipynb) | 14.5 アイドルタスク（`osbook_day14d`・commit `67b7722`・3ファイル生差分 `+14/-21`/純機能 `+10/-7`・無名名前空間 `TaskIdle` 移設と `printk` 削除・`TaskManager()` 内 `level 0` 番兵常駐登録（`nullptr`/`kDefaultLevel=1` 回避）・`TaskID` 採番シフト `Main=1`/`Idle=2`/`TaskB=3` と `fae3c5d` 伏線回収・704B `TaskContext` (`IF=1`/`RSP%16==8`)・`TaskB` 稼働 `96%` (`3.00×`/`3.84×`) vs `'s'` 睡眠 `HLT` `96%`（非 HLT 稼働 `4%`）・動的 `'s'→HLT→'w'`・100Hz 周期ティック起床（`1,000` vs `20`）・6大落とし穴 I1〜I6・C++20/GCC 15.2 `-Werror`/CMake/`ctest`・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14.5_Idle_Task_with_HLT.ipynb) |
| [`14_Exercises.ipynb`](14/14_Exercises.ipynb) | 第14章 演習問題（14.1〜14.5 `osbook_day14a`〜`14d` 総合演習：ランキュー分離/`kNoSuchTask(22)`/ダブルポップ修正、偽32件解消/`cli`/`sti` Lost Wakeup防止、$S_{\text{13d}}$ vs $S_{\text{14b}}$・`1.333×`/`1.280×`/`3.840×`・転送量 `312.5×` 削減・M1〜M6、4段優先度キュー・`3b5d0c8` バグ2件・遅延 `40〜60→0〜20 ms`・餓死実証、`level 0` Idle番兵・IDシフト `1/2/3`・`96%` 稼働/`96%` HLT・50×起床差・I1〜I6、E2E進化比較、C++20検証コード（`src/ch14/os_chapter14_exercises.cpp`）、300 DPI 図版2枚、10問自己採点テスト(100%)・5軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/14/14_Exercises.ipynb) |

### 第15章 ターミナル (`15/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`15.1_Delegating_Window_Draw_to_Main_Task.ipynb`](15/15.1_Delegating_Window_Draw_to_Main_Task.ipynb) | 15.1 ウィンドウ描画はメインスレッドで（`osbook_day15a`・2コミット `2ac44ab`/`a0615ac`・機能差分4ファイル `+75/-1`・`Message` LP64 `24B→32B`（`src_task@8`/`arg.layer=16B` 共用体拡大ゼロ）・`ProcessLayerMessage`（`Move`/`MoveRelative`/`Draw`）・`kLayer`→`kLayerFinish` 同期ハンドシェイクによる `back_buffer_` 競合 `40→0` 根治（`2 ctx_sw/frame`）・6大落とし穴 L1〜L6（`TaskB` 内側 `sti` 漏れ `IF=0` リーク `9/10` 等）・C++20/GCC 13.3 `-Werror`/ASan/UBSan/CMake/`ctest`・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/15/15.1_Delegating_Window_Draw_to_Main_Task.ipynb) |
| [`15.2_Active_Window_Focus_Management.ipynb`](15/15.2_Active_Window_Focus_Management.ipynb) | 15.2 アクティブウィンドウ（`osbook_day15b`・含 コラム15.1・全12コミット・生差分8ファイル `+241/-59`/機能差分7ファイル `+213/-47`・`Window` 仮想デストラクタ/`Activate()`/`Deactivate()`・`ToplevelWindow`（`InnerAreaWriter`/`InnerSize()=(152,24)`/`max_chars=17`）・`DrawWindowTitle`（`#000084`/`#848484`）・`ActiveLayer`（`GetHeight(mouse)-1` 昇格/背景 `Activate(0)`）・`kKeyPush` フォーカスルーティング・コラム15.1（`std::string` SSO 15B 境界・`newlib_support.c` 6スタブ＋`<sys/stat.h>`）・実バグ F1（`InitializeMouse` 前 `Activate`）＋6大落とし穴 F1〜F6・C++20 検証コード（`src/ch15/os_chapter15_active_window.cpp`）・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/15/15.2_Active_Window_Focus_Management.ipynb) |
| [`15.3_Creating_Terminal_Task_and_Window.ipynb`](15/15.3_Creating_Terminal_Task_and_Window.ipynb) | 15.3 ターミナルウィンドウ（`osbook_day15c`・3コミット `a4e7774`/`9cc6ac4`/`4724bbc`・9ファイル raw `+158/-42`・`Terminal` クラス（`60×15` 文字・`496×276`/`488×248`・カーソル `{4+8c,5+16r}` `7×15`）・`kMarginX=8`/`kMarginY=28`・共通 `DrawTextbox` 抽出 & `DrawTerminal` 1px 範囲外クリップ（`736 px`・`0xc6c6c6` 残骸）・`text_window` `{500,100}` 退避で4ウィンドウ重なり0・`TaskTerminal` (ID 4, Lv 1) と `9cc6ac4` 直接描画→`4724bbc` `kLayer(Draw)` 委譲・6大落とし穴 T1〜T6（`IF=0` リーク/`kLayerFinish` 2回起床/シャドーイング/`>` は 16.1 実装注記）・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/15/15.3_Creating_Terminal_Task_and_Window.ipynb) |
| [`15.4_Partial_Area_Redraw_in_LayerMessage.ipynb`](15/15.4_Partial_Area_Redraw_in_LayerMessage.ipynb) | 15.4 描画の高速化（`osbook_day15d`・4コミット `b588db9`/`c13501c`/`cff2059`/`e48f900`・5ファイル net `+50/-9`・`LayerOperation::DrawArea`・`Message` LP64 `32B→40B`（`arg.layer=24B`/`deque` 512B チャンク `16→12`）・`constexpr MakeLayerMessage()`・`LayerManager::Draw(id, area)` センチネル `{-1,-1}` & `operator&` 交差クリッピング・`BlinkCursor()` `b588db9` `y=4` 残像バグ（7 px）→ `e48f900` `y=5` 修正（0 px）・**`1,303.77×` 削減（99.923%・60s `250.7 MiB → 196.9 KiB`）**・6大落とし穴 D1〜D6・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/15/15.4_Partial_Area_Redraw_in_LayerMessage.ipynb) |
| [`15_Exercises.ipynb`](15/15_Exercises.ipynb) | 第15章 演習問題（15.1〜15.4 + コラム15.1 `osbook_day15a`〜`15d` 総合演習：LP64 `Message` `24→32→40B`・`deque` `21/16/12`、`kLayer`/`kLayerFinish` 競合 `40→0/40`・`L1`〜`L6`、`ToplevelWindow`/`InnerAreaWriter`/`ActiveLayer`・実バグ `F1`・SSO 15B境界・Newlib 6スタブ (`EBADF/-1`)、`MikanTerm` `496×276`/`488×248`・1px クリップ `736 px`・`4724bbc` `T1`/`T2`、`DrawArea` `b588db9→e48f900` (`7→0 px`)・**`1,303.77×` 削減**、E2E 比較、C++20/ASan/UBSan/CMake/`ctest`（警告ゼロ・5/5 パス）、300 DPI 図版2枚、10問自己採点テスト(100%)・5軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/15/15_Exercises.ipynb) |

### 第16章 コマンド (`16/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`16.1_Routing_Key_Events_to_Active_Window.ipynb`](16/16.1_Routing_Key_Events_to_Active_Window.ipynb) | 16.1 ターミナルでキー入力（`osbook_day16a`・全8コミット `a2576e3`〜`f894326`・8ファイル net `+113/-38`・`layer_task_map` (`std::map<unsigned int, uint64_t>*`) フォーカス別キー配送・`CalcCursorPos()` (`y=5→4` 統一)・`InputKey()`/`Scroll1()` (`{{8,44},{480,224}}→{8,28}`)・`DrawArea(16×16=256 px, 534.75×)` 高速化・実バグ修正（`b79354a→2d6e7fc` 61→128B / `6e3c92a→f894326` 末尾LF廃止）・6大落とし穴 `K1`〜`K6`・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5 警告ゼロ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.1_Routing_Key_Events_to_Active_Window.ipynb) |
| [`16.2_Command_Line_Parsing_and_Echo.ipynb`](16/16.2_Command_Line_Parsing_and_Echo.ipynb) | 16.2 `echo` コマンド（`osbook_day16b`・全7コミット `57f770f`〜`1c63f62`・4ファイル net `+67/-21` / raw `+72/-26`・`strchr(&linebuf_[0], ' ')` in-place コマンドライン分割（ヒープ割当ゼロ）・`ExecuteLine()` 4分岐（`echo` / 引数なし `echo` / 空行抑止 `342393c` / `no such command` `c166c93`）・`Terminal::Print()` & プロンプト `">"`（入力上限58文字）・実バグ修正（`c166c93→1c63f62` 引数なし `echo` NULL 逆参照 `E1`）・6大落とし穴 `E1`〜`E6`（`cursor_visible_` 不整合/空白境界/60文字+`'\n'`二重改行/BSで`'>'`消去/`DrawCursor`10回・`121,024 px`）・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5 警告ゼロ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.2_Command_Line_Parsing_and_Echo.ipynb) |
| [`16.3_Implementing_Clear_Command.ipynb`](16/16.3_Implementing_Clear_Command.ipynb) | 16.3 `clear` コマンド（`osbook_day16c`・全2コミット `8f31848`〜`240c745`・`kernel/terminal.cpp` 1ファイル net `+6/-8` (`197→195`行)・`InnerWriter()` 座標変換と `InnerSize (488×248 = 121,024 px)` 厳密4分割（`115,200 + 4,356 + 735 + 733`）・`cursor_.x = 0` 暗黙依存・6大落とし穴 `C1`〜`C6`（特に `C5 Writer()` 混同による `8,160 / 126 / 12,384 px` 破壊幾何・`C4 cursor_visible_` 位相・`C6 strcmp` 線形コスト）・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5 警告ゼロ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.3_Implementing_Clear_Command.ipynb) |
| [`16.4_Implementing_lspci_Command.ipynb`](16/16.4_Implementing_lspci_Command.ipynb) | 16.4 `lspci` コマンド（`osbook_day16d`・全2コミット `ab7ee99`〜`c68deff`・`kernel/terminal.cpp` 1ファイル net `+13/-2` (`195→206`行)・`pci::MakeAddress()` 32-bit 符号化と `0x0cf8`/`0x0cfc` 実時間 `ReadVendorId()`・`pci::Device` (7 B, `alignof=1`, `vendor_id` 未保持)/`devices[32]` (224 B)・書式比較（33文字/34B vs 41文字/42B・最悪43文字/44B/64B）・6大落とし穴 `P1`〜`P6`（非原子 I/O 競合と `IF=0` リーク/`sprintf` 境界/`<cstdio>` 欠落/3引数呼出/`InitializePCI()` `%08x` LE 逆転 `0x0030030c`/60×15 表示上限14台・32台上限・`2N` 描画）・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5 警告ゼロ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.4_Implementing_lspci_Command.ipynb) |
| [`16.5_Command_History_with_Up_Down_Keys.ipynb`](16/16.5_Command_History_with_Up_Down_Keys.ipynb) | 16.5 コマンド履歴（`osbook_day16e`・全3コミット `cfdeb11`/`1dfc4f3`/`ab695ed`・2ファイル net `+51/-2` (`terminal.hpp` `42→48`行 / `terminal.cpp` `206→249`行)・`std::deque<std::array<char,128>>` (`resize(8)` = `1,024 B`, $\mathcal{O}(1)$)・HID `0x52`(Up→`+1`)/`0x51`(Down→`-1`)・`draw_area={{16,28+16y},{472,16}}` (`7,552 px`, `Enter` 比 `1/16.03`, `'>'` 保護)・実バグ `H1`（`1dfc4f3` 先行ゼロ代入 → `ab695ed` 1行移動修正）・6大落とし穴 `H1`〜`H6`・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5 警告ゼロ） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.5_Command_History_with_Up_Down_Keys.ipynb) |
| [`16.6_Power_Saving_when_Inactive.ipynb`](16/16.6_Power_Saving_when_Inactive.ipynb) | 16.6 省電力化（`osbook_day16f`・全2コミット `87a4bad`/`68e88c0`・3ファイル net `+0/-75` (`main.cpp` `300→235` / `terminal.cpp` `249→241` / `terminal.hpp` `48→46`)・`TaskB`/`task_b_window` 完全削除（`S1` 実差分明記）・`TaskTerminal` ID シフト `4→3`（`S4`）・60s シミュレーションで HLT `0.00%→98.00%`・再描画画素数 `33.86×` 削減（発展案 `bonus` さらに `5.88×`）・6大監査項目 `S1`〜`S6`・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16.6_Power_Saving_when_Inactive.ipynb) |
| [`16_Exercises.ipynb`](16/16_Exercises.ipynb) | 第16章 演習問題（16.1〜16.6 `osbook_day16a`〜`16f` 全24コミット・36監査項目総合演習：`layer_task_map`/128B修正/`256 px (534.75×)`、`strchr` in-place分割/`E1` NULLガード、`InnerWriter()` 4分割/`C5` 破壊幾何、`MakeAddress`/LE `0x0030030c`/64B余裕20B/非原子競合、`deque` `1,024 B`/HID `0x52`/`0x51`/`7,552 px`/`H1`修正、`16.6` `TaskB`削除(`-75`行,`S1`)/IDシフト`4→3`/HLT `98%`/`33.86×`削減・C++20/ASan/UBSan/CMake/`ctest`（警告ゼロ・7/7）・300 DPI 図版2枚・12問自己採点テスト(100%)・6軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/16/16_Exercises.ipynb) |

### 第17章 ファイルシステム (`17/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`17.1_Introduction_to_File_Systems_and_FAT.ipynb`](17/17.1_Introduction_to_File_Systems_and_FAT.ipynb) | 17.1 ファイルとファイルシステム（`ExitBootServices()` 後の必要性・5層抽象化・セクタ/クラスタ/スラック領域数理 `100 B×1,000` @32 KiB=`32.77 MB`・`cluster>=2` 変換式・FAT12/16/32 `fatgen103` 比較・FAT12 12bitパック往復・FAT32 28bitマスク `& 0x0FFFFFFF`/EOC `>= 0x0FFFFFF8`/循環検知・6大落とし穴 `F1`〜`F6`・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17.1_Introduction_to_File_Systems_and_FAT.ipynb) |
| [`17.2_FAT_BIOS_Parameter_Block_BPB.ipynb`](17/17.2_FAT_BIOS_Parameter_Block_BPB.ipynb) | 17.2 BIOSパラメータブロック（90 B `fat::BPB` 全27フィールド完全解析・`__attribute__((packed))` 欠落 6 B パディング崩壊 `90→96 B`・非整列4箇所 `std::memcpy`/`ReadLe16`/`ReadLe32` 回避・実機 `mkfs.fat -s 2 -f 2 -R 32 -F 32` 復号と LE 検証・FAT12/16 vs FAT32 EBPB 分岐・`ext_flags`/`FSInfo`/署名検証・`fatgen103` 領域境界 `FAT1=0x4000`/`FAT2=0xCA800`/`FirstDataSector=3,208 (0x191000)`/`CountOfClusters=203,196`・`-s 2` vs `-s 8` 比較・FAT16 固定ルートディレクトリと 64 bit オフセット・6大落とし穴 `B1`〜`B6`・C++20/ASan/UBSan/CMake/`ctest` 2/2 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17.2_FAT_BIOS_Parameter_Block_BPB.ipynb) |
| [`17.3_FAT_Directory_Entry_Structure.ipynb`](17/17.3_FAT_Directory_Entry_Structure.ipynb) | 17.3 ディレクトリエントリ（32 B `fat::DirectoryEntry` 全12フィールド・`Attribute` 8bit & `kLongName=0x0F`・17.2 `BPB` 整列対比 `alignof 1→4`・8.3 SFN `ReadName()` & `0x00`/`0xE5`/`0x05`/`0x20`・VFAT LFN 32 B 逆順 & チェックサム `0x1B`・DOS 16 bit 日時 & `create_time_tenth`・`FirstCluster()` UB回避・クラスタ `#2` 走査と `day17b ls` 再現・6大落とし穴 `D1`〜`D6`・C++20/ASan/UBSan/CMake/`ctest` 3/3 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17.3_FAT_Directory_Entry_Structure.ipynb) |
| [`17.4_Loading_FAT_Volume_into_Memory.ipynb`](17/17.4_Loading_FAT_Volume_into_Memory.ipynb) | 17.4 ボリュームを読み出す（`osbook_day17a`・2コミット `85f34e7`/`5b6c38c` `+147/-22`・UEFI 2段 `OpenProtocol` `LoadedImage→DeviceHandle→BlockIo`・2経路読込 `\fat_disk` vs `ReadBlocks(LBA=0)`・コラム17.1 `16 MiB` 上限検算 `14,780/203,196`=`7.274%` & FAT32最小 `32.0 MiB`・第4引数 `RCX` 透過転送・`IsAvailable(kEfiLoaderData)==false` 保護・先頭 256 B `16×16` ヘキサダンプ・6大落とし穴 `V1`〜`V6`・C++20/ASan/UBSan/CMake/`ctest` 4/4 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17.4_Loading_FAT_Volume_into_Memory.ipynb) |
| [`17.5_Implementing_ls_Command.ipynb`](17/17.5_Implementing_ls_Command.ipynb) | 17.5 lsコマンド（`osbook_day17b`・3コミット `c48f58f`/`befe970`/`58face1` `+179/-34`・`kernel/fat.hpp` 104行/`fat.cpp` 42行新設・`GetClusterAddr()` 分離＋`template <class T> GetSectorByCluster`・`ReadName()` ADL 解決・クラスタ `#2` 32枠走査＆`MikanTerm` 60×15 再現・6大監査項目 `L1`〜`L6` (`cluster<2`/`kVolumeID`/単一クラスタ32枠制限/`signed char 0xE5`/`BPB`未検証/ADL・`<cstdio>`)・C++20/ASan/UBSan/CMake/`ctest` 5/5 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17.5_Implementing_ls_Command.ipynb) |
| [`17_Exercises.ipynb`](17/17_Exercises.ipynb) | 第17章 演習問題（17.1〜17.5 + コラム17.1 `osbook_day16f`→`day17a`〜`17b` 全5コミット・7ファイル `+292/-22`・30監査項目総合演習：スラック数理・`fatgen103`・FAT32 28bit EOC、90B `BPB` vs 96B 崩壊・領域境界・`203,196`クラスタ、32B `DirectoryEntry` (`align 1→4`)・LFN `0x0F`/`0x1B`・DOS日時、`day17a` 16 MiB上限 (`7.274%`)・`RCX`・`EfiLoaderData`保護、`day17b` `GetSectorByCluster<T>`・32枠制限 (`L3`)・`signed char 0xE5`罠 (`L4`)・C++20/ASan/UBSan/CMake/`ctest`（警告ゼロ・6/6）・300 DPI 図版2枚・10問自己採点テスト(100%)・5軸レーダーチャート） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/17/17_Exercises.ipynb) |

### 第18章 アプリケーション (`18/`)

| ノートブック | 内容 | Colab で開く |
|---|---|:---:|
| [`18.1_Traversing_FAT_Cluster_Chains.ipynb`](18/18.1_Traversing_FAT_Cluster_Chains.ipynb) | 18.1 ファイルアロケーションテーブル（`osbook_day18a`・3コミット `1e60d0b`/`6c0262f`/`6cdcc1b` 5ファイル `+131/-23`・`bytes_per_cluster`・`kEndOfClusterchain=0x0ffffffflu`・`NextCluster()`・複数クラスタ `FindFile()` `#2→#3`・`NameIsEqual()`・`cat` コマンド＆`Print(char)` 分離・`DrawCursor` `2,075×` 削減・6大監査項目 `C1`〜`C6`（28-bitマスク欠落/NULL逆参照/`s[64]` `48 B`境界/`toupper` UB・8.3エッジケース/`0x00`/`0xE5`/`0x0F`/循環未防御/`ls`単一枠継続）・C++20/ASan/UBSan/CMake/`ctest` 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/18/18.1_Traversing_FAT_Cluster_Chains.ipynb) |
| [`18.2_Loading_and_Executing_First_ELF_App.ipynb`](18/18.2_Loading_and_Executing_First_ELF_App.ipynb) | 18.2 初アプリ（`osbook_day18b`・5コミット `fd787fa`/`5fe9176`/`703790e`/`c47c6e3`/`ebac74a` 8ファイル `+69/-22`・`onlyhlt` 3 B PIC生バイナリ `F4 EB FD`（※ELFは18.3導入）・`Terminal::ExecuteFile()`・`sti_after_getmsg`（`IF=0` デッドロック vs `IF=1` 起床）・`paging.cpp` `0x083` W^X/NX 違反・`build.sh`・6大監査項目 `A1`〜`A6`・C++20/ASan/UBSan/CMake/`ctest` 2/2 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/18/18.2_Loading_and_Executing_First_ELF_App.ipynb) |
| [`18.3_RPN_Calculator_App_in_Cpp.ipynb`](18/18.3_RPN_Calculator_App_in_Cpp.ipynb) | 18.3 C++で計算機（`osbook_day18c`・3コミット `3a83b01`/`44746cd`/`85ddd34` 5ファイル `+132/-12`・`apps/rpn/`（freestanding C++17 RPN 計算機・`--image-base 0`）・`MakeArgVector()`（`linebuf_` インプレース分割・System V ABI）・`Elf64_Ehdr` 判定＆`onlyhlt` 後方互換・6大監査項目 `R1`〜`R6`（NULL 参照/`isspace` UB/`.bss` 未確保/`\x7fEL` 範囲外/`PT_LOAD` 無視/`atol("-5")=-25`）・C++20/ASan/UBSan/CMake/`ctest` 3/3 警告ゼロ・300 DPI 図版3枚・`pytest` 5/5） | [![Open In Colab](https://colab.research.google.com/assets/colab-badge.svg)](https://colab.research.google.com/github/miyayudai/study-mikanos/blob/main/18/18.3_RPN_Calculator_App_in_Cpp.ipynb) |










---

## 💻 7. 共通ライブラリ利用例 (`common`)

`pip install -e .` により、MikanOS のハードウェア抽象化・メモリ管理・フレームバッファ描画を Python から直感的にシミュレートできます。

```python
from common import BitmapMemoryManager, FrameBufferSimulator, PageTableAddress

# 1. x86-64 4階層ページングの仮想アドレス分解 (例: アプリ配置空間 0xffff8000ffff0000)
addr_info = PageTableAddress.from_linear_address(0xFFFF_8000_FFFF_0000)
print(addr_info)
# -> PageTableAddress(pml4_index=256, pdp_index=3, pd_index=511, pt_index=496, offset=0)

# 2. ビットマップ物理メモリマネージャ (4KiB ページフレーム単位の First-Fit 割り当て)
mem_mgr = BitmapMemoryManager(num_frames=1024)
frame_id = mem_mgr.allocate(num_frames=4)
print(f"Allocated 4 frames starting at Frame #{frame_id} (Phys Addr: 0x{frame_id * 4096:x})")

# 3. UEFI GOP フレームバッファ描画シミュレーション
fb = FrameBufferSimulator(width=320, height=200)
fb.fill_rectangle(0, 0, 320, 172, (0, 78, 152))  # MikanOS デスクトップ背景色
fb.save_image("result/demo_desktop.png", title="MikanOS GOP FrameBuffer Simulation")
```

---

## 🛠️ 8. 技術スタック & 動作環境

- **推奨ホストOS**: Ubuntu 24.04 LTS / 22.04 LTS / 20.04 LTS (または Google Colab)
- **C++ コンパイラ**: GCC 13+ / Clang 14+ (`-std=c++20` / `-std=c++17`)
- **Python 環境**: Python 3.10+, NumPy, Matplotlib, Jupyter, `pytest`
- **ターゲットアーキテクチャ**: x86-64 (Intel 64), UEFI (EDK II), QEMU + OVMF

---

## 📜 9. ライセンス

本リポジトリの解説・シミュレーションコードは [MIT License](LICENSE) の下で公開されています。  
参照しているオリジナル MikanOS（[`uchan-nos/mikanos`](https://github.com/uchan-nos/mikanos)）は Apache License 2.0 の下で公開されています。

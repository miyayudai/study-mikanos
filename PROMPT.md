# ⏰ 定期タスク実行プロンプト (`study-mikanos`)

どの PC（Ubuntu / Windows WSL 等）からでもこの `PROMPT.md` を参照・登録して、`study-mikanos` の自律学習・実装・検証を 1 ユニットずつ安全に継続するためのポータブルな実行プロンプトです。

## 📌 メタ情報

| 項目 | 設定値 |
| :--- | :--- |
| **リポジトリ** | [`miyayudai/study-mikanos`](https://github.com/miyayudai/study-mikanos) |
| **推奨スケジュール** | `CRON_TZ=Asia/Tokyo 0 * * * *`（毎時 0 分・各 PC の Automations で ON/OFF 制御） |
| **推奨モデル** | `gemini-helium-xhigh` |
| **推奨実行環境 / 対応 PC** | C++20 コンパイラ（`g++` / `clang++`）・CMake・Python 3.10+・`pytest`・Jupyter（Linux / Windows WSL 等対応） |
| **使い方（手動）** | チャットで「`PROMPT.md` を読んで 1 ユニット実行して」と指示 |
| **使い方（定期タスク）** | 下記プロンプト本文を Antigravity Automations（`sidecar.json` 等）へそのまま登録 |

---

## 📋 定期タスク / 手動実行プロンプト本体

```text
カレント作業ディレクトリ（`study-mikanos` リポジトリルート）にて作業してください。

### 0. マルチPC同期＆規範読み込み
- 現在の作業ディレクトリが `study-mikanos` のルートであることを確認し、未コミット変更がない状態であれば `git pull --rebase origin main` を実行して他 PC の最新進捗を取り込んでください（未コミット変更がある場合は無理に pull/rebase せず、`git fetch origin` と状態確認を優先してください）。
- 以下の規範・台帳を読み込んでください：
  - `./AGENT.md`
  - `./TASK.md`
  - 隣接ディレクトリに `../agent-docs/` がある場合：`../agent-docs/AGENT.md` および `../agent-docs/studies/AGENT.md`（無い PC では `ai-hub-memory` MCP の `github_read_file` 等で `miyayudai/agent-docs` を参照してください）

以下の手順で【1ユニットだけ】厳格に実行してください：

### 1. Active Lock 確認と取得
- `TASK.md` の先頭の未着手（`- [ ]`）タスク（1つの節または章末演習）を1つだけ選び、作業開始前に `- [-]` へ更新して Active Lock を取得してください。
- すでに実行中（`- [-]`）のタスクがある場合は重複着手せず、その回復・完了確認のみを安全に行ってください。
- 「1章まるごと」の一括処理は内容の疎化を招くため厳禁です。

### 2. C++20 ホスト実装＆Python OS シミュレーション
- 公式リポジトリ（`uchan-nos/mikanos`）の対応タグ（`osbook_dayXX`）に準拠した OS コアロジックを `src/chXX/` にホスト検証可能な C++20（`g++ -std=c++20 -O2 -Wall -Wextra`、および `CMakeLists.txt` / `ctest`）として実装・検証してください。
- あわせて `common/` を用いたフレームバッファ描画・メモリ/ページング・タスクスケジューリング等の Python シミュレーションを実行し、高解像度図版（300 DPI）を `{ch}/result/fig{ch}_{sec}_*.png` へ生成してください。

### 3. 視覚検収（必須）
- 生成した `{ch}/result/*.png` 図版を必ず `read_file` で直接閲覧し、文字重なり・レイアウト崩れ・描画不備がないか検収してください。問題があれば修正して再生成・再検収してください。

### 4. Notebook と単体テスト
- `{ch}/{ch}.{sec}_*.ipynb`（または章末演習 Notebook）に、書籍や Intel SDM / UEFI Spec を開かずに理解できる完全自己完結の日本語理論解説・英語専門用語併記・ビットフィールド/アドレス計算導出・Mermaid/ASCII メモリ図解・Colab 自動セットアップセルを記載してください。
- `jupyter nbconvert --to notebook --execute --inplace`（または `python3 -m jupyter nbconvert` / `python -m jupyter nbconvert`）で全セルエラーゼロを確認し、`tests/` の `pytest`（および C++ 単体テスト）を全件パスさせてください。

### 5. 完了処理
- `README.md` の進捗・Colab リンクと `TASK.md`（`- [x]` ＆ Active Lock 解除）を更新してください。
- 不要な一時スクリプトを混入させないよう対象ファイルを明示的に `git add`・`git commit` してください。
- `git remote -v` でリモート設定がある場合は、GitHub Issue（`[Study] Chapter X.Y: {タイトル}`）の `gh issue create` / `comment` / `close` および `git push origin main` を実行してください。
```

---

## ⚙️ Antigravity 定期タスク（Automation）登録リファレンス

各 PC で `~/.gemini/config/sidecars/study-mikanos/sidecar.json`（Windows では `%USERPROFILE%\.gemini\config\sidecars\study-mikanos\sidecar.json`）等へ登録する際のテンプレートです。`<REPO_ROOT>` をその PC のパスに置き換えてください。

```json
{
  "builtin": "schedule",
  "restart_policy": "always",
  "display_name": "study-mikanos",
  "description": "毎時0分 (Asia/Tokyo) に study-mikanos の TASK.md から未着手タスクを1ユニットずつ進め、C++20検証・Pythonシミュレーション・図版視覚検収・Notebook解説・pytest検証・Git記録を自律実行します。",
  "args": [
    "CRON_TZ=Asia/Tokyo 0 * * * *",
    "agentapi",
    "new-conversation",
    "--model=gemini-helium-xhigh",
    "--",
    "上記『定期タスク / 手動実行プロンプト本体』の全文"
  ],
  "agent_permissions": {
    "workspace_uris": [
      "file:///<REPO_ROOT>"
    ],
    "access_grants": [
      "read_file(<REPO_ROOT>)",
      "write_file(<REPO_ROOT>)",
      "command(g++)",
      "command(cmake)",
      "command(ctest)",
      "command(python3)",
      "command(pytest)",
      "command(jupyter nbconvert)",
      "command(jupyter-nbconvert)",
      "command(mkdir)",
      "command(git status)",
      "command(git checkout)",
      "command(git pull)",
      "command(git fetch)",
      "command(git add)",
      "command(git commit)",
      "command(git push)",
      "command(git diff)",
      "command(git log)",
      "command(git remote)",
      "command(gh issue create)",
      "command(gh issue comment)",
      "command(gh issue close)"
    ]
  }
}
```

---

## 💻 マルチ PC 運用メモ

- **ツールパス解決ヒント**:
  - **Ubuntu / Linux**: 標準の `g++`, `cmake`, `ctest`, `python3`, `pytest` をそのまま使用できます。
  - **Windows**: WSL2 (Ubuntu) 上での実行を推奨します。ネイティブ Windows の場合は `g++` / `cmake` と Python 仮想環境を `PATH` に通してください。
- **複数 PC 競合防止**:
  - 同時に複数 PC の定期タスクを ON にしないことを推奨します（切り替える前に `git push` を完了し、新 PC 側で `git pull` してから有効化）。
  - 一時生成物（`build/` や作業用スクリプト等）をコミットしないよう、対象ファイルを明示的に `git add` してください。
- **セキュリティ**:
  - API キー、トークン、パスワード等のシークレット情報は本ファイルやコミットに絶対に含めないでください。

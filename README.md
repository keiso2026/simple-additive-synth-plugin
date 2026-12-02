# Simple Additive Synth ― 倍音加算シンセサイザー

JUCE 8 で作った、サイン波の倍音（第1〜第8倍音）を足し合わせて音を作る加算合成シンセサイザーです。

## このプラグインについて

- **名前**: Simple Additive Synth（メーカー名: keiso、プラグインコード: SADS）
- **形式**: VST3 と AU（Audio Unit）の両方をビルドします（＋ Standalone）
- **動作環境**: macOS 10.13（High Sierra）以降（Intel Mac）／ macOS 11（Big Sur）以降（Apple Silicon Mac）。ユニバーサルバイナリです。最低バージョンはビルド設定で 10.13 に固定しています（`CMAKE_OSX_DEPLOYMENT_TARGET=10.13`）

## 加算合成の原理

```
H1〜H8 のサイン波（弾いた音の1〜8倍の周波数）
   ↑ レベルスライダー8本で倍音の配合を決める
   ↑ ADSRで「倍音の配合」が時間変化する
        → 全部足して出力
```

- 音色は「8本のレベル」と「その時間変化」で決まります
- ADSRを倍音ごとに8組持つと操作子が32個になってしまうため、**3アンカー方式**を採用しました。ADSRは **Low（H1用）／Mid（H4用）／High（H8用）** の3組だけで、間の倍音のエンベロープは近い2つのアンカーの出力値を混ぜて自動で作ります（H2＝Low 2/3＋Mid 1/3、H6＝Mid 1/2＋High 1/2 など）
- 実際の楽器音は「低い倍音は長く残り、高い倍音ほど早く減衰する／遅れて出る」という動きをするので、3アンカーでもベル系（Highが速く減衰）・ブラス系（Mid／Highが遅れて立ち上がる）・パッド系（Midがゆっくり膨らむ）が作れます

## パラメーター

全パラメーターとも DAW からオートメーションできます。

| パラメーター | 範囲 | 初期値 | 説明 |
|---|---|---|---|
| Harmonic 1〜8 Level | 0〜100% | H1のみ100% | 各倍音のレベル。合計でクリップしないよう内部で自動ノーマライズ |
| Low ADSR（H1） | A/D 0.001〜5秒、S 0〜100%、R 0.01〜5秒 | 0.005 / 0.30 / 80% / 0.50 | 基音のエンベロープ（実質の音量エンベロープ） |
| Mid ADSR（H4） | 同上 | 同上 | 中域倍音のエンベロープ |
| High ADSR（H8） | 同上 | 同上 | 高域倍音のエンベロープ |
| Vel Bright | 0〜100% | 0% | ベロシティで High アンカー（明るさ）の効きを変える量。100%で強く弾くほど高倍音がしっかり出る |
| Vel Vol | 0〜100% | 100% | ベロシティで音量を変える量。0%で音量固定 |
| Voice Mode | Poly（16音）/ Mono | Poly | Monoはラストノート優先・レガート対応 |
| Porta Time | 0〜1秒 | 0 | Mono時のポルタメント時間（0でOFF） |
| Porta Vel | 0〜100% | 0% | ベロシティでポルタメント時間を変える量（強く弾くと短く） |
| LFO Rate | 1〜10 Hz | 5 Hz | モジュレーションホイール（CC1）のビブラート速度。深さは最大±50セント |
| Master Vol | -24〜+12 dB | 0 dB | 最終音量 |
| Preset | Init / Organ / Flute / Bell / Bright Pad | Init | 切り替えたときだけレベル＋ADSR＋Vel Bright を一括設定（Master Vol等は変わりません） |

- ピッチベンドは±2半音で有効です
- PANICボタン／CC120・CC123で全音停止します
- 高い音では、サンプルレートの45%を超える倍音はエイリアシング防止のため自動でフェードアウトします
- エンベロープは自前のSimpleADSR（TrialSynth v1.1以降と同じ設計）で、発音中にパラメーターを変えても鳴りっぱなしになりません。再発音／ボイススティール時もクリックが出ないよう、エンベロープと位相を継続させます

## 波形プリセット（Shapeボタン）

レベルだけを一括設定します（ADSRは変わりません）。

| Shape | H1 | H2 | H3 | H4 | H5 | H6 | H7 | H8 | 元の波形 |
|---|---|---|---|---|---|---|---|---|---|
| Sine | 100 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | サイン波 |
| Saw | 100 | 50 | 33 | 25 | 20 | 17 | 14 | 13 | ノコギリ波（1/n） |
| Square | 100 | 0 | 33 | 0 | 20 | 0 | 14 | 0 | 矩形波（奇数・1/n） |
| Triangle | 100 | 0 | 11 | 0 | 4 | 0 | 2 | 0 | 三角波（奇数・1/n²） |
| Organ | 100 | 100 | 100 | 60 | 40 | 30 | 20 | 15 | オルガン（ドローバー風） |
| Clarinet | 100 | 0 | 60 | 0 | 30 | 10 | 15 | 0 | クラリネット（奇数主体） |

## プリセット

| Preset | Shape | 特徴 |
|---|---|---|
| Init | Sine | 基音のみ、素直なオルガン風エンベロープ |
| Organ | Organ | 全アンカー速いアタック・サステイン100%・短いリリース |
| Flute | H1主体＋少しのH2/H3 | 遅めのアタック、高いサステイン |
| Bell | H1/H5/H8 が強い | Highは約0.3秒で減衰、Lowは長く残る、サステインなし（Vel Bright 50%） |
| Bright Pad | Saw風 | Mid/Highがゆっくり立ち上がり、長いリリース（Vel Bright 30%） |

## ビルドの仕組み

このプロジェクトを GitHub に置くと、`.github/workflows/build-mac.yml` により GitHub の Mac（macos-15 ランナー）が自動でビルドします。JUCE 本体はビルド時に自動でダウンロードされます。ワークフローには、ビルド後に `vtool -show-build` で最低 macOS バージョン（minos）を Intel／Apple Silicon 別に確認し、上限（Intel 10.13／Apple Silicon 11.0）を超えたら失敗させるステップが含まれています。

## 手順

### 1. Actions でビルドを実行する

- ファイルをアップロード（main ブランチへの push）すると自動でビルドが始まります
- 手動実行は、リポジトリの **Actions** タブ →「Build macOS plugin」→「Run workflow」

### 2. 成果物をダウンロードする

1. Actions タブで完了した実行（run）を開きます
2. ページ下部の **Artifacts** から `SimpleAdditiveSynth-macOS` をダウンロードします（要GitHubログイン）
3. zip を展開すると、中に次の2つが入っています
   - `Simple Additive Synth.vst3`
   - `Simple Additive Synth.component`

### 3. Mac にインストールする

| ファイル | コピー先 |
|---|---|
| `Simple Additive Synth.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| `Simple Additive Synth.component` | `~/Library/Audio/Plug-Ins/Components/` |

### 4. 隔離属性を外す（未署名ビルドのため必要）

ターミナルで次の2行を実行してください。

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Simple Additive Synth.vst3"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Simple Additive Synth.component"
```

### 5. DAW で確認する

1. Studio One などの DAW を起動します（起動時にスキャンされます）。すでに起動していた場合はプラグインの再スキャンを実行してください
2. 楽器一覧に **Simple Additive Synth**（keiso 製）が表示されれば成功です
3. 音が出ること、倍音スライダーと Shape ボタンで音色が変わること、3つのADSRで音色の時間変化が作れること、プリセット5種、Mono／ポルタメント、PANIC を確認してください

## プロジェクト構成

```
.
├── CMakeLists.txt            ビルド設定（JUCE 8.0.10 を自動取得、最低macOS 10.13）
├── SPEC.md                   仕様書 v0.1
├── Source/
│   ├── PluginProcessor.h/.cpp  加算合成本体（サイン波×8倍音＋SimpleADSR×3アンカー）とパラメーター／プリセット
│   └── PluginEditor.h/.cpp     画面（倍音スライダー×8＋Shapeボタン×6＋ADSRスライダー×12＋ノブ×6＋バージョン表示）
└── .github/workflows/
    └── build-mac.yml         GitHub Actions の自動ビルド設定（minos確認ステップ付き）
```

## 修正履歴

### v1.0.0（2026-11-30）初版

- 仕様書 v0.1 の「おすすめ全部入り」をユーザーが承認して制作
- 倍音加算（サイン波×8、レベルスライダー8本、Shapeプリセット6種）、ADSR 3アンカー方式（Low＝H1／Mid＝H4／High＝H8、間は出力値を補間）、プリセット5種、Poly/Mono＋ポルタメント、Vel Vol／Vel Bright／Porta Vel、ピッチベンド±2半音、モジュレーションホイール＝ビブラート、PANIC、マスターボリューム
- エイリアシング対策（サンプルレートの45%超の倍音をフェードアウト）、クリップ防止の自動ノーマライズ
- UI内のタイトルはプラグイン名のみ（デベロッパー名なし）。画面右下にバージョン表示

## ライセンス

Copyright (C) 2026 keiso

このプロジェクトはフリーソフトウェアです。GNU Affero General Public License v3.0（AGPL-3.0）の条件のもとで利用できます。全文は同梱の LICENSE ファイルをご覧ください。

フレームワークには JUCE 8 を使用しており、JUCE の AGPLv3 オープンソースライセンスのもとで利用しています。

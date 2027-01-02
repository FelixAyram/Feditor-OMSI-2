<div align="center">

<img src="docs/assets/logo.svg" alt="Feditorのロゴ" width="96">

# Feditor OMSI 2

**OMSI 2のマップを編集しながら、同時にそのマップ上をバスで走行する。**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · **日本語** · [한국어](README.ko.md)

### [Windows版をダウンロード](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/ja/#video"><img src="docs/assets/video/install-en-play.jpg" alt="動画：Feditor のダウンロードとインストール方法" width="640"></a>

**[▶ 動画：Feditor のダウンロードとインストール方法](https://felixayram.github.io/Feditor-OMSI-2/ja/#video)**

[ウェブサイト](https://felixayram.github.io/Feditor-OMSI-2/ja/)· [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) ·[ガイド](https://felixayram.github.io/Feditor-OMSI-2/ja/#guides)·[バグ報告](https://github.com/FelixAyram/Feditor-OMSI-2/issues)·[サポート](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Feditorのウィンドウ：OMSI 2の都市を3Dビューで表示し、その周囲に編集パネルを表示。" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Feditorをより良いものにするために、みんなのご協力をお願いします❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditorは無料のオープンソースソフトウェアであり、今後もその状態を維持します。もしFeditorがあなたの作業時間を何時間も節約してくれるなら、コーヒー一杯のご支援が開発の励みになります。[その他の支援方法](#support-feditor)

<a id="top-supporters"></a>

### トップサポーター

Feditorの運営を継続していただき、ありがとうございます。

| | サポーター | 金額 | プロジェクト / ウェブ |
|:---:|:---|---:|:---:|
| 🥇 | **フェリックスのお母さん** ❤️<br><sub>Claude Max 用（笑）、2026年クリスマス</sub> | **100 USD** | なし |
| 🥈 | **Hristofor**<br><sub>Ko-fi</sub> | **5 USD** | なし |

</div>

> **新機能：OMSI 2とProton Bus間でマップを双方向に変換できます。OMSI**マップを道路、バス路線、バス停、人、交通状況を含めてProton Bus Simulatorに持ち込んだり、ProtonマップをOMSIに持ち込んで地形を編集したりできます。[新機能をご覧ください。](README.md#new-in-146)

Feditorは、OMSI 2用の無料のオープンソースマップエディタです。マップをそのまま開き、元の形式で保存できます。エディタを開いている間は、インストール済みのバスをマップ上に配置して運転できます。道路を移動させて、その上を数秒後にバスで走行することも可能です。

広告なし、アカウント不要、有料版なし。Windows 10または11と、OMSI 2のライセンスが必要です。公式ダウンロードは[リリース](https://github.com/FelixAyram/Feditor-OMSI-2/releases)ぺージのみです。

**このページの内容：** [バージョン1.50の新](#new-in-150)機能·[できること](#what-you-can-do)·[インストール](#download-and-install)·[必要条件](#system-requirements)·[コントロール](#controls)·[パフォーマンス](#performance-reaching-60-fps)·[よくある質問](#faq)·[ソースコードからのコンパイル](#building-from-source)

---

<a id="new-in-150"></a>

## バージョン1.50の新機能

- **ワークショップ。** Feditorの中からバスをダウンロードし、生成した路線を共有できます。最初のバスはプレゼント、天然ガスのKing Long XMQ6127Gです。
- **Android版Feditor。** スマホにコピーしたOMSI 2のファイルで、マップを開き、編集し、作成し、運転できます。
- **より良い道路と交差点。** 車線がつながり、縁石がなめらかになり、車線をふさぐ壁が大幅に減りました。完成したマップに路線を追加できます。
- **にぎやかな街。** 鳥、犬、落ち葉、ごみが登場し、宙に浮く人は大幅に減りました。
- **3Dの香港。** 生成マップにOpen3Dhkの実在の建物を使えます。KF8311さんの提供です。

<a id="new-in-149"></a>

## バージョン1.49の新機能

- **マップで始まるあなたの物語。** 歩いて、スマホで仕事を受け、車やバイクを呼び、タクシーを止め、バスに乗れます。家を買い、中に入り、料理、睡眠、部屋の塗装もできます。
- **生成される道路の改善。** 各道路は測定した一定の幅を保ち、急カーブは長いバスが通れる広さになり、Feditorがバスベイを提案します。クリックで承認できます。
- **自分のAIを接続（MCP）。** マップ、家、細部の作成、撮影、試運転ができます。初期状態はオフで、変更は承認を待ちます。
- **一緒にオンラインでプレイ（実験的）。** 新しいセッション画面とスマホのメッセージ。相手のバスがなくても形が見えます。
- **マップとバスの変換。** OMSI 2とProton Busの間でマップとバスを双方向に変換。

<a id="new-in-148"></a>

## バージョン1.48の新機能

**数回のクリックで街全体が完成。**場所やバス路線を選択するだけで、Feditorがオープンデータに基づいて、OMSI 2とProton Bus Simulator用の道路、建物、駅、商店、交通機関を構築します。

- **地下鉄：**新しい地図には、トンネル、駅、階段、プラットフォームにいる人々、そして列車が走っている様子が描かれている。
- **鉄道駅：**屋根と駅名表示板のあるプラットフォーム、駅舎、踏切、歩行者用地下道。
- **商店、街角、ガソリンスタンド：**店舗の種類ごとのショーウィンドウと日よけ、テーブル、キオスク、郵便ポスト。ガソリンスタンドにはポンプ、照明付きのキャノピー、価格表示板があり、ブランド名は表示されていない。
- **道路：**広い大通りはもはや狭く描かれておらず、信号機、停止標識、街灯は各国で使用されているものとよく似ており、路面電車のポールはもはや交差点の真ん中に立っていない。
- **地形：**ヨーロッパ以外の地域にも起伏があり、擁壁、柵、斜面などがある。
- **後で続きを行う：**地図作成が途中で中断された場合でも、次回Feditorを開いたときに続きを行うことができます。地図を拡張するには、ドラッグして複数の領域を選択するか、ボタンですべての領域を選択します。
- **アシスタント（ツールメニュー）：**「この通りの両側に木を植える」または「この街区を住宅で埋め尽くす」と入力すると、地図上で変更内容を確認し、適用できます。インターネット接続なしで動作し、英語、スペイン語、ポルトガル語、ドイツ語に対応しています。
- **AI（MCP）を接続する：**独自のAIプログラムがマップを分析し、変更を提案します。電源を入れるまでオフになっており、PC内でのみ動作します。また、変更は「適用」ボタンをクリックするまで保留されます（別途許可した場合を除く）。Ctrl+Zで元に戻すことができます。
- **Proton BusとOMSI間でバスモデルを双方向に変換できます。変換方法は、** Proton Busウィンドウの「バス」タブをご覧ください。ただし、各バスの画面や一部のボタンは変換されません。他人が作成したバスモデルを公開する場合は、必ず作者に許可を求めてください。
- **車両パック（オプション）：**ゴミ収集車、救急車、パトカー、タクシー、レッカー車に加え、地下鉄、電車、トロリーバス、路面電車を含む、ブランドフリーの車両が37種類追加されました。Lキーを押すとヘッドライトが点灯します。
- **ガラスに付着する雨と雪：**バスの窓に滴る雨粒と雪、それらを拭き取るワイパー、曇る窓、そして道路を映し出す水たまり。
- **運転操作：**バスが実際には存在しない穴に落ち込んだり、地図の読み込み中にジャンプしたりすることがなくなり、ルートは方向別に表示され、ルートのバリエーションは別に表示されます。
- **交通状況：**車が目の前から消えることはなくなり、連節バスの後部を尊重するようになり、車が多い場合でもエディターがフリーズすることが少なくなりました。
- **スプライン作成ツール：** WASDキーで操作するカメラで結果を確認しながら、道路や線路をモデリングできます。元に戻す/やり直し機能も搭載。オブジェクトのテクスチャは保存前に変更して確認できます。
- **他の文字体系の記号：** Windowsの言語に合わないテキストは、そのまま保存されます。
- **より多くのカードでVulkanが使えるようになります。Feditor**は、お使いのカードが対応しているVulkanのバージョンを自動的に検出し、記憶します。

車両パックをインストールすると、Feditorは車両をOMSI 2のフォルダにコピーします。既存のファイルを上書きすることはありません。以前のバージョンで作成されたマップは、変更を反映させるために更新または再生成する必要があります。

以前のバージョンの情報はすべて[英語のREADMEファイル](README.md#new-in-147)に記載されています。

<a id="what-you-can-do"></a>

## あなたができること

<a id="drive-a-bus-inside-the-editor"></a>

### エディター内でバスを運転する

OMSI 2のインストールファイルから任意のバスを選択し、マップ上に配置して運転できます。エンジン、ギアボックス、サウンド、物理演算、スクリプトなど、すべてが含まれています。エディタは閉じることはありません。バスが走行中でも、スプラインの選択、オブジェクトの移動、時刻の変更などが可能です。

- バスの**運転席にあるOMSIカメラ**`.bus`（キーF1：運転席、キーF2：助手席、キーF3：外の景色、キーF4：地図のフリービュー）を、マウスで頭を回転させ、OMSIのような精密なズームで表示します。
- **openOMSIのようにレンダリングされた、動作するミラー**。
- **昼夜を問わず**、ゲームと同様にヘッドライト、室内灯、ダッシュボードが点灯します。
- 停車し、**F7**キーを押してバスから降りて歩きます。バスは他の物体と同じように動かせます。再び**F7キー**を押すとバスに戻ります。
- **自動運転**：AIがバスの運転を最初から最後まで自動で行います。停車、信号待ちなど、すべてAIにお任せください。

![バスの運転席から見た交通状況。左側のミラーには後方の道路が映っている。](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="バスの運転席から見た夜景">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="夜間、ライトアップされたガソリンスタンドの横に停車するバス">
</p>

<a id="watch-the-traffic-flow"></a>

### 交通の流れを見守る

AIカーと時刻表AIバスは、エディターを開いた状態でマップ上を走行します。交差点、車線、信号機プログラムが機能しているかどうかをすぐに確認できます。AIカーをクリックして検査または削除したり、駐車中の車をクリックして駐車場を選択したり、時刻表バスを追跡または引き継いだりできます。**Tools → AI buses (timetable)**バイクや自転車、電動スクーターがそれらの間を走り、車は追い越したり、縁石沿いに駐車したりする。

<a id="edit-roads-objects-and-paths"></a>

### 道路、オブジェクト、経路を編集する

- **スプライン（`.sli`）**：ギズモを使用して道路を移動、回転、連結、再接続します。各端に傾斜、バンク、スキューを設定します。上部に描画された車道と歩行者レーンを参照してください。
- **オブジェクト（`.sco`）**：任意のオブジェクトを選択して、そのメッシュ、テクスチャ、LODを表示します。移動、回転、コピー、すべてのコピーを一度に置き換える、プレハブを配置します。
- **パスエディタ**：ライブワイヤーフレームを使用して、オブジェクトのAIパスをその場で編集します。AA *（アンチエイリアシング）が*レーン間の隙間を自動的に埋めます。
- **ルート矢印**（**ツール → 経路矢印**): ゲーム内の矢印をルートに沿って配置したり、変更したり、削除したりします。
- タイル、地形、入口、線路と時刻表、駅、信号、駐車場。元に戻す（**Ctrl+Z**）と保存（**Ctrl+S**）は、元のOMSI 2形式で行えます。

![道路スプラインの編集：サイドパネルでのギズモ、車線矢印、スプラインのジオメトリ](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="エディターで選択された建物">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="線路と時刻表パネル">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### バスをリアルタイムで編集する（ツール → バスを編集）

地図上にバスが表示されたら、**バス**実行中にタブで調整してください。

- **カメラ**：運転席側、助手席側、サイドミラー側のすべてのカメラの位置、旋回角度、視野角、ヨー角、ピッチ角を調整できます。いずれか1つを選択すると、そのカメラを通して映像を確認しながら設定を変更できます。
- **衝突判定ボックス**と**サスペンション**：サイズと中心、質量、重心、各車軸（スプリング、ダンパー、ホイールサイズ、駆動軸）。ボックス、カメラ、ホイールはバス上に3Dで描画されます。
- **ギズモ**：3D空間（またはリスト内）でカメラやライトをクリックし、X/Y/Z軸の矢印をドラッグして移動します。
- **運転席側、助手席側、ミラー側のカメラを追加し**、ライト**を複製します**（複製したライトは反対側に表示されます）。
- **ライト**: モデルのすべてのライトは 3D でマークされ、テストのために切り替え可能です。移動されたライトと新しいライトは`model.cfg`( 付き`.bak`) に書き込まれ、バスはそれらを表示するために元の位置に戻されます。
- **再塗装**：リストからバスのスキンを切り替えます。新しいペイントで元の場所に戻されます。
- 終了時に、ファイルを更新するかどうかを尋ねられます`.bus`。`.bak`最初にファイルが作成され、ファイルはエンコードと改行コードを保持し、変更された数値のみが書き換えられます。

![マップ上のバス編集モード：衝突判定ボックス、車軸、カメラ、モデルのすべてのライトが3Dで表示されます。](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="バス編集モード：カメラリスト、衝突判定ボックス、サスペンション">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="編集しながらドライバーのカメラ映像を見る">
</p>

<a id="bus-picker-with-live-preview"></a>

### ライブプレビュー付きバスピッカー

openOMSIで作成された3Dプレビューで、所有するすべてのバスを閲覧できます。塗装はゲームと同様にグループ化され、連接バスは両方の半分が揃っています。

![3Dプレビューと再塗装リストを備えたバス選択ツール](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### 協力してマップを作成する（協力プレイ）

複数のユーザーが、それぞれ自分のPCを使って、LANまたはインターネット経由で**同時に同じマップを編集できます（Cloudflareの自動トンネル、ポートフォワーディング不要）。サイドパネル →****セッション**→**ルームを作成**→**招待**→ コードをコピーして、友達に貼り付けて**コードで参加**。

<a id="spline-creator-build-your-own-roads"></a>

### スプライン作成ツール（自分だけの道路を作ろう）

別のツール（**ツール → spline 作成ツール**) ゼロから、または既存の道路スプラインから新しい`.sli`道路スプラインを作成するには、2D で断面を描画し、構築しながら 3D で道路を確認し、テクスチャ、車線、パスを割り当て、高さガイド (縁石、舗装) を使用してプロファイルが OMSI と一致するようにします。数百のプロファイルと重い 4K テクスチャ (バックグラウンドで読み込まれます) でもスムーズな動作を維持し、ダーク、ライト、コーヒーのテーマがあります。

![スプライン作成ツール：2D断面図、3Dプレビュー、プロファイルリスト](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3Dを参考に

実際の場所の3D建物、樹木、地形（Google Earthなど）をダウンロードし、タイルに合わせて表示することで、地図作成中に実際の道路や建物をトレースできます。透明度と高さは調整可能で、ワンクリックで削除できます。地図には何も書き込まれません。

![ベルリン・シュパンダウ地区のGoogle 3Dビル群（地図のスプラインに沿って配置）](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### 地図ブラウザと地図の統合

エディタは**マップブラウザ**に直接開きます。インストールされているすべてのマップとその画像、タイル数、WorldCoordinatesを使用しているかどうかが表示されます。そこから、OMSIのテンプレートから新しいマップを作成するか、**2つのマップを新しいマップにマージします**（**マップ → マップを結合…**2 番目のマップを道路と線路を含むタイルのプレビュー上にドラッグして回転させ、距離と重なり合うタイルを確認し、橋のタイルを選択（自動またはクリック）して高さを合わせます。オブジェクト、スプライン、地形、入口、線、ツアー、旅行、停留所が統合されます。元のマップは変更されません。

![マップブラウザ：インストールされているすべてのマップに加え、マップの作成とマップの結合](docs/assets/screens/map-browser.jpg)

![マップのマージ：2番目のマップを1番目のマップの隣にドラッグして回転させ、ブリッジタイルと高さコントロールを配置します。](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### その他

- **歩行モード**（**F7**）：マップ上を歩きます。Ctrl **+F7**で十字カーソル付きで徒歩での編集ができます。
- **移動中にCtrl+Alt を押してスナップ**(G): オブジェクトまたはスプラインが最も近い 3D 頂点、エッジ、または面にスナップします。
- **橋梁やその他の道路上に敷設されたスプラインについては、下のスプラインに位置合わせし**、**下の面に適合させてください**。
- **航空**写真やGoogle 3Dは、従来の地図にも適用できます。エディターは、最初に地図がどこにあるのかを尋ねます。
- **マップパッカー**：マップに必要なすべての要素を圧縮ファイルに格納します。必要に応じて、ベースゲームとSteam DLCは除外できます。
- 3Dプレビュー、`.o3d`メッシュエディタ、SLI →ベイク機能を備えた**スプライン作成ツール**`.sco`。
- **DirectX 12、Vulkan、またはOpenGLに対応**し、2コア/4GBのPC向けには**ノートPCモードも搭載。**
- **濡れた道路**：雨が降ると、アスファルト、石畳、歩道は色が濃くなり、空、太陽、街灯を映し出し、雨が止むとゆっくりと乾きます。
- エディター内で**ストリートビューを表示。**
- 空、天気、季節、霧、そして滝のように流れる影。**自動更新**。

![ツールメニュー](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Feditorを選ぶ理由

| | Feditor OMSI 2 | オリジナルOMSI 2エディタ |
|---|---|---|
| 価格 | **無料** | ゲームに付属しています |
| 編集しながらバスを運転する | **はい**、openOMSIシミュレーション、運転席カメラ、ミラー | いいえ（ゲーム内のみ） |
| 編集中のAIトラフィック | **はい**：車、駐車中の車、バスの時刻表 | いいえ |
| グラフィック | DirectX 12、Vulkan、またはOpenGL。カスケードシャドウ、MSAA、SMAA、霧、空、および時間帯。 | DirectX 9 |
| 低価格ノートパソコン | **ノートパソコンモード**：2コア/4GBのPCで60fpsを目標 | — |
| パフォーマンス | マルチスレッドストリーミング、複数のタイルを表示した状態で60fpsを目標としています。 | シングルスレッド |
| 共同編集 | **はい**（LANまたはインターネット） | いいえ |
| 地図を歩く／徒歩で編集する | はい | いいえ |
| 依存関係を含むマップをパックする | はい、基本ゲーム/DLCコンテンツなしで | いいえ |
| オープンソース | はい（AGPL-3.0） | いいえ |

<a id="download-and-install"></a>

## ダウンロードしてインストール

1. **[リリース](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**`Feditor-<version>.zip`から入手してください（「ソースコード」からではありません）。
2. 書き込み可能なフォルダに解凍してください（例：`C:\Games\Feditor`は避けてください`Program Files`）。
3. 走る**`omsi_f4_viewer.exe`**。

他にインストールする必要はありません。zipファイルには、Visual C++ランタイム、シェーダー、フォント、スプライン作成ツール、マップパッカー（それぞれ独自のPythonパッケージ付き）が含まれています。マップを保存するまで、OMSI 2のインストール環境は一切変更されません。

Windows SmartScreenに「WindowsがPCを保護しました」と表示された場合は、**「詳細情報」→「とにかく実行」**をクリックしてください（有料証明書で署名されていない新しいプログラムでは必ず発生します）。

<a id="first-start"></a>

### 最初に

1. **OMSI 2 のフォルダ**( が付いているもの)を選択してください`Omsi.exe`。これは記憶されます。
2. **地図**と**入口を**選んでください。
3. **編集**または**閲覧のみ**を選択してください。Ctrl **+S**で保存してください。

ヒント: 大切なマップを編集する前に、そのフォルダをコピーしてください`OMSI 2\maps`。

<a id="system-requirements"></a>

## システム要件

> [!IMPORTANT]
> **Feditorは、それほど高性能ではないPCでも動作します。4GB**のRAMと統合グラフィックス（AMD A6-9220C / Radeon R5）を搭載した2コアのノートPC向けに設計・シミュレーションされています。このようなPCでは、自動的に**ノートPCモードが起動します。**

| | **最小要件**（ノートパソコンモード） | **推奨** | **理想的**（広大なマップ、ドライビング、協力プレイ） |
|---|---|---|---|
| **OS** | Windows 10 64ビット | Windows 10 / 11 64ビット | Windows 11 64ビット |
| **CPU** | 2コア、1.6GHz（AMD A6 / Intel Celeron / Pentium） | 4コア（Ryzen 3 / Core i3 第8世代） | 6コア以上（Ryzen 5 / Core i5） |
| **RAM** | 4GB | 8 GB | 16 GB |
| **GPU** | DirectX 11クラスドライバーまたはOpenGL 3.3（Radeon R5、Intel HD 4400+）と統合されています。 | Vega 8–11 / インテル Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 以上 |
| **VRAM** | 共有済み | 1GB | 4GB |
| **ディスク** | 350MBの空き容量 + OMSI 2 | SSD | SSD |
| **スクリーン** | 1366×768 | 1920×1080 | 1920×1080以上 |
| **期待されるパフォーマンス** | 視野300m、影なし、約60fps | 60fps、影付き、視野1～2km | すべてオンにして60fps以上 |

- **OMSI 2**（Steam版またはその他のエディション）がインストールされていることが常に必要です。OMSI 2のファイルは含まれていません。
- **グラフィックスバックエンド**— Feditor は自動的に 1 つを選択し、失敗した場合は次のものを試します: **DirectX 12** (DirectX 11 クラスの GPU: NVIDIA GTX 400+、AMD HD 7000 / RX、Intel HD 4400+) → **Vulkan** (vkd3d-proton、Vulkan 1.1 ドライバー以降) → **OpenGL 3.3+** → **WARP** (ソフトウェア、GPU 不要)。強制的に 1 つを選択するには、**グラフィック**ランチャーのリスト、またはこのオプション: `--gfx d3d12|vulkan|opengl|warp`。
- **ラップトップ モードは**、コア数が 2 個以下、または RAM が 4.5 GB 以下の場合に有効になります`FEDITOR_PERF=laptop`。影なし、テクスチャは 256 ピクセル、表示半径は最大 300 m、3D は解像度 75% で描画され、UI は鮮明です。後で何かを変更すると、設定したとおりに保持されます。最小仕様の数値は、実際の A6 ではなく、シミュレーション (Vega 11 を 2 コアに制限) から取得されています。詳細は[docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md)を参照してください。
- インターネット接続が必要なのは、インターネット経由の協力プレイ、Google 3D、およびアップデートの確認時のみです。

<a id="controls"></a>

## コントロール

| アクション | キー／マウス |
|---|---|
| カメラを回転させる | 中央ボタン（ホイールを押しながら）＋ドラッグ |
| ズーム | 右ボタン＋上下にドラッグ |
| ある地点へ | 地面を右クリック |
| 選択 | 左クリック |
| ノード/オブジェクトを移動する | **G**またはギズモ矢印 |
| 元に戻す／保存 | **Ctrl+Z** / **Ctrl+S** |
| バスの眺め | **F1** ドライバー視点 · **F2** 乗客の視点 · **F3** 外観 · **F4** 地図の表示 · **スペースバー** 標準カメラ |
| 運転中は経路を非表示にする | **Shift+F3** |
| ウォークモード | **F7** |
| 脚部を編集 | **Ctrl+F7** |
| ストーリーモードの電話 | **Ctrl+T** |
| すべてのショートカット | **ツール → ショートカット…** |

<a id="performance-reaching-60-fps"></a>

## パフォーマンス：最大60fps

品質の低いものを選びます**設定 → グラフィック**: 全てを一度に変更します ([表](README.md#one-settings-window))。微調整するには、**設定 → 距離と読み込み****タイル半径**を小さくし（編集には1～2、運転には3～4）、**画面上の最小サイズ**を大きくします。**設定 → グラフィック****レンダリングスケール**と**影の距離**を下げ、ビデオメモリが少ないカードでは**256 px のテクスチャ制限**を使用します。AI カーの数を減らすことも効果的です (**設定 → 交通とバス**)

<a id="auto-update"></a>

## 自動更新

Feditor は起動時に GitHub で新しいバージョンをチェックし、新しいバージョンがある場合は、続行する前にインストールするかどうかを尋ねます (インターネット接続がない場合、またはインストールが失敗した場合でも、すべて同じように開きます)。ダウンロードしてファイルを置き換え、再起動します。設定とマップは変更されません。チェックを無効にするには、 を設定します`FEDITOR_NO_UPDATE_CHECK=1`。

<a id="user-counter"></a>

### ユーザーカウンター

バージョン1.41以降、インターネット接続でFeditorを初めて起動すると、Windowsユーザーごとに1回、このリポジトリから小さなテキストファイルがダウンロードされます。GitHubにはダウンロード回数が表示されるため、何人がFeditorを使用しているかが分かります。識別子は作成されず、ユーザー、PC、マップに関する情報は送信されません。GitHubはアップデートを確認する際と同様に、ユーザーのIPアドレスを認識します。カウントされないようにするには、`FEDITOR_NO_COUNT=1`初めて起動する前に環境変数を設定してください。

<a id="faq"></a>

## FAQ

**無料ですか？**はい、無料です。広告もアカウントも不要で、オープンソース（AGPL-3.0）です。有料版はありません。

**OMSI 2は必要ですか？**はい、FeditorはOMSI 2のインストールファイルを読み取ります。OMSIコンテンツは含まれておらず、ダウンロードもされません。

**編集したマップは OMSI 2 でもまだ使えますか?**はい、Feditor は元の形式 (`.map`、`.sli`、`.sco`、`global.cfg`…) を保存します。

**これはOMSI 2エディタの代替品ですか？**いいえ、補完的なものです。同じマップ上で両方を使用できます。

**古いノートパソコンでも動作しますか？**おそらく動作します。[システム要件](#system-requirements)をご覧ください。2コア/4GBのPCでは、ノートパソコンモードが自動的にオンになります。

**Linux/Mac？**公式にはサポートされていません（Windowsのみ）。LinuxではProton/Wine + VKD3Dを使用すれば動作する可能性がありますが、保証はありません。

**私の GPU には DirectX 12 がありません。DirectX** 11 クラスのカードは動作します。DirectX 12 が失敗すると、Feditor は Vulkan、次に OpenGL、次に WARP で再起動します。exe の横に`omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`、`FEDITOR_GFX`、または を付けて強制的にどれか を使用します`gfx_backend.txt`。

**ウイルスは含まれていますか？いいえ。ソースコード全体はこちらにあり、そこからzipファイルが作成されています。一部のウイルス対策ソフトは、署名されていない新しいプログラムを信用しない場合があります**[。VirusTotal](https://www.virustotal.com/)でzipファイルをチェックできます。

<a id="common-problems"></a>

## よくある問題

| 問題 | 修正 |
|---|---|
| 起動しない／すぐに終了する | **すべてを**解凍し（zip 内から実行しないでください）、書き込み可能なフォルダに保存します。exeの横にある`logfile.log`ものを確認してください。`crash_report.txt` |
| 毎回OMSI 2フォルダを要求する | エディターのフォルダーは書き込み可能である必要があります（ には書き込み不可`Program Files`）。 |
| 灰色のオブジェクト | テクスチャの読み込み中です。数秒お待ちください。 |
| 低フレームレート | [パフォーマンス](#performance-reaching-60-fps)を確認し、GPUドライバーを更新してください。 |
| 友達は参加できません | 使用**Online (internet)**同じネットワークに接続していない場合、両方のデバイスでネットワークアクセスを許可する必要があります。 |

バグを見つけましたか？と問題[を](https://github.com/FelixAyram/Feditor-OMSI-2/issues)報告してください。`logfile.log``crash_report.txt`

<a id="building-from-source"></a>

## ソースコードからコンパイルする

[Visual Studio 2022 (またはビルドツール) と「C++ によるデスクトップ開発」、 CMake](https://cmake.org/) 3.24 以降、[vcpkg](https://github.com/microsoft/vcpkg) (x64-windows) と以下のパッケージが`glfw3`必要です。openOMSI をコンパイルするには[Rust](https://rustup.rs/)`imgui[glfw-binding,dx12-binding,win32-binding]`も必要です。リリース zip の場合: Python 3 と。`pip install pyinstaller pygame moderngl Pillow`

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat`Feditor の変更を openOMSI に適用します (`patches/openOMSI-feditor.patch`、[patches/README.md](patches/README.md)を参照)。これらの変更を適用せずにビルドされた DLL は、AI トラフィックを異なる方法で駆動します。プログラムは に配置されます`build\Release\omsi_f4_viewer.exe`。リリース版の場合は`build_tools.ps1`、 を実行してから`package_release.ps1`( をビルドします`dist\Feditor-<version>.zip`) を実行します。

<a id="the-story-behind-feditor"></a>

## Feditorの誕生秘話

**アルゼンチン**出身の**フェリックス**です。

OMSIは私の人生の大部分を共に過ごしてきました。辛い時、運転席に乗り込み、雨に濡れたフロントガラスの下を夜間に走り、停車するたびに、頭をすっきりさせ、深呼吸することができました。私にとってOMSIは決して「ただのゲーム」ではなく、帰るべき場所だったのです。

運転中、私はいつも同じことを考えていました。それは、**自分だけの地図を作ること**です。自分の街の道路、隅々まで知り尽くした路線図を。しかし、OMSI用の地図を作るのは大変です。公式エディタは古くて動作が遅く、ゲームを起動してエディタを閉じないと作成した地図をテストできません。素晴らしいアイデアを持っている人でも、最初の道路を完成させる前に諦めてしまう人が多いのです。

**Feditorは、OMSIが私に与えてくれたものへの恩返しとして作ったものです**。初めてエディターを開く人から、これまで私たちに多くの貢献をしてくれたベテランマップ制作者まで、誰にとってもマップ作成をより簡単、迅速、そして楽しくするツールです。もしこのツールが、夢見ていたマップを完成させる手助けを一人でもできれば、それだけで価値があると思っています。

<a id="thanks-and-inspiration"></a>

## 感謝とインスピレーションを

- **mmiki26**氏による**[nEditorは](https://neditor.eu/en)**、OMSI 2用のモダンなマップエディタであり、**私にとって最大のインスピレーション源**です。その開発過程には心から感服しています。OMSIの地図作成が再び現代的なものになり得ることを示してくれたからです。OMSI 2用のマップエディタをお探しなら、nEditorもぜひチェックしてみてください。Feditorは独立したプロジェクトであり、nEditorとは一切関係ありません。
- **[MR Software](https://www.omnibussimulator.de/)**（マルセル・クントとリューディガー・ヒュルスマン）―OMSIを開発し、長年にわたってモッディングに対応し続けてくれたことに感謝します。
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** ― OMSI 2 のバスとマップに対応した、無料かつオープンなシミュレーター。
- **[openMapper](https://github.com/turbo-devv/openMapper)** ― openOMSI 用のシンプルでオープンな地図エディタ。
- **[OpenAgusは](https://github.com/agustinrichettajuan-collab/OpenAgus)**、openMapperをベースにしたエディターで、ブエノスアイレスの街並みに関する多くのアイデアが盛り込まれています。
- **Blenderとツールのコミュニティは**、何千人もの人々がコンテンツを作成できるようにしました。Blender **[-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)**（space928、インポート/エクスポート`.o3d`、`.sco`および`.cfg`）、**[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)**（Road-hog123）、**MichauSto**による**O3D Model Exporter**、および**[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)**（pietr26）。
- **OMSIコミュニティのすべてのマップ制作者、モッダー、リペインター、テスター**（OMSI WebDisk、strefa-omsi、Steamワークショップ、スペイン語圏コミュニティなど多数）：あなた方のおかげで、OMSIは今もなお存続しています。

<a id="support-feditor"></a>

## Feditorをサポートする

Feditorは無料であり、今後も無料です。もしFeditorがあなたの作業時間を大幅に節約し、私がFeditorを改善し続けるのを支援したいとお考えでしたら、以下の方法をお試しください。

- **Cafecito (アルゼンチン、ペソ):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi（その他の国から）：** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/FeditorOMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [Binanceアプリで開く](https://app.binance.com/uni-qr/Um8uXgfH)か、最初のコードをスキャンしてください
- **USDTは、BNBスマートチェーン（BEP20）ネットワークでのみ利用可能です** `0xad7f264961124e760a873b073956458adb279020`（2番目のコード）。他のネットワーク経由で送信されたコインは失われる可能性があります。

<img src="docs/assets/donate-binance.png" width="160" alt="バイナンスQRコード"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20アドレスQRコード">

寄付は任意であり、寄付によって何か特典が得られるわけではありません。どなたにも同じエディターが提供されます。ありがとうございます！

<a id="contact-and-suggestions"></a>

## お問い合わせとご提案

アイデア、提案、不足している機能、あるいは単に挨拶だけでも、何でも読んでいます。

- **Discord:** [Feditorサーバーに参加しよう](https://discord.gg/9TWQfXzUXG)— お知らせ、ヘルプ、提案、そしてあなたのマップ
- **OMSI WebDisk:** [Feditorのページ](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **メールアドレス:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (エディターにも記載されています:**ヘルプ → 提案と連絡先**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [フェリックス・アイラム](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **バグ：**添付ファイル付きで[問題を](https://github.com/FelixAyram/Feditor-OMSI-2/issues)報告してください`logfile.log`。

Feditorが役に立つと感じたら、GitHubでスターを付けていただけると、OMSIコミュニティのより多くのメンバーがFeditorを見つけやすくなります。

交通車両のモデルは、[Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)) のモデルをベースに、Feditor 用に修正したものです。完全なリストは にあります`assets/own_cars/creditos.txt`。

<a id="license"></a>

## ライセンス

**名前、ロゴ、クレジット**は著者に帰属します。コードまたはそのロジックを再利用する前に、著者に連絡してください。詳細は`NOTICE.md`と を参照してください`AGENTS.md`。

Feditorは**GNU Affero General Public License v3.0**（参照）に基づく**フリーソフトウェア**です。サブモジュールとしてopenOMSI（AGPL-3.0）を使用しており、サードパーティコンポーネントとそのライセンスはに記載されています。`LICENSE``NOTICE.md`

OMSIおよびOMSI 2はMR Software / Aerosoftの商標です。Feditorは独立したコミュニティプロジェクトであり、MR Software / Aerosoftとは一切関係がなく、また承認も受けていません。

<div align="center">

アルゼンチンで**フェリックス・アイラム**（[@FelixAyram](https://github.com/FelixAyram)）によって制作されました。

[ウェブサイト](https://felixayram.github.io/Feditor-OMSI-2/)·[ダウンロード](https://github.com/FelixAyram/Feditor-OMSI-2/releases)·[問題](https://github.com/FelixAyram/Feditor-OMSI-2/issues)· [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

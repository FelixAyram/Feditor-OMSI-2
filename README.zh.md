<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor 标志" width="96">

# Feditor OMSI 2

**同时编辑 OMSI 2 地图并驾驶巴士穿过地图。**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · **中文** · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [下载 Windows 版](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/zh/#video"><img src="docs/assets/video/install-en-play.jpg" alt="视频：如何下载并安装 Feditor" width="640"></a>

**[▶ 视频：如何下载并安装 Feditor](https://felixayram.github.io/Feditor-OMSI-2/zh/#video)**

[网站](https://felixayram.github.io/Feditor-OMSI-2/zh/)· [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) ·[指南](https://felixayram.github.io/Feditor-OMSI-2/zh/#guides)·[报告错误](https://github.com/FelixAyram/Feditor-OMSI-2/issues)·[支持](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Feditor窗口：OMSI 2城市以3D视图呈现，周围环绕着编辑面板。" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### 帮助我们让 Feditor 变得更好，造福所有人 ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor 是免费开源的，而且会一直保持这种状态。如果它能帮你节省几个小时，一杯咖啡就能让你的工作更轻松。[还有其他方法可以提供帮助。](#support-feditor)

<a id="top-supporters"></a>

### 顶级支持者

感谢您一直以来对 Feditor 的支持：

| | 支持者 | 金额 | 项目 / 网站 |
|:---:|:---|---:|:---:|
| 🥇 | **菲利克斯的妈妈** ❤️<br><sub>用于 Claude Max，哈哈，2026年圣诞节</sub> | **100 USD** | 无 |
| 🥈 | **Hristofor**<br><sub>Ko-fi</sub> | **5 USD** | 无 |

</div>

> **新增功能：支持在 OMSI 2 和 Proton Bus 之间双向转换地图。**您可以将 OMSI 地图导入 Proton Bus Simulator，保留其中的街道、公交线路、站点、行人及交通状况；也可以将 Proton Bus 地图导入 OMSI 并编辑其地形。[了解更多新增功能](README.md#new-in-146)

Feditor 是一款免费的开源地图编辑器，适用于 OMSI 2。它可以原样打开地图，并以原始格式保存。编辑器打开后，您可以将游戏中的巴士放置在地图上并驾驶它；移动道路后，稍等片刻即可驾车驶过。

无广告，无需注册账号，无需付费版本。您需要 Windows 10 或 11 系统以及您自己的 OMSI 2 游戏光盘。唯一的官方下载地址是[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases)页面。

**本页内容：** [1.50 版本新增](#new-in-150)功能·[功能介绍](#what-you-can-do)·[安装](#download-and-install)·系统[要求](#system-requirements)·[控制](#controls)选项·[性能优化](#performance-reaching-60-fps)·[常见问题](#faq)·[从源代码编译](#building-from-source)

---

<a id="new-in-150"></a>

## 1.50 版本新增

- **创意工坊。** 在 Feditor 里直接下载公交车，并分享你生成的线路。第一辆车是礼物：天然气版金龙 XMQ6127G。
- **安卓版 Feditor。** 把 OMSI 2 文件复制到手机，就能打开、编辑、创建地图并驾驶。
- **更好的街道和路口。** 车道相互连接，路缘更平顺，横挡车道的墙少了很多。还能给已做好的地图添加线路。
- **有生气的街道。** 有鸟、狗、落叶和垃圾，悬在空中的人也少了很多。
- **3D 香港。** 生成的地图可使用 Open3Dhk 的真实建筑，由 KF8311 贡献。

<a id="new-in-149"></a>

## 1.49 版本新增

- **地图上的你的故事。** 步行、用手机接工作、叫汽车或摩托车、拦出租车或乘公交。买一栋房子，走进去，做饭、睡觉、给房间刷漆。
- **更好的生成道路。** 每条街保持统一的实测宽度，急弯为长公交车留出空间，Feditor 会建议港湾式停靠区的位置，点击即可接受。
- **连接你自己的 AI（MCP）。** 它可以制作地图、房屋或细节，拍照并进行试驾。默认关闭，更改需要你批准。
- **一起在线游玩（实验性）。** 新的会话界面和手机消息。如果你没有对方的公交车，会看到它的形状。
- **转换地图和巴士。** OMSI 2 与 Proton Bus 之间的地图和巴士，双向转换。

<a id="new-in-148"></a>

## 1.48 版本新增

**只需点击几下鼠标，即可创建一座完整的城市。**选择一个地点或一条公交线路，Feditor 即可利用开放数据为 OMSI 2 和 Proton Bus Simulator 构建街道、建筑物、车站、商店和交通工具。

- **地铁：**新地图上有隧道、车站、楼梯和站台上的人群，列车穿梭其间。
- **火车站：**有顶棚和站名牌的站台、车站大楼、平交道口和人行地下通道。
- **商店、街角和加油站：**按商店类型划分的商店橱窗和遮阳篷、桌子、售货亭和信箱；加油站配有油泵、照明顶棚和价格牌，但没有品牌名称。
- **街道：**宽阔的大道不再被画得狭窄；交通信号灯、停车标志和路灯看起来与各国使用的一致，电车杆不再矗立在十字路口的中间。
- **地形：**欧洲以外的地形，挡土墙、栅栏和斜坡。
- **稍后继续：**如果地图绘制过程中遇到困难，下次打开 Feditor 时可以继续绘制。扩展地图时，拖动鼠标选择多个区域，或使用按钮选择所有区域。
- **助手（工具菜单）：**输入“在这条街两边种树”或“在这个街区建满房子”，即可在地图上查看更改并应用。无需网络连接，支持英语、西班牙语、葡萄牙语和德语。
- **连接人工智能（MCP）：**您自己的人工智能程序可以查看地图并提出修改建议。默认情况下，该程序处于关闭状态，直到您手动开启；它只能在您的电脑上运行；所有更改都需要您点击“应用”按钮才能生效，除非您另行允许。按一次 Ctrl+Z 即可撤销更改。
- **Proton Bus 和 OMSI 游戏之间的巴士模型转换，双向转换：**在 Proton Bus 窗口的“巴士”选项卡中。每辆巴士的屏幕和部分按钮未进行转换。发布他人制作的巴士模型前，请务必征得作者的许可。
- **车辆包（可选）：**现包含 37 辆无品牌车辆，包括垃圾车、救护车、巡逻车、出租车和拖车，以及地铁、火车、无轨电车和有轨电车。L 键打开前大灯。
- **雨雪落在玻璃上：**公交车车窗上挂着水滴和雪，雨刮器将它们清除干净，车窗起雾，水坑倒映着街道。
- **驾驶体验：**公交车不再会陷入不存在的坑洞，也不会在地图加载时跳跃，路线按方向列出，路线变体单独列出。
- **交通状况：**汽车不再在你面前消失，它们会礼让铰接式公交车的后部，而且当车辆很多时，编辑器卡顿的情况也会减少。
- **样条线创建器：**使用 WASD 控制视角，一边查看效果一边建模街道或赛道，支持撤销和重做。保存前可以更改并预览对象的纹理。
- **其他字母的符号：**不符合 Windows 语言的文本将完整保存。
- **更多显卡支持 Vulkan：** Feditor 会自动查找您的显卡接受的版本并记住它。

安装车辆包后，Feditor 会将车辆文件复制到您的 OMSI 2 文件夹中。它不会替换您原有的任何文件。使用早期版本创建的地图需要更新或重新生成才能显示更改。

所有早期版本的新闻都在[英文README](README.md#new-in-147)文件中。

<a id="what-you-can-do"></a>

## 你可以做什么

<a id="drive-a-bus-inside-the-editor"></a>

### 在编辑器内驾驶巴士

从您的 OMSI 2 安装包中选择任意一辆巴士，将其放置在地图上并驾驶——引擎、变速箱、音效、物理效果和脚本均已包含在内。编辑器永不关闭：您可以在巴士行驶过程中选择样条曲线、移动物体或更改时间。

- **OMSI 摄像头位于驾驶室，**可从巴士自身视角进行切换`.bus`（按键 F1：驾驶员座位；按键 F2：乘客座位；按键 F3：外部视角；按键 F4：地图自由视角），可通过鼠标转动头部，并像 OMSI 一样进行精确缩放。
- **工作镜像**，渲染方式类似 openOMSI。
- **白天和夜晚**：前大灯、车内灯和仪表盘都会像游戏中一样亮起。
- 停止，按**F7**，下车行走；像移动其他物体一样移动公交车；再次按**F7**即可重新上车。
- **自动驾驶**：让人工智能驾驶您的公交车完成行程——包括停靠站、交通信号灯等。

![从公交车司机座位上看到的景象，左侧后视镜显示了后方街道的交通状况。](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="从公交车驾驶座看到的夜景">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="夜色中的公交车停靠在灯火通明的加油站旁。">
</p>

<a id="watch-the-traffic-flow"></a>

### 观察交通流量

AI车辆和AI公交车在地图上行驶，编辑器已打开：您可以立即查看路口、车道或交通信号灯程序是否正常工作。点击AI车辆即可检查或移除它，点击停放的车辆即可选择其停车场，还可以跟随或接管任何时刻表公交车。**Tools → AI buses (timetable)**摩托车、自行车和电动滑板车穿梭其间，汽车超车并停在路边。

<a id="edit-roads-objects-and-paths"></a>

### 编辑道路、物体和路径

- **样条线（`.sli`）**：使用小工具移动、旋转、连接和重新调整道路；每端倾斜、倾斜和歪斜；参见顶部绘制的汽车和人行道。
- **对象（`.sco`）**：选择任意对象以查看其网格、纹理和 LOD；移动、旋转、复制、一次性替换所有副本、放置预制件。
- **路径编辑器**：使用实时线框在原地编辑对象的 AI 路径；*AA*会自动填充车道之间的间隙。
- **路线箭头**（**工具 → 路线箭头**）：将游戏中的箭头放置在路线上，更改它们或删除它们。
- 图块、地形、入口点、轨道和时刻表、车站、信号、停车场；撤销（**Ctrl+Z**）并保存（**Ctrl+S**）为原始 OMSI 2 格式。

![编辑道路样条线：侧面板中的小工具、车道箭头和样条线几何体](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="编辑器中选择的建筑物">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="轨道和时刻表面板">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### 实时编辑公交车（工具 → 编辑公交车）

地图上有公交车，打开**巴士**运行过程中使用 Tab 键进行调整：

- **摄像头**：驾驶员、乘客和后视镜摄像头——位置、旋转、视野、偏航、俯仰。选择一个摄像头，即可在更改设置时通过它进行观察。
- **碰撞箱**和**悬架**：尺寸和中心、质量、重心、每个车轴（弹簧、减震器、车轮尺寸、驱动轴）。碰撞箱、摄像头和车轮均以 3D 形式绘制在公交车模型上。
- **小工具**：点击 3D 中的相机或灯光（或在列表中），然后拖动其 X/Y/Z 箭头来移动它。
- **添加**驾驶员、乘客和后视镜摄像头，并**复制**车灯（副本安装在另一侧）。
- **灯光**：模型的所有灯光，以 3D 标记，可切换以进行测试；移动和新增的灯光会写入`model.cfg`（带有`.bak`），然后将公交车放回原位以显示它们。
- **重新涂装**：从列表中切换巴士的外观；巴士将以新的涂装重新安装到位。
- 离开时，它会询问是否要更新`.bus`：`.bak`首先创建文件，文件保留其编码和行尾符，并且只重写更改的数字。

![地图上的巴士编辑模式：碰撞箱、车轴、摄像机以及模型上的所有灯光均以 3D 方式标记。](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="巴士编辑模式：摄像机列表、碰撞箱和悬挂系统">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="编辑时透过行车记录仪观看">
</p>

<a id="bus-picker-with-live-preview"></a>

### 带有实时预览的公交车拣货器

使用 openOMSI 构建的 3D 预览浏览所有巴士，重新涂装按游戏内分组，铰接式巴士包含两部分。

![带有 3D 预览和涂装列表的公交车选择器](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### 共同绘制地图（合作）

多人**同时**在各自的电脑上通过局域网或互联网（自动 Cloudflare 隧道，无需端口转发）编辑同一张地图。侧边栏 →**会话**→**创建房间**→**邀请**→ 复制代码；朋友们粘贴进去**使用代码加入**。

<a id="spline-creator-build-your-own-roads"></a>

### 样条曲线创建器（构建您自己的道路）

一个单独的工具（**工具 → Spline 创建器**可以从零开始或基于现有道路样条线创建新的`.sli`道路样条线：在 2D 中绘制横截面，在构建过程中以 3D 方式查看道路，分配纹理、车道和路径，并使用高度参考线（路缘石、路面）使轮廓与 OMSI 匹配。即使处理数百个轮廓和 4K 高清纹理（纹理在后台加载），它也能保持流畅运行，并提供深色、浅色和咖啡色主题。

![样条曲线创建器：2D 横截面、3D 预览和轮廓列表](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### 以谷歌3D为例

下载真实地点的 3D 建筑、树木和地形（例如 Google Earth），并将其与图块对齐显示，这样您就可以在绘制地图时追踪真实的街道和建筑物。透明度和高度可调，一键移除；不会将任何内容写入地图。

![谷歌3D模型在柏林-施潘道上空构建建筑，并与地图样条曲线对齐](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### 地图浏览器和地图合并

编辑器直接打开**地图浏览器**：显示所有已安装的地图及其图片、图块数量以及是否使用世界坐标。您可以从这里使用 OMSI 的模板创建新地图，或**将两张地图合并成一张新地图**（**地图 → 合并地图…**将第二张地图拖放到包含道路和铁路的图块预览图上并旋转，查看距离和重叠图块，选择桥梁图块（自动或点击），并匹配高度。对象、样条线、地形、入口点、线路、路线、行程和站点都会合并；原始地图不会被修改。

![地图浏览器：包含所有已安装的地图，以及创建地图和合并地图功能](docs/assets/screens/map-browser.jpg)

![合并地图：将第二张地图拖放到第一张地图旁边并旋转，连接图块和高度控件。](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### 还有更多

- **步行模式**（**F7**）：在地图上行走。Ctrl **+F7**可在步行状态下使用十字准星进行编辑。
- **移动时按住 Ctrl+Alt 键**(G) 可捕捉：对象或样条线捕捉到最近的 3D 顶点、边或面。
- **对于铺设在桥梁或其他道路上的样条线，请与下方样条线对齐**并**贴合下方表面**。
- **航拍**照片和谷歌 3D 也适用于经典地图：编辑器会首次询问地图在哪里。
- **地图打包器**：将地图及其所有使用的文件压缩成 zip 文件，可以选择不包含基础游戏和 Steam DLC。
- **样条线创建器**，带 3D 预览、`.o3d`网格编辑器、SLI →`.sco`烘焙。
- **支持 DirectX 12、Vulkan 或 OpenGL**，以及适用于 2 核/4 GB 电脑的**笔记本电脑模式。**
- **湿滑的道路**：下雨时，沥青路、鹅卵石路和人行道会变暗，映照出天空、太阳和路灯的光芒，雨停后它们会慢慢变干。
- 编辑器内的**街景视图。**
- 天空、天气、季节、雾和层叠的阴影；**自动更新**。

![工具菜单](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## 为什么选择 Feditor

| | Feditor OMSI 2 | 原版 OMSI 2 编辑器 |
|---|---|---|
| 价格 | **免费** | 它随游戏一起提供。 |
| 边开车边剪辑 | **是的**，openOMSI 模拟、驾驶座摄像头、后视镜 | 不（仅限游戏中） |
| 编辑过程中的人工智能交通 | **是的**：汽车、停放的汽车、按时刻表行驶的公交车 | 否 |
| 图形 | DirectX 12、Vulkan 或 OpenGL；级联阴影、MSAA、SMAA、雾效、天空和时间 | DirectX 9 |
| 低端笔记本电脑 | **笔记本电脑模式**：目标帧率为 60 fps，配置为 2 核处理器/4 GB 内存的电脑 | — |
| 性能 | 多线程流式传输，目标帧率为 60 fps，可视区域内包含多个图块 | 单线程 |
| 合作编辑 | **是的**（局域网或互联网） | 否 |
| 步行查看地图/步行编辑 | 是的 | 否 |
| 将地图及其依赖项打包 | 是的，不包括基础游戏/DLC内容 | 否 |
| 开源 | 是的 (AGPL-3.0) | 否 |

<a id="download-and-install"></a>

## 下载并安装

1. `Feditor-<version>.zip`从**[发布版本](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**（而非“源代码”）获取。
2. 将其解压缩到您可以写入的文件夹中，例如`C:\Games\Feditor`（避免`Program Files`）。
3. 跑步**`omsi_f4_viewer.exe`**。

无需安装其他任何程序：压缩包内含 Visual C++ 运行时环境、着色器、字体、样条曲线生成器和地图打包器（均自带 Python 代码）。在您保存地图之前，不会对您的 OMSI 2 安装进行任何修改。

如果 Windows SmartScreen 显示“Windows 已保护你的电脑”，请点击**“更多信息”→“仍然运行**”（任何未用付费证书签名的新程序都会出现这种情况）。

<a id="first-start"></a>

### 首次启动

1. 选择你的**OMSI 2 文件夹**（带有 . 的那个`Omsi.exe`）。系统会记住它。
2. 选择**地图**和**入口**点。
3. 选择**编辑**或**仅查看。按****Ctrl+S**保存。

提示：在编辑您重视的地图之前，请将其文件夹复制到`OMSI 2\maps`.

<a id="system-requirements"></a>

## 系统要求

> [!IMPORTANT]
> **Feditor 可以在配置一般的电脑上运行。**它的设计和模拟是针对配备 4GB 内存和集成显卡（AMD A6-9220C / Radeon R5）的双核笔记本电脑进行的。在这样的电脑上，它会自动开启**笔记本电脑模式。**

| | **最低配置**（笔记本电脑模式） | **推荐** | **理想之选**（大地图、驾驶、合作） |
|---|---|---|---|
| **操作系统** | Windows 10 64 位 | Windows 10/11 64 位 | Windows 11 64 位 |
| **CPU** | 2 核，1.6 GHz（AMD A6 / 英特尔赛扬 / 奔腾） | 4核（Ryzen 3 / 第八代酷睿i3） | 6核以上（Ryzen 5 / Core i5） |
| **内存** | 4 GB | 8 GB | 16 GB |
| **GPU** | 集成 DirectX 11 级驱动程序或 OpenGL 3.3（Radeon R5、Intel HD 4400+） | Vega 8–11 / 英特尔 Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 或更高版本 |
| **显存** | 共享 | 1 GB | 4 GB |
| **磁盘** | 350 MB 可用空间 + 您的 OMSI 2 | 固态硬盘 | 固态硬盘 |
| **屏幕** | 1366×768 | 1920×1080 | 1920×1080 或更高 |
| **预期性能** | 帧率约为 60 fps，视野范围 300 米，无阴影 | 60帧/秒，带阴影，1-2公里视野 | 所有设置开启的情况下，帧率超过 60fps |

- 必须**安装 OMSI 2 （Steam 或其他版本）：不包含 OMSI 2 文件。**
- **图形后端**— Feditor 会自动选择一个，如果失败则尝试下一个：**DirectX 12**（任何 DirectX 11 级 GPU：NVIDIA GTX 400+、AMD HD 7000 / RX、Intel HD 4400+）→ **Vulkan**（vkd3d-proton、Vulkan 1.1 驱动程序或更高版本）→ **OpenGL 3.3+** → **WARP**（软件，无需 GPU）。要强制指定一个，请使用以下命令：**图形**在启动器中列出，或使用此选项：`--gfx d3d12|vulkan|opengl|warp`。
- **笔记本电脑模式**在 ≤ 2 个核心或 ≤ 4.5 GB 内存（或更高配置）时开启`FEDITOR_PERF=laptop`：无阴影，256 像素纹理，可视半径最大 300 米，3D 渲染分辨率为 75%，界面清晰锐利。之后所做的任何更改都将保持不变。最低配置要求来自模拟（Vega 11 限制为 2 个核心），并非来自实际的 A6：请参阅[docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md)。
- 只有在进行网络合作、Google 3D 和更新检查时才需要互联网。

<a id="controls"></a>

## 控件

| 操作 | 键盘/鼠标 |
|---|---|
| 旋转摄像头 | 中键（按下滚轮）+拖动 |
| 缩放 | 右键 + 向上/向下拖动 |
| 到达某个点 | 右键点击地面 |
| 选择 | 左键单击 |
| 移动节点/对象 | **G**或小工具箭头 |
| 撤销/保存 | **Ctrl+Z** / **Ctrl+S** |
| 公交车视角 | **F1** 驾驶员视角 · **F2** 乘客视角 · **F3** 外部视图 · **F4** 查看地图 · **空格键** 标准相机 |
| 开车时隐藏路径 | **Shift+F3** |
| 步行模式 | **F7** |
| 用脚编辑 | **Ctrl+F7** |
| 故事模式的手机 | **Ctrl+T** |
| 所有快捷方式 | **工具 → 快捷键…** |

<a id="performance-reaching-60-fps"></a>

## 性能：达到 60 帧

选择质量较低的**设置 → 图形**它会一次性改变所有内容（[表格](README.md#one-settings-window)）。为了进行微调，在**设置 → 距离与加载**降低**图块半径**（1-2 用于编辑，3-4 用于驾驶），并提高**最小屏幕尺寸**；**设置 → 图形**降低**渲染比例**和**阴影距离**，对于显存较小的显卡，使用**256 像素的纹理限制。减少 AI 车辆的数量也有帮助（****设置 → 交通与巴士**）。

<a id="auto-update"></a>

## 自动更新

Feditor 启动时会检查 GitHub 上是否有新版本，如果有，会询问是否安装（即使没有网络连接或安装失败，它也会照常打开）：它会下载新版本，替换文件，然后重启。您的设置和地图不会被修改。要禁用此检查，请设置`FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### 用户计数器

自 1.41 版本起，Feditor 首次连接互联网打开时，会从该仓库下载一个小型文本文件，每个 Windows 用户下载一次。GitHub 会显示该文件的下载次数，从而统计用户数量。下载过程中不会创建任何标识符，也不会发送任何关于您、您的电脑或地图的信息；GitHub 会像检查更新时一样，获取您的 IP 地址。为了避免被计入下载次数，请`FEDITOR_NO_COUNT=1`在首次打开 Feditor 前设置环境变量。

<a id="faq"></a>

## 常见问题解答

**免费吗？**是的——免费，无广告，无需注册，开源（AGPL-3.0）。没有付费版本。

**我需要 OMSI 2 吗？**是的，Feditor 会读取您的 OMSI 2 安装目录。它不会包含或下载 OMSI 内容。

编辑过的地图在 OMSI 2**中还能用吗？**是的，Feditor 会保存原始格式（`.map`，，，`.sli`… ）。`.sco``global.cfg`

**它取代了OMSI 2编辑器吗？**它是OMSI 2编辑器的补充：你可以在同一张地图上同时使用两者。

**我的旧笔记本电脑能运行吗？**应该可以：请查看[系统要求](#system-requirements)。在双核/4GB内存的电脑上，笔记本电脑模式会自动开启。

**Linux/Mac？**官方不支持（仅限Windows）。在Linux上，或许可以使用Proton/Wine + VKD3D运行，但无法保证一定能运行。

**我的显卡不支持 DirectX 12。DirectX** 11 级别的显卡可以正常工作。如果 DirectX 12 失败，Feditor 会依次重启，先使用 Vulkan，然后是 OpenGL，最后是 WARP。可以通过在 exe 文件旁边添加 `--directx12` `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`、`FEDITOR_GFX``--directx12` 或 `--directx12`来强制使用其中一种模式。`gfx_backend.txt`

**它有病毒吗？**没有。完整的源代码都在这里，压缩包就是从源代码创建的。有些杀毒软件会不信任新的未签名程序；你可以在[VirusTotal](https://www.virustotal.com/)上检查这个压缩包。

<a id="common-problems"></a>

## 常见问题

| 问题 | 修复 |
|---|---|
| 无法启动/立即关闭 | **将所有文件**解压缩（不要直接从压缩包内运行）到一个你可以写入的文件夹中。检查exe 文件旁边的复选框`logfile.log`。`crash_report.txt` |
| 每次都要求提供 OMSI 2 文件夹 | 编辑器文件夹必须是可写的（不在`Program Files`）。 |
| 灰色物体 | 它们的纹理还在加载中：请稍等片刻。 |
| 低帧率 | 查看[性能](#performance-reaching-60-fps)并更新您的 GPU 驱动程序。 |
| 朋友无法加入 | 使用**Online (internet)**如果你们不在同一网络上；双方都必须允许网络访问。 |

发现 bug 了吗？请使用以下方式提交[issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues)`logfile.log`：，如果存在 bug，请提交 issue `crash_report.txt`。

<a id="building-from-source"></a>

## 从源代码编译

您需要安装 Visual Studio 2022（或构建工具），并启用“C++ 桌面开发”主题；[CMake](https://cmake.org/) 3.24+；[vcpkg](https://github.com/microsoft/vcpkg)`glfw3` （x64-windows），并安装以下软件包：[此处应列出软件包名称`imgui[glfw-binding,dx12-binding,win32-binding]`]。您还需要[Rust](https://rustup.rs/)来编译 openOMSI。要获取发布版 zip 文件，请安装 Python 3 `pip install pyinstaller pygame moderngl Pillow`。

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat`将 Feditor 的更改应用到 openOMSI（`patches/openOMSI-feditor.patch`，参见[patches/README.md](patches/README.md)）；未应用这些更改构建的 DLL 会以不同的方式驱动 AI 流量。程序最终会运行`build\Release\omsi_f4_viewer.exe`。对于发布版本`build_tools.ps1`，则`package_release.ps1`运行（构建`dist\Feditor-<version>.zip`）。

<a id="the-story-behind-feditor"></a>

## Feditor背后的故事

我叫**菲利克斯**，来自**阿根廷**。

OMSI陪伴了我人生中的重要阶段。在那些艰难的时刻，坐进驾驶室，在雨夜里驾驶着赛车，挡风玻璃上挂着雨滴，每到一个站点停下来，这都能让我清醒头脑，喘口气。对我而言，它从来不只是“一款游戏”：它是一个可以让我回归的港湾。

开车的时候，我总想着同一件事：**制作自己的地图**。我熟悉的城市街道，那些我烂熟于心的线路。但是为OMSI制作地图很难——官方编辑器老旧、运行缓慢，而且你必须关闭编辑器再重新打开游戏才能测试你制作的内容。很多有绝妙想法的人，在完成第一条街道之前就放弃了。

**Feditor 是我回馈 OMSI 的方式**：它是一款让地图创作更轻松、更快捷、更有趣的工具，适合所有人使用——从第一次打开编辑器的新手到经验丰富的地图制作者，他们已经为我们贡献了许多作品。如果它能帮助哪怕一个人完成他们梦寐以求的地图，那就值了。

<a id="thanks-and-inspiration"></a>

## 谢谢和灵感

- **mmiki26**开发的**[nEditor](https://neditor.eu/en)**是一款适用于 OMSI 2 的现代化地图编辑器，也是**我最大的灵感来源**。我非常欣赏它的开发成果：它让 OMSI 地图编辑器重焕新生。如果您正在寻找 OMSI 2 地图编辑器，不妨也了解一下 nEditor。Feditor 是一个独立项目，与 nEditor 无关。
- **[MR Software](https://www.omnibussimulator.de/)**（Marcel Kuhnt 和 Rüdiger Hülsmann）——感谢他们创建了 OMSI，并使其多年来保持开放的修改功能。
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — OMSI 2 公交车和地图的免费开源模拟器。
- **[openMapper——](https://github.com/turbo-devv/openMapper)**一款简单、开放的 openOMSI 地图编辑器。
- **[OpenAgus——](https://github.com/agustinrichettajuan-collab/OpenAgus)**一款基于 openMapper 的编辑器，为布宜诺斯艾利斯的街道提供了许多创意。
- **Blender 和工具社区**，让成千上万的人能够创作内容：**[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)**（space928，导入/导出`.o3d`，`.sco`以及`.cfg`），**[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)**（Road-hog123），**MichauSto**的**O3D 模型导出器**，以及**[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)**（pietr26）。
- OMSI 社区（OMSI WebDisk、strefa-omsi、Steam Workshop、西班牙语社区等等）的**每一位地图制作者、模组制作者、重绘者和测试者：你们是 OMSI 至今仍然存活的原因。**

<a id="support-feditor"></a>

## 支持 Feditor

Feditor 是免费的，而且会一直免费。如果它能帮你节省数小时的工作时间，并且你想帮助我继续改进它：

- **Cafecito（阿根廷，比索）：** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi（其他国家/地区）：** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal：** [paypal.me/FeditorOMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **币安：** [在币安应用程序中打开](https://app.binance.com/uni-qr/Um8uXgfH)或扫描第一个二维码
- **USDT 仅限在 BNB 智能链 (BEP20) 网络上使用** `0xad7f264961124e760a873b073956458adb279020`（第二个代码）。通过其他网络发送的 USDT 可能会丢失。

<img src="docs/assets/donate-binance.png" width="160" alt="币安二维码"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 地址二维码">

捐赠是自愿的，不会解锁任何功能：所有人都使用相同的编辑器。谢谢！

<a id="contact-and-suggestions"></a>

## 联系方式和建议

想法、建议、您认为缺失的功能，或者只是打个招呼——我都会阅读：

- **Discord：** [加入 Feditor 服务器](https://discord.gg/9TWQfXzUXG)——发布公告、寻求帮助、提出建议以及分享你的地图
- **OMSI WebDisk：** [Feditor 的页面](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **电子邮件：** [felixayram33@gmail.com](mailto:felixayram33@gmail.com)（也可在编辑器中输入：）**帮助 → 建议与联系**)
- **Instagram：** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn：** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Bug：**请提交[问题](https://github.com/FelixAyram/Feditor-OMSI-2/issues)并附上`logfile.log`附件。

如果您觉得 Feditor 对您有用，在 GitHub 上给它点个星标可以帮助更多 OMSI 社区成员找到它。

交通车辆基于[Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky)的模型（[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)），并针对 Feditor 进行了修改；完整列表在`assets/own_cars/creditos.txt`。

<a id="license"></a>

## 许可

**名称、徽标和版权归**作者所有，作者要求您在重新使用代码或其逻辑之前与作者联系：请参阅`NOTICE.md`和`AGENTS.md`。

Feditor 是根据**GNU Affero 通用公共许可证 v3.0 发布的****自由软件**（参见 [此处应插入 GNU Affero 通用公共许可证 v3.0的说明]）。它使用 openOMSI (AGPL-3.0) 作为子模块；第三方组件及其许可证列于 [此处应插入相关文档] 。`LICENSE``NOTICE.md`

OMSI 和 OMSI 2 是 MR Software / Aerosoft 的商标。Feditor 是一个独立的社区项目，与上述公司没有任何关联，也未获得其认可。

<div align="center">

**由阿根廷的Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))制作

[网站](https://felixayram.github.io/Feditor-OMSI-2/)·[下载](https://github.com/FelixAyram/Feditor-OMSI-2/releases)·[问题](https://github.com/FelixAyram/Feditor-OMSI-2/issues)· [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor 로고" width="96">

# Feditor OMSI 2

**OMSI 2 맵을 편집하면서 동시에 버스를 운전해 보세요.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · **한국어**

### [Windows용 다운로드](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/ko/#video"><img src="docs/assets/video/install-en-play.jpg" alt="동영상: Feditor 다운로드 및 설치 방법" width="640"></a>

**[▶ 동영상: Feditor 다운로드 및 설치 방법](https://felixayram.github.io/Feditor-OMSI-2/ko/#video)**

[웹사이트](https://felixayram.github.io/Feditor-OMSI-2/ko/) · [디스코드](https://discord.gg/9TWQfXzUXG) · [웹디스크](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [가이드](https://felixayram.github.io/Feditor-OMSI-2/ko/#guides) · [버그 신고](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [지원](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Feditor 창: OMSI 2의 도시가 3D 보기로 표시되고 그 주변에 편집 패널이 있습니다." width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Feditor가 모두를 위해 더 나은 서비스가 될 수 있도록 도와주세요 ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor는 무료 오픈 소스 소프트웨어이며, 앞으로도 그럴 것입니다. Feditor 덕분에 시간을 많이 절약할 수 있다면, 커피 한 잔 값 정도만 지불해도 Feditor의 지속적인 발전에 도움이 됩니다. [그 외에도 도움을 줄 수 있는 방법들이 있습니다.](#support-feditor)

<a id="top-supporters"></a>

### 최고 지지자

Feditor를 계속 운영해 주셔서 감사합니다.

| | 후원자 | 금액 | 프로젝트 / 웹 |
|:---:|:---|---:|:---:|
| 🥇 | **펠릭스의 어머니** ❤️<br><sub>Claude Max용 ㅎㅎ, 2026년 크리스마스</sub> | **100 USD** | 없음 |
| 🥈 | **Hristofor**<br><sub>Ko-fi</sub> | **5 USD** | 없음 |

</div>

> **새로운 기능: OMSI 2와 Proton Bus 시뮬레이터 간의 맵 변환이 양방향으로 가능합니다.** OMSI 맵을 Proton Bus 시뮬레이터로 가져와 거리, 버스 노선, 버스 정류장, 사람, 교통 상황 등을 그대로 유지하거나, Proton 맵을 OMSI로 가져와 지형을 편집할 수 있습니다. [새로운 기능을 확인해 보세요.](README.md#new-in-146)

Feditor는 OMSI 2용 무료 오픈 소스 맵 편집기입니다. 맵을 있는 그대로 열고 원래 형식으로 다시 저장할 수 있습니다. 편집기가 열려 있는 동안 설치된 버스를 맵에 배치하고 운전해 볼 수 있으며, 도로를 이동시킨 후 바로 버스가 그 위를 지나갈 수도 있습니다.

광고도 없고, 계정도 필요 없고, 유료 버전도 없습니다. Windows 10 또는 11과 OMSI 2 사본이 필요합니다. 공식 다운로드는 [릴리스](https://github.com/FelixAyram/Feditor-OMSI-2/releases) 페이지에서만 가능합니다.

**이 페이지 내용:** [1.50 버전의 새로운 기능](#new-in-150) · [할 수 있는 작업](#what-you-can-do) · [설치](#download-and-install) · [요구 사항](#system-requirements) · [제어 기능](#controls) · [성능](#performance-reaching-60-fps) · [자주 묻는 질문(FAQ)](#faq) · [소스 코드 컴파일](#building-from-source)

---

<a id="new-in-150"></a>

## 1.50 버전의 새로운 기능

- **창작마당.** Feditor 안에서 버스를 내려받고 생성한 노선을 공유하세요. 첫 버스는 선물입니다: 천연가스 King Long XMQ6127G.
- **안드로이드용 Feditor.** 휴대폰에 복사한 OMSI 2 파일로 맵을 열고, 편집하고, 만들고, 운전하세요.
- **더 나은 도로와 교차로.** 차선이 이어지고 연석이 매끄러워졌으며 차선을 가로막는 벽이 크게 줄었습니다. 이미 만든 맵에 노선을 추가할 수 있습니다.
- **살아 있는 거리.** 새, 개, 낙엽과 쓰레기가 생겼고 공중에 뜬 사람은 훨씬 줄었습니다.
- **3D 홍콩.** 생성된 맵에 Open3Dhk의 실제 건물을 쓸 수 있습니다. KF8311 님의 기여입니다.

<a id="new-in-149"></a>

## 1.49 버전의 새로운 기능

- **지도 위의 나만의 이야기.** 걸어 다니고, 휴대폰으로 일을 받고, 자동차나 오토바이를 부르고, 택시를 잡거나 버스를 타세요. 집을 사서 들어가 요리하고 자고 방을 칠할 수 있습니다.
- **더 나아진 생성 도로.** 각 도로는 측정된 하나의 폭을 유지하고, 급커브는 긴 버스가 지날 공간을 주며, Feditor가 버스 베이를 제안합니다. 클릭으로 수락하세요.
- **내 AI 연결(MCP).** 지도, 집, 세부 요소를 만들고 사진을 찍고 시운전할 수 있습니다. 기본은 꺼짐이며 변경은 승인을 기다립니다.
- **함께 온라인 플레이(실험적).** 새로운 세션 화면과 휴대폰 메시지. 상대의 버스가 없으면 그 형태가 보입니다.
- **맵과 버스 변환.** OMSI 2와 Proton Bus 사이의 맵과 버스, 양방향.

<a id="new-in-148"></a>

## 1.48 버전의 새로운 기능

**단 몇 번의 클릭으로 도시 전체를 만들어 보세요.** 장소나 버스 노선을 선택하면 Feditor가 공개 데이터를 기반으로 OMSI 2 및 Proton Bus Simulator용 거리, 건물, 역, 상점 및 교통 시스템을 구축합니다.

- **지하철:** 새로운 지도에는 터널, 역, 계단, 승강장에 있는 사람들, 그리고 달리는 열차가 표시되어 있습니다.
- **철도역:** 지붕이 있는 승강장과 역명판, 역 건물, 건널목 및 보행자용 지하도.
- **상점, 모퉁이, 주유소:** 상점 유형별 쇼윈도와 차양, 테이블, 키오스크, 우편함; 주유 펌프, 조명이 켜진 캐노피, 가격표가 있는 주유소(브랜드 이름은 없음).
- **거리:** 넓은 대로가 더 이상 좁게 그려지지 않았고, 신호등, 정지 표지판, 가로등은 각 나라에서 사용하는 것과 비슷하게 생겼으며, 전차 기둥은 더 이상 교차로 한가운데에 서 있지 않습니다.
- **지형:** 유럽 이외 지역의 지형, 옹벽, 울타리 및 경사면 포함.
- **나중에 계속:** 지도를 만드는 도중에 작업이 중단되더라도 다음에 Feditor를 열 때 이어서 작업할 수 있습니다. 지도를 확장할 때는 드래그하여 여러 영역을 선택하거나 버튼을 눌러 모든 영역을 선택할 수 있습니다.
- **도우미(도구 메뉴):** "이 거리 양쪽에 나무를 심어" 또는 "이 도시 블록을 주택으로 채워"라고 입력하고 지도에서 변경 사항을 확인한 후 적용하세요. 인터넷 연결 없이 영어, 스페인어, 포르투갈어, 독일어로 작동합니다.
- **AI 연결(MCP):** 사용자가 직접 만든 AI 프로그램을 지도에 연결하여 변경 사항을 제안할 수 있습니다. 사용자가 직접 활성화하기 전까지는 작동하지 않으며, PC 내에서만 실행되고, 사용자가 별도로 허용하지 않는 한 모든 변경 사항은 "적용" 버튼을 눌러야 합니다. Ctrl+Z 키를 누르면 변경 사항을 되돌릴 수 있습니다.
- **Proton Bus와 OMSI 게임 간 버스 모델 변환이 가능합니다.** Proton Bus 창의 "버스" 탭에서 변환할 수 있습니다. 각 버스의 화면과 일부 버튼은 변환되지 않았습니다. 다른 사람이 만든 버스 모델을 게시하기 전에 반드시 원작자에게 허가를 받으세요.
- **차량 팩(선택 사항):** 이제 쓰레기 수거차, 구급차, 순찰차, 택시, 견인차를 비롯해 지하철, 기차, 트롤리버스, 버스트램 등 37가지 브랜드 없는 차량이 추가되었습니다. L 키를 누르면 헤드라이트가 켜집니다.
- **유리창에 맺힌 비와 눈:** 버스 창문에 맺힌 물방울과 눈, 그것들을 닦아내는 와이퍼, 김 서린 창문, 그리고 거리를 비추는 물웅덩이.
- **운전:** 버스가 더 이상 존재하지 않는 구멍에 빠지거나 지도가 로드되는 동안 튀는 현상이 발생하지 않으며, 노선은 방향별로 나열되고 노선 변형은 별도로 표시됩니다.
- **교통 상황:** 더 이상 차들이 갑자기 눈앞에서 사라지지 않고, 연결 버스의 뒷부분을 잘 지켜주며, 차량이 많을 때도 편집 화면이 덜 멈춥니다.
- **스플라인 생성기:** WASD 키를 누른 카메라로 결과를 확인하면서 도로 또는 트랙을 모델링할 수 있으며, 실행 취소 및 다시 실행 기능이 제공됩니다. 오브젝트의 텍스처는 저장하기 전에 변경하고 미리 볼 수 있습니다.
- **다른 문자로 된 기호:** Windows 언어에 맞지 않는 텍스트는 그대로 저장됩니다.
- **더 많은 카드에서 Vulkan 지원:** Feditor는 카드가 지원하는 Vulkan 버전을 자동으로 찾아 기억합니다.

차량 팩을 설치하면 Feditor가 해당 차량 파일을 OMSI 2 폴더에 복사합니다. 기존 파일을 덮어쓰지는 않습니다. 이전 버전으로 제작된 맵은 변경 사항을 적용하려면 업데이트하거나 다시 생성해야 합니다.

이전 버전의 모든 소식은 [영어 README](README.md#new-in-147) 파일에 있습니다.

<a id="what-you-can-do"></a>

## 당신이 할 수 있는 일

<a id="drive-a-bus-inside-the-editor"></a>

### 편집자 안에서 버스를 운전하세요

OMSI 2 설치 파일에서 원하는 버스를 선택하여 지도에 배치하고 운전해 보세요. 엔진, 변속기, 사운드, 물리 엔진, 스크립트까지 모두 포함되어 있습니다. 에디터는 항상 열려 있으므로 버스가 운행 중일 때도 스플라인을 선택하거나, 오브젝트를 이동하거나, 시간대를 변경할 수 있습니다.

- 버스 자체에서 **운전석에 설치된 OMSI 카메라**`.bus` (F1 키: 운전석, F2 키: 승객석, F3 키: 외부 시점, F4 키: 지도 자유 보기)를 사용하고, 마우스로 고개를 돌릴 수 있으며, OMSI처럼 정밀하게 확대/축소할 수 있습니다.
- openOMSI처럼 렌더링된 **작동하는 미러입니다.**
- **낮과 밤**: 헤드라이트, 실내등, 대시보드 조명이 게임에서처럼 켜집니다.
- 정지하고 **F7** 키를 누른 다음 버스에서 내려 걸어가세요. 다른 물건처럼 버스를 움직일 수 있습니다. 다시 **F7 키를** 누르면 버스에 탑승합니다.
- **자동 운전**: 인공지능(AI)이 정류장, 신호등 등 모든 것을 처리하며 버스를 운전하도록 하세요.

![교통 체증 중에 버스 운전석에서 바라본 풍경으로, 왼쪽 사이드미러를 통해 뒤쪽 도로가 보인다.](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="버스 운전석에서 바라본 야경">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="밤에 불이 켜진 주유소 옆을 지나가는 버스">
</p>

<a id="watch-the-traffic-flow"></a>

### 교통 흐름을 살펴보세요

AI 차량과 시간표 기반 AI 버스가 에디터가 열린 상태에서 지도를 주행합니다. 교차로, 차선 또는 신호등 프로그램이 제대로 작동하는지 바로 확인할 수 있습니다. AI 차량을 클릭하여 점검하거나 제거할 수 있고, 주차된 차량을 클릭하여 주차장을 선택할 수 있으며, 시간표에 따라 운행되는 버스를 따라가거나 인계받을 수 있습니다.**Tools → AI buses (timetable)**오토바이, 자전거, 전기 스쿠터가 그 사이를 지나다니고, 자동차들은 추월하고 길가에 주차합니다.

<a id="edit-roads-objects-and-paths"></a>

### 도로, 사물 및 경로를 편집하세요

- **스플라인(`.sli`)**: 기즈모를 사용하여 도로를 이동, 회전, 연결 및 재조정합니다. 끝단에 따라 경사, 기울기 및 비틀림을 적용할 수 있습니다. 상단에 그려진 자동차 및 보행자 차선을 참조하십시오.
- **객체(`.sco`)**: 객체를 선택하면 메시, 텍스처 및 LOD를 볼 수 있습니다. 이동, 회전, 복사, 모든 복사본을 한 번에 교체, 프리팹 배치가 가능합니다.
- **경로 편집기**: 실시간 와이어프레임을 사용하여 객체의 AI 경로를 제자리에서 편집할 수 있습니다. *AA는* 차선 사이의 간격을 자동으로 채웁니다.
- **경로 화살표** (**도구 → 경로 화살표**): 게임 내 화살표를 경로를 따라 배치하거나, 변경하거나, 제거합니다.
- 타일, 지형, 진입점, 선로 및 시간표, 역, 신호, 주차장; 실행 취소(**Ctrl+Z**) 및 저장(**Ctrl+S**)을 원래 OMSI 2 형식으로 할 수 있습니다.

![도로 스플라인 편집: 측면 패널에서 기즈모, 차선 화살표 및 스플라인의 형상을 편집할 수 있습니다.](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="에디터에서 선택된 건물">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="선로 및 시간표 패널">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### 버스 편집 (도구 → 버스 편집)

지도에 버스가 표시되면, 지도를 열어보세요.**버스**실행 중에 탭을 눌러 조정하세요.

- **카메라**: 운전석, 조수석, 사이드미러 카메라의 위치, 회전축, 시야각, 요각, 피치를 조절할 수 있습니다. 원하는 카메라를 선택하면 해당 카메라를 통해 주변을 볼 수 있습니다.
- **충돌 박스** 및 **서스펜션**: 크기 및 중심, 질량, 무게중심, 각 차축(스프링, 댐퍼, 휠 크기, 구동 차축). 박스, 카메라 및 휠은 버스에 3D로 그려집니다.
- **장치**: 3D 화면(또는 목록)에서 카메라나 조명을 클릭하고 X/Y/Z 화살표를 드래그하여 이동하세요.
- **운전석, 조수석 및 사이드미러 카메라를 추가하고**, 조명을 **복제합니다** (복사본은 반대쪽에 설치됩니다).
- **조명**: 모델의 모든 조명은 3D로 표시되어 있으며 테스트를 위해 켜고 끌 수 있습니다. 조명을 이동하거나 새 조명을 추가하면 `model.cfg`(따옴표로 `.bak`) 파일에 기록되고, 버스를 원래 위치로 되돌려 놓으면 조명이 표시됩니다.
- **재도색**: 목록에서 버스의 외형을 변경하면 새 도색으로 버스가 다시 제자리에 적용됩니다.
- 종료할 때 업데이트할지 여부를 묻습니다 `.bus`. 먼저 a가 `.bak`생성되고 파일은 인코딩과 줄 바꿈을 유지한 채 변경된 숫자만 다시 기록됩니다.

![지도상의 버스 편집 모드: 충돌 영역, 차축, 카메라 및 모델의 모든 조명이 3D로 표시됩니다.](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="버스 편집 모드: 카메라 목록, 충돌 영역 및 서스펜션">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="편집하는 동안 운전석 카메라 시점으로 보고 있습니다.">
</p>

<a id="bus-picker-with-live-preview"></a>

### 실시간 미리보기가 가능한 버스 선택기

openOMSI로 제작된 3D 미리보기를 통해 모든 버스를 살펴보세요. 게임 내처럼 도색이 그룹화되어 있으며, 굴절 버스는 양쪽 차체 모두 표시됩니다.

![3D 미리보기 및 재도색 목록을 제공하는 버스 선택 도구](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### 함께 지도를 만들어 보세요 (협동 모드)

여러 사람이 각자 자신의 PC에서 LAN 또는 인터넷(Cloudflare 자동 터널링, 포트 포워딩 필요 없음)을 통해 **동시에 동일한 지도를 편집할 수 있습니다. 측면 패널 →****세션**→**방 만들기**→**초대**→ 코드를 복사하고, 친구들이 붙여넣도록 하세요.**코드로 참가**.

<a id="spline-creator-build-your-own-roads"></a>

### 스플라인 생성기 (나만의 도로 만들기)

별도의 도구 (**도구 → 스플라인 생성기**새로운 도로 스플라인을 처음부터 만들 `.sli`거나 기존 스플라인을 기반으로 만들 수 있습니다. 2D로 단면을 그리고, 도로를 건설하는 동안 3D로 도로를 확인하고, 텍스처, 차선 및 경로를 지정하고, 높이 가이드(연석, 포장)를 사용하여 OMSI와 일치하는 프로필을 만들 수 있습니다. 수백 개의 프로필과 고화질 4K 텍스처(백그라운드에서 로드됨)를 사용해도 부드러운 화면을 유지하며, 다크, 라이트, 커피 테마를 제공합니다.

![스플라인 생성기: 2D 단면도, 3D 미리보기 및 프로파일 목록](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### 구글 3D를 참고 자료로 활용하세요.

실제 장소의 3D 건물, 나무, 지형(예: Google Earth)을 다운로드하여 타일에 맞춰 표시하면 지도를 만들면서 실제 거리와 건물을 따라 그릴 수 있습니다. 투명도와 높이를 조절할 수 있고, 한 번의 클릭으로 제거할 수 있으며, 지도에는 아무것도 기록되지 않습니다.

![구글 지도의 스플라인에 맞춰 베를린-슈판다우 지역의 건물들을 3D로 구현했습니다.](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### 지도 브라우저 및 지도 병합

편집기를 실행하면 **지도 브라우저가** 바로 열립니다 . 설치된 모든 지도와 해당 지도의 이미지, 타일 개수, 그리고 세계 좌표 사용 여부가 표시됩니다. 여기에서 OMSI 템플릿을 사용하여 새 지도를 만들거나 **두 개의 지도를 병합하여 새 지도를 만들** 수 있습니다 .**맵 → 맵 병합…**두 번째 지도를 도로와 철도가 표시된 타일 미리보기 위로 드래그하여 회전시키고, 거리와 겹치는 타일을 확인한 다음, 다리 타일을 선택(자동 또는 클릭)하고 높이를 맞춥니다. 객체, 스플라인, 지형, 진입점, 선, 경로, 여정 및 정류장이 병합됩니다. 원본 지도는 변경되지 않습니다.

![지도 브라우저: 설치된 모든 지도와 함께 지도 생성 및 지도 병합 기능을 제공합니다.](docs/assets/screens/map-browser.jpg)

![지도 병합: 두 번째 지도를 첫 번째 지도 옆으로 끌어다 놓고 회전시킨 후, 브리지 타일과 높이 조절 기능을 사용합니다.](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### 그리고 더 많은 것들

- **걷기 모드** (**F7**): 지도를 걸어갑니다. **Ctrl+F7을** 누르면 조준선이 표시되면서 걸어가면서 편집할 수 있습니다.
- **Ctrl+Alt 키를 누른** 상태에서 이동(G)하면 객체 또는 스플라인이 가장 가까운 3D 정점, 모서리 또는 면에 스냅됩니다.
- 다리나 기타 도로 위에 설치된 스플라인의 경우 , **아래쪽 스플라인에 맞춰 정렬** 하고 **아래쪽 표면에 맞춥니다.**
- **항공** 사진과 구글 3D를 기존 지도에도 적용할 수 있습니다. 편집자는 지도가 어디에 있는지 처음으로 묻습니다.
- **Map packer**: 맵에 사용된 모든 구성 요소를 압축합니다. 선택적으로 기본 게임과 Steam DLC는 제외할 수 있습니다.
- **3D 미리보기 기능이 있는 스플라인 생성기**, `.o3d`메시 편집기, SLI → `.sco`베이킹.
- **DirectX 12, Vulkan 또는 OpenGL을** 지원하며, 2코어/4GB PC용 **노트북 모드 도 제공합니다.**
- **젖은 도로**: 비가 내리면 아스팔트, 자갈, 보도가 어두워지고 하늘, 태양, 가로등을 반사하며, 비가 그치면 천천히 마릅니다.
- 편집기 내에서 **스트리트 뷰를 볼 수 있습니다.**
- 하늘, 날씨, 계절, 안개, 겹겹이 드리워진 그림자; **자동 업데이트**.

![도구 메뉴](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Feditor를 사용하는 이유

| | Feditor OMSI 2 | 오리지널 OMSI 2 에디터 |
|---|---|---|
| 가격 | **무료** | 게임에 포함되어 있습니다. |
| 편집하면서 버스를 운전하세요 | **네**, openOMSI 시뮬레이션, 운전석 카메라, 백미러 등이 있습니다. | 아니요 (게임 내에서만 해당) |
| 편집 중 AI 트래픽 | **네**: 자동차, 주차된 차량, 시간표 버스 | 아니요 |
| 그래픽 | DirectX 12, Vulkan 또는 OpenGL 지원; 계단식 그림자, MSAA, SMAA, 안개, 하늘 및 시간대 효과 | DirectX 9 |
| 저사양 노트북 | **노트북 모드**: 2코어/4GB PC에서 60fps 목표 | — |
| 성능 | 멀티스레드 스트리밍, 여러 타일을 화면에 표시한 상태에서 초당 60프레임을 목표로 합니다. | 단일 스레드 |
| 협동 편집 | **예** (LAN 또는 인터넷) | 아니요 |
| 지도를 걸어 다니며 편집하기 | 예 | 아니요 |
| 맵과 해당 종속성을 함께 패키징합니다. | 네, 기본 게임/DLC 콘텐츠 없이 가능합니다. | 아니요 |
| 오픈 소스 | 예 (AGPL-3.0) | 아니요 |

<a id="download-and-install"></a>

## 다운로드 및 설치

1. **[릴리스](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**`Feditor-<version>.zip` 에서 가져오세요 (소스 코드가 아닙니다).
2. 쓰기 권한이 있는 폴더에 압축을 푸세요(예: `C:\Games\Feditor`(아님, `Program Files`)).
3. 달리다 **`omsi_f4_viewer.exe`**.

추가로 설치할 것이 없습니다. 압축 파일에는 Visual C++ 런타임, 셰이더, 글꼴, 스플라인 생성기 및 맵 패커와 각각의 Python 코드가 포함되어 있습니다. 맵을 저장하기 전까지는 OMSI 2 설치 파일이 변경되지 않습니다.

Windows SmartScreen에 "Windows에서 PC를 보호했습니다"라는 메시지가 표시되면 " **자세히 보기" → "그래도 실행"을** 클릭하세요 (유료 인증서로 서명되지 않은 새 프로그램을 설치할 때 발생하는 현상입니다).

<a id="first-start"></a>

### 첫 시작

1. **OMSI 2 폴더** (이름이 있는 폴더 )를 선택하세요 `Omsi.exe`. 선택한 폴더는 기억됩니다.
2. **지도를** 하나 고르고 **진입 지점을** 정 하세요.
3. **편집** 또는 **보기 전용을** 선택하세요 . **Ctrl+S** 를 눌러 저장하세요.

팁: 소중한 지도를 편집하기 전에 해당 폴더를 복사해 두세요 `OMSI 2\maps`.

<a id="system-requirements"></a>

## 시스템 요구 사항

> [!IMPORTANT]
> **Feditor는 사양이 낮은 PC에서도 실행됩니다.** 4GB RAM과 내장 그래픽(AMD A6-9220C / Radeon R5)을 탑재한 2코어 노트북을 기준으로 설계 및 시뮬레이션되었습니다. 이러한 사양의 PC에서는 자동으로 **노트북 모드 로 전환됩니다.**

| | **최소값** (랩톱 모드) | **추천** | **이상적인 환경** (큰 지도, 운전, 협동 플레이) |
|---|---|---|---|
| **OS** | 윈도우 10 64비트 | 윈도우 10/11 64비트 | Windows 11 64비트 |
| **CPU** | 2코어, 1.6GHz (AMD A6 / 인텔 셀러론 / 펜티엄) | 4코어 (라이젠 3 / 코어 i3 8세대) | 6개 이상의 코어(라이젠 5 / 코어 i5) |
| **램** | 4GB | 8GB | 16GB |
| **GPU** | DirectX 11급 드라이버 또는 OpenGL 3.3과 통합됨 (Radeon R5, Intel HD 4400 이상) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 이상 |
| **VRAM** | 공유됨 | 1GB | 4GB |
| **디스크** | 350MB 무료 용량 + OMSI 2 | SSD | SSD |
| **화면** | 1366×768 | 1920×1080 | 1920×1080 이상 |
| **예상 성능** | 그림자 없이 300m 시야각에서 초당 약 60프레임 | 그림자 포함 초당 60프레임, 시야 거리 1~2km | 모든 설정을 켜도 60fps 이상 나옵니다. |

- **OMSI 2가 설치되어** 있어야 합니다(Steam 또는 다른 버전). OMSI 2 파일은 포함되어 있지 않습니다.
- **그래픽 백엔드** — Feditor는 자동으로 하나를 선택하고 실패하면 다음 백엔드를 시도합니다. **DirectX 12** (DirectX 11급 GPU: NVIDIA GTX 400+, AMD HD 7000/RX, Intel HD 4400+) → **Vulkan** (vkd3d-proton, Vulkan 1.1 드라이버 이상) → **OpenGL 3.3+** → **WARP** (소프트웨어, GPU 불필요). 특정 백엔드를 강제로 선택하려면 다음 명령어를 사용하세요.**그래픽**런처의 목록 또는 다음 옵션을 사용하세요 `--gfx d3d12|vulkan|opengl|warp`.
- **노트북 모드는** 코어가 2개 이하이거나 RAM이 4.5GB 이하일 때 활성화됩니다 `FEDITOR_PERF=laptop`. 그림자는 표시되지 않고, 텍스처는 256픽셀이며, 시야 반경은 최대 300m입니다. 3D 그래픽은 75% 해상도로 렌더링되지만 UI는 선명하게 유지됩니다. 이후에 설정을 변경하면 변경된 설정이 유지됩니다. 최소 사양은 실제 A6 프로세서가 아닌 시뮬레이션(Vega 11을 2개 코어로 제한)을 기반으로 합니다. 자세한 내용은 [docs/GFX_BACKENDS.md를](docs/GFX_BACKENDS.md) 참조하십시오.
- 인터넷은 인터넷을 통한 협동 플레이, Google 3D 및 업데이트 확인을 위해서만 필요합니다.

<a id="controls"></a>

## 컨트롤

| 액션 | 키/마우스 |
|---|---|
| 카메라를 회전하세요 | 가운데 버튼(휠을 누르세요) + 드래그 |
| 확대 | 마우스 오른쪽 버튼을 누른 상태에서 위/아래로 드래그하세요. |
| 한 지점으로 가세요 | 땅을 마우스 오른쪽 버튼으로 클릭하세요 |
| 선택 | 왼쪽 클릭 |
| 노드/객체 이동 | **G** 또는 기즈모 화살표 |
| 실행 취소/저장 | **Ctrl+Z** / **Ctrl+S** |
| 버스 뷰 | **F1** 운전자 시점 · **F2** 승객의 시점 · **F3** 외부 보기 · **F4** 지도 보기 · **스페이스바** 표준 카메라 |
| 운전 중 경로를 숨기세요 | **Shift+F3** |
| 걷기 모드 | **F7** |
| 걸어서 편집 | **Ctrl+F7** |
| 스토리 모드의 휴대폰 | **Ctrl+T** |
| 모든 바로가기 | **도구 → 단축키…** |

<a id="performance-reaching-60-fps"></a>

## 성능: 초당 60프레임 달성

더 낮은 품질을 선택하세요**설정 → 그래픽**: 모든 것을 한 번에 변경합니다([표](README.md#one-settings-window)). 세부 조정을 위해,**설정 → 거리 및 로드****타일 반경을** 낮추고 (편집하려면 1~2, 구동하려면 3~4) **최소 화면 크기를** 높이세요 .**설정 → 그래픽****렌더링 스케일** 과 **그림자 거리를** 낮추고 , 비디오 메모리가 부족한 그래픽 카드에서는 **256픽셀 텍스처 제한을 사용하세요. AI 차량 수를 줄이는 것도 도움이 됩니다.****설정 → 교통 및 버스**).

<a id="auto-update"></a>

## 자동 업데이트

Feditor는 시작 시 GitHub에서 새 버전을 확인하고, 새 버전이 있으면 설치를 요청합니다(인터넷 연결이 없거나 설치에 실패하더라도 정상적으로 실행됩니다). 설치가 완료되면 Feditor는 파일을 다운로드하고 기존 파일을 덮어쓴 후 다시 시작합니다. 설정 및 지도는 변경되지 않습니다. 이 기능을 비활성화하려면 `.`을 설정하세요 `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### 사용자 카운터

버전 1.41부터 Feditor를 인터넷에 연결하여 처음 실행할 때마다 Windows 사용자당 한 번씩 이 저장소에서 작은 텍스트 파일을 다운로드합니다. GitHub는 이 파일의 다운로드 횟수를 보여주는데, 이를 통해 Feditor를 사용하는 사용자 수를 파악할 수 있습니다. 이 과정에서 식별자는 생성되지 않으며, 사용자 정보, PC 정보 또는 지도 정보는 전송되지 않습니다. GitHub는 업데이트를 확인할 때와 마찬가지로 사용자의 IP 주소만 확인합니다. 다운로드 횟수 집계에 포함되지 않으려면 `FEDITOR_NO_COUNT=1`처음 실행하기 전에 환경 변수를 설정하세요.

<a id="faq"></a>

## FAQ

**무료인가요?** 네, 무료입니다. 광고도 없고, 계정도 필요 없으며, 오픈 소스(AGPL-3.0)입니다. 유료 버전은 없습니다.

**OMSI 2가 필요한가요?** 네, Feditor는 OMSI 2 설치 파일을 읽어들입니다. Feditor 자체에는 OMSI 콘텐츠가 포함되어 있지 않으며 다운로드하지도 않습니다.

**편집한 지도는 OMSI 2에서도 여전히 작동하나요?** 네, Feditor는 원본 형식(`.map`, `.sli`, `.sco`, `global.cfg`…)을 저장합니다.

**OMSI 2 에디터를 대체하는 건가요?** 보완하는 겁니다. 같은 맵에서 둘 다 사용할 수 있어요.

**제 오래된 노트북에서도 실행될까요?** 아마도요. [시스템 요구 사항을](#system-requirements) 확인해 보세요 . 노트북 모드는 2코어/4GB PC에서 자동으로 켜집니다.

**리눅스/맥용인가요?** 공식적으로는 지원하지 않습니다(윈도우 전용). 리눅스에서는 Proton/Wine + VKD3D를 사용하면 실행될 수도 있지만, 보장할 수는 없습니다.

**제 GPU는 DirectX 12를 지원하지 않습니다**. DirectX 11급 카드는 정상적으로 작동합니다. DirectX 12가 실패하면 Feditor는 Vulkan, OpenGL, WARP 순으로 재시작됩니다. 실행 파일 이름 옆 에 `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX`, 또는 를 추가하여 DirectX 12를 강제로 활성화해 보세요.`gfx_backend.txt`

**바이러스가 있나요? 아니요. 전체 소스 코드가 여기에 있고, 압축 파일은 이 소스 코드를 기반으로 만들어졌습니다. 일부 백신 프로그램은 서명되지 않은 새 프로그램을 신뢰하지 않을 수 있습니다.** [VirusTotal](https://www.virustotal.com/) 에서 압축 파일의 바이러스 여부를 확인할 수 있습니다.

<a id="common-problems"></a>

## 일반적인 문제

| 문제 | 수정 |
|---|---|
| 바로 시작되지 않거나 바로 종료됩니다. | **압축을 푼 모든 파일을** (압축 해제된 파일 안에서 실행하지 마세요) 쓰기 권한이 있는 폴더에 압축 해제하세요 . 실행 파일 옆에 있는 확인란 `logfile.log`을 선택하세요.`crash_report.txt` |
| 매번 OMSI 2 폴더를 요구합니다. | 편집기 폴더는 쓰기 가능해야 합니다(<code>\n</code> 폴더가 아닌 `Program Files`). |
| 회색 개체 | 텍스처가 아직 로딩 중입니다. 몇 초만 기다려 주세요. |
| 낮은 프레임 속도 | [성능을](#performance-reaching-60-fps) 확인 하고 GPU 드라이버를 업데이트하세요. |
| 친구는 참여할 수 없습니다 | 사용**Online (internet)**같은 네트워크에 연결되어 있지 않은 경우, 양쪽 모두 네트워크 액세스를 허용해야 합니다. |

버그를 발견하셨나요? [이슈를](https://github.com/FelixAyram/Feditor-OMSI-2/issues) 등록해 주시고 `logfile.log`, 문제가 있다면 알려주세요 `crash_report.txt`.

<a id="building-from-source"></a>

## 소스 코드에서 컴파일

[Visual Studio 2022(또는 빌드 도구)와 "C++ 데스크톱 개발" 옵션, CMake](https://cmake.org/) 3.24 이상, [vcpkg](https://github.com/microsoft/vcpkg) (x64-Windows) 및 다음 패키지가 `glfw3`필요 합니다 . 또한 openOMSI를 컴파일하려면 [Rust가](https://rustup.rs/)`imgui[glfw-binding,dx12-binding,win32-binding]` 필요합니다 . 릴리스 zip 파일은 Python 3과 함께 제공됩니다 .`pip install pyinstaller pygame moderngl Pillow`

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat`Feditor의 변경 사항을 openOMSI에 적용합니다([patches/README.md](patches/README.md)`patches/openOMSI-feditor.patch` 참조 ). 이러한 변경 사항 없이 빌드된 DLL은 AI 트래픽을 다르게 처리합니다. 프로그램은 에 저장됩니다 . 릴리스 버전을 실행하려면 를 실행한 다음 (빌드 )를 실행합니다.`build\Release\omsi_f4_viewer.exe``build_tools.ps1``package_release.ps1``dist\Feditor-<version>.zip`

<a id="the-story-behind-feditor"></a>

## Feditor의 탄생 이야기

저는 **아르헨티나** 출신의 **펠릭스** 입니다.

OMSI는 제 인생의 큰 부분을 함께해 왔습니다. 힘든 순간에 운전석에 앉아 빗방울이 앞유리에 떨어지는 밤길을 달리고, 모든 정류장에 멈춰 서는 그 순간들이 제게 마음을 정리하고 숨을 돌릴 수 있는 유일한 시간이었습니다. OMSI는 제게 단순한 게임이 아니었습니다. 언제든 다시 돌아올 수 있는 곳이었습니다.

운전하는 동안 늘 똑같은 생각을 했어요 . **나만의 지도를 만들고** 싶었죠 . 제가 사는 도시의 거리, 제가 속속들이 아는 그 길들을요. 하지만 OMSI용 지도를 만드는 건 쉽지 않아요. 공식 에디터는 오래되고 느리고, 만든 걸 확인하려면 에디터를 끄고 게임을 다시 켜야 하거든요. 좋은 아이디어를 가진 많은 사람들이 첫 번째 거리도 완성하기 전에 포기하죠.

**Feditor는 OMSI가 제게 준 것에 대한 보답으로 만든 것입니다**. OMSI 에디터를 처음 사용하는 초보자부터 이미 수많은 맵을 만들어주신 베테랑 맵 제작자까지, 누구나 더 쉽고 빠르고 재미있게 맵을 만들 수 있도록 돕는 도구입니다. 단 한 사람이라도 꿈꿔왔던 맵을 완성하는 데 도움이 된다면, 그것만으로도 충분히 가치 있는 일입니다.

<a id="thanks-and-inspiration"></a>

## 감사합니다. 그리고 영감을 주셔서 감사합니다

- **mmiki26** 이 만든 **[nEditor는](https://neditor.eu/en)** OMSI 2를 위한 현대적인 맵 에디터이며, **제게 가장 큰 영감을 준** 작품입니다. nEditor 제작진의 노고에 깊은 감명을 받았으며, OMSI 맵 제작이 다시금 현대적인 감각을 불어넣어 줄 수 있다는 것을 보여주었습니다. OMSI 2 맵 에디터를 찾고 계신다면 nEditor도 꼭 한번 사용해 보세요. Feditor는 nEditor와는 별개의 독립적인 프로젝트입니다.
- **[MR Software](https://www.omnibussimulator.de/)** (마르셀 쿤트와 뤼디거 휠스만) - OMSI를 개발하고 오랜 기간 동안 모딩을 위해 오픈소스로 유지해준 것에 감사드립니다.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** 는 OMSI 2 버스와 지도를 위한 무료 오픈 소스 시뮬레이터입니다.
- **[openMapper](https://github.com/turbo-devv/openMapper)** 는 openOMSI를 위한 간단하고 개방적인 지도 편집기입니다.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** 는 openMapper를 기반으로 하는 편집기로, 부에노스아이레스 거리 지도 제작에 대한 다양한 아이디어를 담고 있습니다.
- 수많은 사람들이 콘텐츠를 제작할 수 있도록 지원해 준 **Blender 및 툴 커뮤니티 :** **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, 가져오기/내보내기 기능 `.o3d`) `.sco`, `.cfg`Blender **[-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), **MichauSto** 의 **O3D 모델 익스포터**, 그리고 **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- **OMSI 커뮤니티의 모든 맵 제작자, 모더, 리페인터, 테스터 여러분** (OMSI WebDisk, strefa-omsi, Steam Workshop, 스페인어권 커뮤니티 등): 여러분 덕분에 OMSI가 여전히 살아 있습니다.

<a id="support-feditor"></a>

## Feditor 지원

Feditor는 무료이며 앞으로도 무료로 제공될 것입니다. Feditor가 여러분의 작업 시간을 크게 절약해 주고, 제가 계속해서 Feditor를 개선할 수 있도록 도와주고 싶으시다면, 후원해 주세요!

- **Cafecito(아르헨티나, 페소):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (다른 국가에서 접속하는 경우):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **페이팔:** [paypal.me/FeditorOMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **바이낸스:** [바이낸스 앱에서 열거](https://app.binance.com/uni-qr/Um8uXgfH) 나 첫 번째 코드를 스캔하세요.
- **USDT는 BNB 스마트 체인(BEP20) 네트워크에서만 사용 가능합니다** `0xad7f264961124e760a873b073956458adb279020` (두 번째 코드). 다른 네트워크를 통해 전송된 코인은 손실될 수 있습니다.

<img src="docs/assets/donate-binance.png" width="160" alt="바이낸스 QR 코드"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 주소 QR 코드">

기부는 선택 사항이며, 기부한다고 해서 어떤 기능이 추가되는 것은 아닙니다. 모든 사용자에게 동일한 에디터가 제공됩니다. 감사합니다!

<a id="contact-and-suggestions"></a>

## 문의 및 제안

아이디어, 제안, 필요한 기능 또는 단순히 인사하고 싶으시다면 무엇이든 읽어봅니다.

- **Discord:** [Feditor 서버에 참여하세요](https://discord.gg/9TWQfXzUXG) - 공지, 도움말, 제안 및 지도를 공유하세요
- **OMSI WebDisk:** [Feditor 페이지](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **이메일:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (편집기에도 나와있습니다.)**도움말 → 제안 및 연락**)
- **인스타그램:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **링크드인:** [펠릭스 아이람](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **버그:** 첨부 파일을 사용하여 [이슈를](https://github.com/FelixAyram/Feditor-OMSI-2/issues) 등록해 주세요 `logfile.log`.

Feditor가 유용하다면 GitHub에서 별표를 눌러주세요. 더 많은 OMSI 커뮤니티 회원들이 Feditor를 찾을 수 있도록 도와줍니다.

교통 차량은 Feditor에 맞게 수정된 [Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/))의 모델을 기반으로 합니다. 전체 목록은 에 있습니다 `assets/own_cars/creditos.txt`.

<a id="license"></a>

## 라이선스

**이름, 로고 및 저작권은** 저작자에게 있으며, 저작자는 코드 또는 해당 로직을 재사용하기 전에 연락을 달라고 요청합니다. 자세한 내용은 `NOTICE.md`및 을 참조하십시오 `AGENTS.md`.

Feditor는 **GNU Affero General Public License v3.0** 에 따라 **배포되는 자유 소프트웨어** 입니다 (참조 ). openOMSI(AGPL-3.0)를 서브모듈로 사용하며, 타사 구성 요소 및 해당 라이선스는 에 나열되어 있습니다 .`LICENSE``NOTICE.md`

OMSI 및 OMSI 2는 MR Software/Aerosoft의 상표입니다. Feditor는 독립적인 커뮤니티 프로젝트이며, 해당 회사들과 제휴 관계가 없으며 그들의 승인을 받지 않았습니다.

<div align="center">

아르헨티나에서 **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram)) 이 제작했습니다.

[웹사이트](https://felixayram.github.io/Feditor-OMSI-2/) · [다운로드](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [문제 보고](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [디스코드](https://discord.gg/9TWQfXzUXG) · [인스타그램](https://www.instagram.com/feeliix.exe/) · [링크드인](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

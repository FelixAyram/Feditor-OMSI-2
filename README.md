# Feditor OMSI 2 — the free map editor where you can drive a bus while you edit

**Feditor OMSI 2** is a **free, open-source map editor and 3D viewer for OMSI 2**. Open any OMSI 2 map as it
is, edit it with a modern **DirectX 12** renderer aiming at **60 fps**, and — this is the part no other
OMSI tool does — **spawn a real bus and drive it through the map while the editor stays open**, with AI
traffic flowing around you, working mirrors, the cab cameras and the openOMSI vehicle simulation.

Move a road, drive over it a second later. Fix a junction, watch the AI traffic use it. Tune a bus's
cameras and suspension live, then write the values back to its `.bus`.

> 💸 **Feditor is free and always will be.** No ads, no account, no paid edition. The only official
> download is on the [Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases) page.

**[⬇️ Download the latest version](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** ·
**[🌐 Official site](https://felixayram.github.io/Feditor-OMSI-2/)** ·
[Features](#what-you-can-do) · [Install](#download-and-install-30-seconds) · [FAQ](#faq) ·
[Español](#español)

![Driving a bus through Berlin-Spandau with the editor open: the road under the bus is selected in the editor, AI traffic all around](docs/assets/screens/drive-while-editing.jpg)

---

## What you can do

### 🚌 Drive a bus inside the editor

Pick any bus from your OMSI 2 installation, spawn it on the map and drive it — engine, gearbox, sounds,
physics and scripts come from the [openOMSI](https://github.com/openOMSI-org/openOMSI) simulation. The
editor never closes: select a spline, move an object or change the time of day while the bus is running.

- **OMSI cab cameras** from the bus's own `.bus` (F1 driver, F2 passenger, F3 outside, F4 free map), head
  turning with the mouse, precision zoom like OMSI.
- **Working mirrors**, rendered like openOMSI, cheap enough to keep 60 fps whatever the bus has.
- **Day and night**: headlights, interior lights and the dashboard light up as in the game.
- Stop, press **F7**, step out and walk; carry the bus like an object; **F7** again to get back in.
- **Drive AI bus**: let the AI drive your bus along its trip — stops, traffic lights and all.

![Cab view in traffic with the left mirror showing the street behind](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Cab view at night">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="The bus at night next to a lit petrol station">
</p>

### 🚦 Watch the traffic flow

AI cars and timetable AI buses drive the map with the editor open: you see straight away whether a
junction, a lane or a traffic-light program works. Click an AI car to inspect or remove it, click a
parked car to select its car park, follow or take over any timetable bus from **Tools → AI buses
(timetable)**.

### 🛣️ Edit roads, objects and paths

- **Splines (`.sli`)**: move, rotate, chain and refit roads with gizmos; slope, banking and skew per end;
  see the car and pedestrian lanes drawn on top.
- **Objects (`.sco`)**: select any object to see its meshes, textures and LODs; move, rotate, copy,
  replace all copies at once, place prefabs.
- **Paths editor**: edit an object's AI paths in place with a live wireframe; *AA* auto-fills the gaps
  between lanes.
- Tiles, terrain, entrypoints, tracks and timetables, stations, signals, car parks; undo (**Ctrl+Z**) and
  save (**Ctrl+S**) in the original OMSI 2 formats.

![Editing a road spline: gizmo, lane arrows and the spline's geometry in the side panel](docs/assets/screens/spline-editing.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="A building selected in the editor">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="The tracks and timetable panel">
</p>

### 🔧 Edit a bus live (Tools → Edit bus)

With a bus on the map, open the **Bus** tab and adjust it while it runs:

- **Cameras**: every driver, passenger and mirror camera — position, pivot, FOV, yaw, pitch. Pick one and
  you look through it as you change it.
- **Bounding box** and **suspension**: size and centre, mass, centre of gravity, each axle (springs,
  dampers, wheel size, driven axle). The box, cameras and wheels are drawn on the bus in 3D.
- **Lights**: all the lights of the model, marked in 3D and switchable to test them.
- When you leave, it asks whether to update the `.bus`: a `.bak` is made first, the file keeps its
  encoding and line endings, and only the changed numbers are rewritten.

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Bus edit mode: camera list, bounding box and suspension">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Looking through a driver camera while editing it">
</p>

### 🎨 Bus picker with live preview

Browse all your buses with a 3D preview built by openOMSI, repaints grouped as in the game, articulated
buses included.

![Bus picker with a 3D preview and the repaint list](docs/assets/screens/bus-picker.jpg)

### 🤝 Build maps together (co-op)

Several people edit **the same map at the same time**, each on their own PC, over LAN or the internet
(automatic Cloudflare tunnel, no port forwarding). Side panel → **Session** → **Create room** →
**Invite** → copy the code; friends paste it in **Join with a code**.

### 🧰 And more

- **Walk mode** (**F7**): walk the map, and edit on foot with a crosshair.
- **Map packer**: zip a map with everything it uses, optionally leaving out the base game and Steam DLC.
- **Spline creator** with 3D preview, `.o3d` mesh editor, SLI → `.sco` bake.
- Sky, weather, seasons, fog, cascaded shadows, SMAA; English and Spanish UI; **auto-update**.

![The Tools menu](docs/assets/screens/tools-menu.jpg)

## Why Feditor

| | Feditor OMSI 2 | Original OMSI 2 editor |
|---|---|---|
| Price | **Free** | Included with the game |
| Drive a bus while editing | **Yes**, openOMSI simulation, cab cameras, mirrors | No (only in the game) |
| AI traffic while editing | **Yes**: cars, parked cars, timetable buses | No |
| Graphics | DirectX 12, cascaded shadows, SMAA, fog, sky and time of day | DirectX 9 |
| Performance | Multithreaded streaming, 60 fps target with several tiles in view | Single thread |
| Co-op editing | **Yes** (LAN or internet) | No |
| Walk the map / edit on foot | Yes | No |
| Pack a map with its dependencies | Yes, without base game / DLC content | No |
| Open source | Yes (AGPL-3.0) | No |

## Download and install (30 seconds)

1. Get `Feditor-<version>.zip` from **[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**
   (not "Source code").
2. Unzip it into a folder you can write to, e.g. `C:\Games\Feditor` (avoid `Program Files`).
3. Run **`omsi_f4_viewer.exe`**.

Nothing else to install: the zip ships the Visual C++ runtime, shaders, fonts, the spline creator and
the map packer with their own Python. Your OMSI 2 installation is not touched until you save a map.

If Windows SmartScreen says "Windows protected your PC", click **More info → Run anyway** (it happens with
any new program that isn't signed with a paid certificate).

### Requirements

- **Windows 10 or 11, 64-bit.**
- Any **DirectX 11-class or newer** GPU with a Windows 10/11 driver (NVIDIA GTX 400+, AMD HD 7000 / RX,
  Intel HD 4400+). Feditor picks the backend by itself: **DirectX 12** → **Vulkan** (vkd3d-proton) →
  **WARP** (software, no GPU needed).
- **OMSI 2** installed (Steam or another edition). No OMSI 2 files are included.
- Recommended: 8 GB RAM, an SSD, 4+ cores.

### First start

1. Pick your **OMSI 2 folder** (the one with `Omsi.exe`). It is remembered.
2. Pick a **map** and an **entrypoint**.
3. Choose **edit** or **view only**. Save with **Ctrl+S**.

Tip: before editing a map you care about, copy its folder in `OMSI 2\maps`.

## Controls

| Action | Key / mouse |
|---|---|
| Rotate the camera | Right button + drag |
| Zoom | Mouse wheel |
| Pan | Middle button + drag |
| Select | Left click |
| Move a node / object | **G** or the gizmo arrows |
| Undo / save | **Ctrl+Z** / **Ctrl+S** |
| Bus views | **F1** driver · **F2** passenger · **F3** outside · **F4** map · **Space** standard camera |
| Hide the paths while driving | **Shift+F3** |
| Walk mode (cycle) | **F7** |
| All shortcuts | **Tools → Shortcuts…** |

## Performance: reaching 60 fps

In *View → Graphics* and *Tools → Editor options…*: lower the **tile distance** (1–2 to edit, 3–4 to
drive), raise the **minimum on-screen size**, lower the **shadow distance**, use the **256 px texture
limit** on low-VRAM cards, and use fewer AI cars.

## Auto-update

On start Feditor checks GitHub for a new version and asks before updating: it downloads, replaces its
files and restarts. Your settings and maps are not touched. To disable the check set
`FEDITOR_NO_UPDATE_CHECK=1`.

## FAQ

**Is it free?** Yes — free, no ads, no account, open source (AGPL-3.0). There is no paid edition.

**Do I need OMSI 2?** Yes, Feditor reads your OMSI 2 installation. It doesn't include or download OMSI
content.

**Do edited maps still work in OMSI 2?** Yes, Feditor saves the original formats (`.map`, `.sli`, `.sco`,
`global.cfg`…).

**Does it replace the OMSI 2 editor?** It complements it: you can use both on the same map.

**What does it have to do with openOMSI?** Feditor uses the
[openOMSI](https://github.com/openOMSI-org/openOMSI) vehicle simulation (AGPL-3.0) to drive buses and run
the AI traffic. They are separate projects.

**Linux / Mac?** Not officially (DirectX 12). On Linux it may run with Proton/Wine + VKD3D, no guarantees.

**My GPU has no DirectX 12.** DirectX 11-class cards work. If DirectX 12 fails, Feditor restarts with
Vulkan, then WARP. Force one with `omsi_f4_viewer.exe --gfx d3d12|vulkan|warp`, `FEDITOR_GFX`, or a
`gfx_backend.txt` next to the exe.

**Does it have a virus?** No. The whole source is here and the zip is built from it. Some antivirus
programs distrust new unsigned programs; you can check the zip on [VirusTotal](https://www.virustotal.com/).

## Common problems

| Problem | Fix |
|---|---|
| Doesn't start / closes right away | Unzip **everything** (don't run it from inside the zip) into a folder you can write to. Check `logfile.log` and `crash_report.txt` next to the exe. |
| Asks for the OMSI 2 folder every time | The editor's folder must be writable (not in `Program Files`). |
| White textures | Wait a few seconds for the upload to finish. |
| Low fps | See [Performance](#performance-reaching-60-fps) and update your GPU drivers. |
| A friend can't join | Use **Online (internet)** if you're not on the same network; both must allow network access. |

Found a bug? Open an [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) with `logfile.log`
and, if there is one, `crash_report.txt`.

## Building from source

You need Visual Studio 2022 (or Build Tools) with "Desktop development with C++", [CMake](https://cmake.org/)
3.24+, [vcpkg](https://github.com/microsoft/vcpkg) with `glfw3` and
`imgui[glfw-binding,dx12-binding,win32-binding]` (x64-windows), and [Rust](https://rustup.rs/) (cargo)
for openOMSI. For a release zip: Python 3 with `pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

The program ends up in `build\Release\omsi_f4_viewer.exe`. For a release run `build_tools.ps1`, then
`package_release.ps1` (builds `dist\Feditor-<version>.zip`).

## License and credits

Feditor is **free software** under the **GNU Affero General Public License v3.0** (see `LICENSE`). It
uses openOMSI (AGPL-3.0) as a submodule; third-party components and their licenses are listed in
`NOTICE.md`.

OMSI and OMSI 2 are trademarks of MR Software / Aerosoft. Feditor is an independent community project,
not affiliated with or endorsed by them.

Made by **Felix** ([@FelixAyram](https://github.com/FelixAyram)). If it's useful to you, leave a ⭐ — it
helps more of the OMSI community find it.

- **Official site:** <https://felixayram.github.io/Feditor-OMSI-2/>
- **Downloads:** <https://github.com/FelixAyram/Feditor-OMSI-2/releases>
- **Issues:** <https://github.com/FelixAyram/Feditor-OMSI-2/issues>
- **openOMSI:** <https://github.com/openOMSI-org/openOMSI>

---

## Español

**Feditor OMSI 2** es un **editor de mapas para OMSI 2 gratis y de código abierto**, con un renderer
DirectX 12 a 60 fps. Lo que lo hace único: **podés manejar un bus por el mapa mientras lo editás**, con
tráfico IA alrededor, espejos que funcionan, las cámaras de la cabina y la simulación de openOMSI.
Movés una calle y la recorrés al segundo; arreglás un cruce y ves al tráfico usarlo.

- **Manejar un bus dentro del editor**: cámaras F1–F4 del `.bus`, espejos, luces de día y de noche,
  bajarte con F7 y caminar, o dejar que la IA maneje tu bus por su recorrido.
- **Tráfico IA y buses con horario** mientras editás: click en un auto para verlo o borrarlo.
- **Editar splines, objetos, paths**, tiles, terreno, entrypoints, recorridos, paradas, semáforos y car
  parks; guarda en los formatos de OMSI 2.
- **Editar bus en vivo** (*Herramientas → Editar bus*): cámaras, espejos, bounding box, suspensión y luces;
  al salir pregunta si actualizar el `.bus` (crea `.bak` y respeta la codificación).
- **Elegir bus con vista previa 3D** y repaints, **modo cooperativo** para editar con amigos, modo
  peatón, empaquetador de mapas, creador de splines, actualizaciones automáticas.

**Instalación**: bajá `Feditor-<versión>.zip` de
[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest), descomprimilo en una carpeta
tuya y abrí `omsi_f4_viewer.exe`. Necesitás Windows 10/11 de 64 bits, una placa DirectX 11 o más nueva y
OMSI 2 instalado. Guía completa en español en la
[página oficial](https://felixayram.github.io/Feditor-OMSI-2/).

<!-- keywords: OMSI 2 map editor, OMSI editor, OMSI 2 editor, drive bus while editing, OMSI 2 AI traffic,
editor de mapas OMSI 2, editor OMSI gratis, OMSI 2 Karteneditor, OMSI Map Editor free, openOMSI,
OMSI bus simulator, OMSI 2 tools, OMSI modding, OMSI 2 mapping, splines sli, sco objects, Feditor OMSI 2 -->

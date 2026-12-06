# Feditor OMSI 2 — el editor de mapas gratis donde manejás un bus mientras editás

**[English](README.md)** · Español

**Feditor OMSI 2** es un **editor de mapas y visor 3D para OMSI 2, gratis y de código abierto**. Abre cualquier mapa
de OMSI 2 tal como es, lo edita con un renderer moderno en **DirectX 12** pensado para **60 fps** y, lo que ninguna
otra herramienta de OMSI hace: **podés poner un bus de verdad y manejarlo por el mapa sin cerrar el editor**, con
tráfico IA alrededor, espejos que funcionan, las cámaras de la cabina y la simulación de vehículos de openOMSI.

Movés una calle y la recorrés al segundo. Arreglás un cruce y ves al tráfico IA usarlo. Ajustás las cámaras y la
suspensión de un bus en vivo y después guardás los valores en su `.bus`.

> 💸 **Feditor es gratis y siempre lo va a ser.** Sin publicidad, sin cuentas, sin versión paga. La única descarga
> oficial está en [Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**[⬇️ Descargar la última versión](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** ·
**[🌐 Página oficial](https://felixayram.github.io/Feditor-OMSI-2/)** ·
[Funciones](#qué-podés-hacer) · [Instalar](#descargar-e-instalar-30-segundos) · [Preguntas](#preguntas-frecuentes)

![Manejando un bus por Berlin-Spandau con el editor abierto: la calle bajo el bus está seleccionada en el editor, con tráfico IA alrededor](docs/assets/screens/drive-while-editing.jpg)

---

## Qué podés hacer

### 🚌 Manejar un bus dentro del editor

Elegí cualquier bus de tu OMSI 2, ponelo en el mapa y manejalo: motor, caja, sonidos, física y scripts vienen de la
simulación de [openOMSI](https://github.com/openOMSI-org/openOMSI). El editor nunca se cierra: podés seleccionar una
spline, mover un objeto o cambiar la hora del día con el bus andando.

- **Cámaras de la cabina como en OMSI**, sacadas del `.bus` del propio bus (F1 conductor, F2 pasajero, F3 exterior,
  F4 mapa libre), girar la cabeza con el mouse y zoom de precisión como OMSI.
- **Espejos que funcionan**, dibujados como en openOMSI y livianos para mantener 60 fps lleve el bus lo que lleve.
- **Día y noche**: faros, luces interiores y tablero se encienden como en el juego.
- Frená, apretá **F7**, bajate y caminá; llevá el bus como un objeto; **F7** otra vez para volver a subir.
- **Bus manejado por IA**: dejá que la IA maneje tu bus por su recorrido, con paradas y semáforos.

![Vista desde la cabina en el tráfico, con el espejo izquierdo mostrando la calle de atrás](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Vista desde la cabina de noche">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="El bus de noche junto a una estación de servicio iluminada">
</p>

### 🚦 Ver el flujo del tráfico

Los autos IA y los buses IA con horario circulan con el editor abierto: ves al instante si un cruce, un carril o un
programa de semáforos funciona. Hacé click en un auto IA para verlo o borrarlo, click en un auto estacionado para
elegir su car park, y seguí o manejá cualquier bus con horario desde **Herramientas → Buses IA (horario)**.

### 🛣️ Editar calles, objetos y paths

- **Splines (`.sli`)**: mover, rotar, encadenar y reajustar calles con gizmos; pendiente, peralte y skew en cada
  extremo; los carriles de autos y peatones se dibujan encima.
- **Objetos (`.sco`)**: seleccioná cualquier objeto para ver sus mallas, texturas y LODs; movelo, rotalo, copialo,
  reemplazá todas sus copias de una vez, colocá prefabs.
- **Editor de paths**: editá los paths de IA de un objeto en su lugar con un wireframe en vivo; *AA* rellena solo los
  huecos entre carriles.
- Tiles, terreno, entrypoints, recorridos y horarios, estaciones, señales, car parks; deshacer (**Ctrl+Z**) y guardar
  (**Ctrl+S**) en los formatos originales de OMSI 2.

![Editando una spline de calle: gizmo, flechas de carriles y la geometría de la spline en el panel](docs/assets/screens/spline-editing.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Un edificio seleccionado en el editor">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="El panel de recorridos y horarios">
</p>

### 🔧 Editar un bus en vivo (Herramientas → Editar bus)

Con un bus en el mapa, abrí la pestaña **Bus** y ajustalo mientras anda:

- **Cámaras**: todas las de conductor, pasajero y espejos — posición, pivote, FOV, yaw, pitch. Elegís una y mirás a
  través de ella mientras la cambiás.
- **Bounding box** y **suspensión**: tamaño y centro, masa, centro de gravedad, cada eje (muelles, amortiguadores,
  tamaño de rueda, eje motriz). La caja, las cámaras y las ruedas se dibujan sobre el bus en 3D.
- **Luces**: todas las luces del modelo, marcadas en 3D y con un botón para probarlas.
- Al salir pregunta si actualizar el `.bus`: primero crea un `.bak`, respeta la codificación y los saltos de línea del
  archivo y solo reescribe los números que cambiaron.

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Modo editar bus: lista de cámaras, bounding box y suspensión">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Mirando por una cámara de conductor mientras se edita">
</p>

### 🎨 Elegir bus con vista previa

Recorré todos tus buses con una vista previa 3D hecha por openOMSI, con los repaints agrupados como en el juego,
articulados incluidos.

![Elegir bus con vista previa 3D y la lista de repaints](docs/assets/screens/bus-picker.jpg)

### 🤝 Construir mapas en cooperativo

Varias personas editan **el mismo mapa al mismo tiempo**, cada una en su PC, por red local o por internet (túnel de
Cloudflare automático, sin abrir puertos). Panel lateral → **Sesión** → **Crear sala** → **Invitar** → copiá el
código; tus amigos lo pegan en **Unirse con un código**.

### 🧰 Y más

- **Modo peatón** (**F7**): caminá por el mapa y editá a pie con una mira.
- **Empaquetador de mapas**: arma un `.zip` con el mapa y todo lo que usa, opcionalmente sin el contenido original ni
  los DLC de Steam.
- **Creador de splines** con vista 3D, editor de mallas `.o3d`, bake de SLI a `.sco`.
- Cielo, clima, estaciones, niebla, sombras en cascada, SMAA; interfaz **100 % en español y en inglés**;
  **actualizaciones automáticas**.

![El menú Herramientas](docs/assets/screens/tools-menu.jpg)

## Por qué Feditor

| | Feditor OMSI 2 | Editor original de OMSI 2 |
|---|---|---|
| Precio | **Gratis** | Incluido con el juego |
| Manejar un bus mientras editás | **Sí**, simulación openOMSI, cámaras de cabina, espejos | No (solo en el juego) |
| Tráfico IA mientras editás | **Sí**: autos, autos estacionados, buses con horario | No |
| Gráficos | DirectX 12, sombras en cascada, SMAA, niebla, cielo y hora del día | DirectX 9 |
| Rendimiento | Streaming multihilo, objetivo 60 fps con varios tiles a la vista | Un hilo |
| Edición cooperativa | **Sí** (red local o internet) | No |
| Caminar el mapa / editar a pie | Sí | No |
| Empaquetar un mapa con sus dependencias | Sí, sin contenido del juego base / DLC | No |
| Código abierto | Sí (AGPL-3.0) | No |

## Descargar e instalar (30 segundos)

1. Bajá `Feditor-<versión>.zip` de **[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**
   (no "Source code").
2. Descomprimilo en una carpeta tuya, por ejemplo `C:\Juegos\Feditor` (evitá `Archivos de programa`).
3. Abrí **`omsi_f4_viewer.exe`**.

No hay que instalar nada más: el zip trae el runtime de Visual C++, shaders, fuentes, el creador de splines y el
empaquetador con su propio Python. Tu instalación de OMSI 2 no se toca hasta que guardes un mapa.

Si Windows SmartScreen dice "Windows protegió su PC", tocá **Más información → Ejecutar de todas formas** (pasa con
cualquier programa nuevo sin un certificado pago).

### Requisitos

- **Windows 10 u 11 de 64 bits.**
- Cualquier placa de video **DirectX 11 o más nueva** con driver de Windows 10/11 (NVIDIA GTX 400+, AMD HD 7000 / RX,
  Intel HD 4400+). Feditor elige solo el backend: **DirectX 12** → **Vulkan** (vkd3d-proton) → **WARP** (por
  software, sin placa).
- **OMSI 2** instalado (Steam u otra versión). Feditor no incluye archivos de OMSI 2.
- Recomendado: 8 GB de RAM, SSD, 4 núcleos o más.

### Primer uso

1. Elegí la **carpeta de OMSI 2** (la que tiene `Omsi.exe`). Se guarda.
2. Elegí un **mapa** y un **entrypoint**.
3. Elegí **editar** o **solo ver**. Guardá con **Ctrl+S**.
4. El idioma se cambia en **Vista → Idioma**.

Consejo: antes de editar un mapa que te importa, hacé una copia de su carpeta en `OMSI 2\maps`.

## Controles

| Acción | Tecla / mouse |
|---|---|
| Girar la cámara | Botón derecho + arrastrar |
| Zoom | Rueda del mouse |
| Desplazar | Botón del medio + arrastrar |
| Seleccionar | Click izquierdo |
| Mover un nodo / objeto | **G** o las flechas del gizmo |
| Deshacer / guardar | **Ctrl+Z** / **Ctrl+S** |
| Vistas del bus | **F1** conductor · **F2** pasajero · **F3** exterior · **F4** mapa · **Espacio** cámara estándar |
| Ocultar los paths manejando | **Shift+F3** |
| Modo peatón (ciclo) | **F7** |
| Todos los atajos | **Herramientas → Atajos…** |

## Rendimiento: cómo llegar a 60 fps

En *Vista → Gráficos* y *Herramientas → Opciones del editor…*: bajá la **distancia de tiles** (1–2 para editar, 3–4
para manejar), subí el **tamaño mínimo en pantalla**, bajá la **distancia de sombras**, usá el **límite de texturas
256 px** en placas con poca VRAM y poné menos autos IA.

## Actualizaciones automáticas

Al abrirse, Feditor revisa si hay una versión nueva en GitHub y pregunta antes de actualizar: la descarga, reemplaza
sus archivos y se vuelve a abrir. Tus ajustes y mapas no se tocan. Para desactivar la consulta:
`FEDITOR_NO_UPDATE_CHECK=1`.

## Preguntas frecuentes

**¿Es gratis?** Sí: gratis, sin publicidad, sin cuenta, de código abierto (AGPL-3.0). No hay versión paga.

**¿Necesito OMSI 2?** Sí, Feditor lee tu instalación de OMSI 2. No incluye ni descarga contenido de OMSI.

**¿Los mapas editados siguen andando en OMSI 2?** Sí, Feditor guarda en los formatos originales (`.map`, `.sli`,
`.sco`, `global.cfg`…).

**¿Reemplaza al editor de OMSI 2?** Lo complementa: podés usar los dos sobre el mismo mapa.

**¿Qué tiene que ver con openOMSI?** Feditor usa la simulación de vehículos de
[openOMSI](https://github.com/openOMSI-org/openOMSI) (AGPL-3.0) para manejar buses y mover el tráfico IA. Son
proyectos distintos.

**¿Linux / Mac?** No oficialmente (DirectX 12). En Linux puede andar con Proton/Wine + VKD3D, sin garantías.

**Mi placa no tiene DirectX 12.** Las placas DirectX 11 funcionan. Si DirectX 12 falla, Feditor se reinicia con
Vulkan y después con WARP. Forzá uno con `omsi_f4_viewer.exe --gfx d3d12|vulkan|warp`, `FEDITOR_GFX` o un
`gfx_backend.txt` al lado del exe.

**¿Tiene virus?** No. Todo el código está acá y el zip se arma desde él. Algunos antivirus desconfían de programas
nuevos sin firma; podés revisar el zip en [VirusTotal](https://www.virustotal.com/).

## Problemas comunes

| Problema | Solución |
|---|---|
| No abre / se cierra al iniciar | Descomprimí **todo** (no lo abras desde adentro del zip) en una carpeta con permiso de escritura. Mirá `logfile.log` y `crash_report.txt` al lado del exe. |
| Pide la carpeta de OMSI 2 cada vez | La carpeta del editor tiene que permitir escritura (no en `Archivos de programa`). |
| Texturas blancas | Esperá unos segundos a que terminen de subir. |
| Pocos fps | Ver [Rendimiento](#rendimiento-cómo-llegar-a-60-fps) y actualizá los drivers de video. |
| Un amigo no se puede unir | Usá **Online (internet)** si no están en la misma red; los dos tienen que aceptar el permiso de red. |

¿Encontraste un error? Abrí un [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) con el `logfile.log` y,
si hubo, el `crash_report.txt`.

## Compilar desde el código

Necesitás Visual Studio 2022 (o Build Tools) con "Desarrollo de escritorio con C++", [CMake](https://cmake.org/)
3.24+, [vcpkg](https://github.com/microsoft/vcpkg) con `glfw3` e `imgui[glfw-binding,dx12-binding,win32-binding]`
(x64-windows) y [Rust](https://rustup.rs/) (cargo) para openOMSI. Para un zip de release: Python 3 con
`pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\ruta\a\vcpkg
build.bat
```

El programa queda en `build\Release\omsi_f4_viewer.exe`. Para un release: `build_tools.ps1` y después
`package_release.ps1` (arma `dist\Feditor-<versión>.zip`).

## Licencia y créditos

Feditor es **software libre** bajo la **GNU Affero General Public License v3.0** (ver `LICENSE`). Usa openOMSI
(AGPL-3.0) como submódulo; los componentes de terceros y sus licencias están en `NOTICE.md`.

OMSI y OMSI 2 son marcas de MR Software / Aerosoft. Feditor es un proyecto independiente de la comunidad, no afiliado
ni aprobado por ellos.

Hecho por **Felix** ([@FelixAyram](https://github.com/FelixAyram)). Si te sirve, dejale una ⭐: ayuda a que más gente
de la comunidad de OMSI lo encuentre.

- **Página oficial:** <https://felixayram.github.io/Feditor-OMSI-2/>
- **Descargas:** <https://github.com/FelixAyram/Feditor-OMSI-2/releases>
- **Problemas:** <https://github.com/FelixAyram/Feditor-OMSI-2/issues>
- **openOMSI:** <https://github.com/openOMSI-org/openOMSI>

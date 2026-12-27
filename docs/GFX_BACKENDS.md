# Backends gráficos — nota de decisión (2026-11-26)

## Problema
El renderer (`src/gfx/dx12/`, ~18 k líneas, `HelloO3dRenderer`) es D3D12 puro, shaders HLSL SM 5.0/5.1
compilados con FXC (`D3DCompile`), dispositivo pedido a **feature level 11_0**. Queremos que arranque en
cualquier PC: GPUs DX11, máquinas con Vulkan pero driver D3D12 roto, y máquinas sin GPU útil.

## Opciones evaluadas
| Opción | Código nuevo | Licencia | Comentario |
|---|---|---|---|
| RHI: [bgfx](https://github.com/bkaradzic/bgfx), [Diligent](https://github.com/DiligentGraphics/DiligentEngine), [NVRHI](https://github.com/NVIDIA-RTX/NVRHI), [sokol_gfx](https://github.com/floooh/sokol), [The-Forge](https://github.com/ConfettiFX/The-Forge) | reescribir las ~18 k líneas + todos los shaders | BSD/Apache/MIT | mejor resultado final, pero meses de trabajo y choca con otras sesiones que editan `mesh/chunk/draw.cpp` |
| Cross-compilar shaders ([DXC](https://github.com/microsoft/DirectXShaderCompiler)→SPIR-V, [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)) | sólo resuelve shaders; el resto del API sigue siendo D3D12 | Apache/MIT | útil sólo junto con un RHI |
| **[vkd3d-proton](https://github.com/HansKristian-Work/vkd3d-proton)** (D3D12→Vulkan) + `dxgi.dll` de **[DXVK](https://github.com/doitsujin/dxvk)** | ~250 líneas (selector + carga de DLLs) | LGPL-2.1 (DLL sin modificar, carga dinámica) / zlib | traduce DXBC SM 5.x; funciona en Windows con drivers Vulkan 1.3 |
| D3D12 nativo a FL 11_0 | 0 (ya lo hacemos) | — | cubre todas las GPUs DX11 con driver WDDM 2 (Fermi/Kepler+, GCN+, Intel Haswell+) |
| **WARP** (rasterizador D3D12 por software de Windows) | ~20 líneas | incluido en Windows 10/11 | arranca en cualquier PC, VM o escritorio remoto; lento pero usable para editar |
| D3D11On12, Dozen | — | — | van en la dirección contraria (D3D11→D3D12, Vulkan→D3D12) |
| ANGLE, Zink | — | — | GLES→D3D11/Vulkan y GL→Vulkan; no hay capa D3D12→OpenGL |

## Decisión
Cadena de backends sin reescribir el renderer:

1. **d3d12** — GPU por hardware a FL 11_0. Esto *es* el soporte "DirectX 11": toda GPU de clase DX11 con
   driver de Windows 10/11 crea un dispositivo D3D12 a FL 11_0.
2. **vulkan** — `vkd3d/d3d12.dll`, `vkd3d/d3d12core.dll` (vkd3d-proton 3.1) y `vkd3d/dxgi.dll` (DXVK 3.1.1)
   se cargan por ruta completa antes del primer uso; el exe tiene `d3d12.dll`/`dxgi.dll` en `/DELAYLOAD`,
   así que resuelve contra esos módulos. Sirve cuando el driver D3D12 falla pero el de Vulkan anda.
3. **warp** — adaptador WARP (`IDXGIFactory4::EnumWarpAdapter`). Último recurso: GPUs sólo-OpenGL, sin
   driver, VMs, RDP.

4. **opengl** (2026-12) — backend OpenGL 3.3+ real (ver abajo). Para GPUs cuyo driver D3D12 falla o es
   lento y que tienen buen OpenGL.

## Uso
- Línea de comandos: `--gfx auto|d3d12|dx11|vulkan|opengl|warp` (`dx11` = `d3d12` a FL 11_0)
- Variable de entorno: `FEDITOR_GFX=vulkan`
- Launcher (ventana de mapa y entrypoint): combo **Gráficos** (Automático / DirectX 12 / Vulkan /
  Software (WARP) / OpenGL). Se guarda en `gfx_backend.txt` junto al exe; si difiere del que corre, el editor se
  reinicia solo directo al mapa elegido.
- Archivo junto al exe: `gfx_backend.txt` con una de esas palabras (aplica al reiniciar)
- `auto` (por defecto): d3d12 → vulkan (si hay) → opengl → warp. Si crear el dispositivo falla, el exe se relanza solo con el
  siguiente backend (`--gfx <siguiente>`), así un PC sin DX12 igual arranca.
- El backend activo aparece en la pantalla de carga ("Inicializando gráficos: …"), en el título de la
  ventana (`[DirectX 12]`, `[Vulkan]`, `[Software (WARP)]`) y en el log (`GFX_BACKEND`, `GFX_DEVICE`).

## Placa de video (`src/gfx/gpu_choice.*`)
Con varias placas se usa la más rápida (o la elegida en **Placa**, en el launcher y en Ajustes > Gráficos). Si no crea
el dispositivo, se cae dentro del driver mientras arranca, o tres arranques seguidos no llegan a mostrar imagen, queda
marcada con la versión de su driver y el editor se reinicia solo con otra; si fallan todas, sigue la cadena de backends.
Un driver nuevo, volver a elegirla o elegir "Automática" borra la marca. Todo está en `gfx_gpu.txt`, junto al exe.

Cómo se vigila el arranque:
- La marca `start` se escribe **antes** de pedirle nada al driver (también con Vulkan y OpenGL). Si el proceso
  desaparece sin avisar, el arranque siguiente la encuentra: alcanza con una vez si se estaba creando el renderer, y con dos
  seguidas si ya estaba listo y faltaba el mapa. Cerrar a mano no cuenta, ni otra ventana del editor que siga abierta.
- Un backend que falla queda anotado (`failed`, `none`) y no se vuelve a probar en cada arranque, hasta elegirlo a mano o
  hasta la próxima versión. El modo sigue siendo Automático.
- FSR 3.1 tiene su propia marca (`fsr`): si el editor se cierra en sus primeras 90 imágenes, se apaga FSR, no la placa.
- El reinicio abre el mapa que se había elegido, y el editor dice una vez qué falló y qué se usa.

## Backend OpenGL (2026-12)
No hay capa D3D12→OpenGL, así que el renderer D3D12 sigue siendo el dueño de todo y OpenGL dibuja:

- **D3D12 en WARP sólo como contabilidad**: el dispositivo se crea en WARP con un swap chain de 64×64 en una
  ventana oculta que nunca se presenta. La ventana real recibe un contexto WGL 4.5/4.3/3.3 core.
- **Espejo** (`src/gfx/gl/gl_mirror.*`): cada malla (`upload_vb_ib`, terreno, plano de suelo, detalle,
  `replace_textured_mesh`) y cada textura (`upload_rgba_mip_chain`, `upload_bc_texture`, BC1–BC7 tal cual)
  se copia a GL. En modo OpenGL la textura D3D12 es un marcador de 4×4: los píxeles viven una sola vez en RAM.
  Las vistas SRV (creación y `CopyDescriptorsSimple`, 46 sitios vía `gl_dx12_hooks.hpp`) se siguen por
  dirección, así un `srv_gpu` de material o un `ImTextureID` de ImGui encuentra su textura GL.
- **Frame GL** (`src/gfx/dx12/o3d/gl_render.cpp`): mismas reglas de visibilidad, distancia, frustum, tamaño
  en pantalla, fases de render y orden de pasadas que `populate_command_list`; GLSL portado del shader
  OMSI (sol, ambiente hemisférico, relleno nocturno, niebla, AgX). Reverse-Z con `glClipControl` (o
  remapeo en el VS), escena en un FBO RGBA8 + depth 32F escalable (`render_scale`), UI con
  `imgui_impl_opengl3` (vendorizado en `src/third_party/imgui_gl3`, MIT). Log `PERF60 gl …`.
- **Todavía no en OpenGL**: sombras CSM, agua, domo del cielo/nubes (degradé simple), espejos, coronas,
  rayos de luz, SMAA, luces puntuales, mapas PBR de BeamNG, gizmo de ejes, panel HTML Ultralight, posición exacta de la
  cámara (la vista F1 puede temblar lejos del origen del mapa).

## Vulkan en GPUs AMD viejas
El `dxgi.dll` incluido (DXVK 3.1.1) exige `VK_KHR_load_store_op_none`; los drivers AMD de Polaris/Vega/GCN3
(RX 570, Vega 11, Radeon R5 de los A6) no la tienen: DXVK no encuentra adaptador y el editor salta solo a
OpenGL. (Además se corrigió que `vulkan_available()` cargaba `vulkan-1.dll`, que carga el `dxgi.dll` del
sistema y hacía fallar siempre la precarga de vkd3d.)

## Modo laptop (`omsi/perf_profile.hpp`)
`FEDITOR_PERF=laptop|normal|auto`; en `auto` se activa con ≤ 2 CPUs usables o ≤ 4,5 GB de RAM.
- Primera vez en esa PC (se guarda `laptop_defaults=1`, después mandan tus cambios): sin sombras ni rayos
  de sol, texturas 256 px, radio visual ≤ 300 m, tile radius 1, objetos chicos lejanos fuera (0,25 %),
  autos estacionados como cajas, sin animaciones de UI, vsync.
- Siempre: escena 3D a 0,75 de resolución desde 900 px de alto (D3D12 y OpenGL; la UI queda nítida;
  `FEDITOR_RENDER_SCALE` la fija), mapa de sombras ≤ 1024.
- Hilos: los pools miran la afinidad del proceso, y los hilos de carga de tiles corren debajo del hilo
  principal.

## Simulación A6-9220C / Radeon R5 / 4 GB (2026-12-19)
Berlin-Spandau, cámara girando (sin reuso de frame), 4 vistas a nivel de calle + 2 vistas altas, vsync off.
"2 núcleos" = afinidad a 2 núcleos físicos desde el arranque (`start /affinity 5`). Herramientas:
`OMSI_SHOT_CAM[_T0/_DT/_SPIN/_QUIT]`, `FEDITOR_ADAPTER=vega`, `OMSI_BENCH_NO_VSYNC=1`.

| Backend / GPU / perfil | fps medio | frame CPU | GPU | RAM pico |
|---|---|---|---|---|
| D3D12 Vega 11, 2 núcleos, perfil normal (radio 2000 m, sombras) | ~100 | 8 ms | 7,5–8 ms | 450 MB |
| D3D12 Vega 11, 2 núcleos, **laptop** | ~245 | 4,6 ms | 1,9 ms | 400 MB |
| D3D12 RX 570, 2 núcleos, laptop | ~365 | 2,5 ms | 1,0 ms | 360 MB |
| OpenGL RX 570, 2 núcleos, laptop | ~250 | 3,9 ms | 1,15 ms | 450 MB |
| Vulkan | no arranca en estos drivers AMD → OpenGL | | | |

Extrapolación al A6 (CPU Excavator 1,8 GHz ≈ ×2,5 más lenta por hilo que el Ryzen 3400G; R5 de 3 CU ≈ ×5–8
más lenta que la Vega 11 según cómputo/ancho de banda): **D3D12 laptop** ≈ 11–12 ms de CPU y 10–15 ms de GPU
→ 60 fps con vsync alcanzables, con poco margen; **OpenGL laptop** ≈ 10–12 ms de CPU (más el overhead del
driver GL de AMD) y 11–18 ms de GPU → 50–60 fps. Con el perfil normal el A6 quedaría en ~15–20 fps (las
sombras solas cuestan ~4 ms en la Vega). Es una estimación: no se probó en un A6 real.

## WARP y el objetivo de 30 fps (nota original)
WARP rasteriza en la CPU: en X10 Berlin se espera muy por debajo de 30 fps (sin medir: las pruebas visuales automáticas están desactivadas). Un backend OpenGL (o D3D11)
que llegue a 30 fps exige portar el renderer a un RHI (Diligent Engine soporta GL/D3D11/D3D12/Vulkan,
Apache-2.0) — estimado en semanas: ~18 k líneas de `src/gfx/dx12/` y todos los shaders HLSL.

# Monitores

- **Dónde abre**: launcher (Monitor, Pantalla completa) o Vista > Monitores. Se guarda en `feditor_monitors.txt`, junto al
  exe. Si el monitor elegido no está conectado, abre en el principal. "Pantalla completa" es una ventana sin bordes.
- **Segundo monitor** (`src/ui/second_window.cpp`): herramientas, segunda vista 3D o las dos. Usa el monitor donde no está
  el editor; si se desconecta, los paneles vuelven a la ventana principal. Sólo con D3D12, no con OpenGL.
- **Segunda vista** (`src/ui/second_view.cpp`): otra cámara sobre la misma escena; sin segundo monitor es una ventana
  flotante (Vista > Segunda vista 3D). Muestra lo que está cargado alrededor de la cámara principal, sin agua ni lluvia.
- **Cómo funciona**: hay un solo contexto de ImGui. Lo que va al segundo monitor vive en x >= 16384 del plano; mientras
  existe un `second::Area` el "main viewport" es esa zona. La ventana secundaria dibuja las mismas listas corridas.
- **Probar con un solo monitor**: `FEDITOR_FAKE_MONITORS=2` hace pasar las dos mitades del principal por dos monitores.

## Resolución, ventana y pantalla completa

- Ajustes > Gráficos > Pantalla (`src/ui/display_mode.cpp`): ventana (con tamaño), sin bordes, o completa con la resolución y
  la frecuencia que informa el monitor. La completa pregunta "¿Conservar cambios?" y vuelve sola a los 15 s; se guarda
  (`feditor_display.txt`) recién al aceptar. Al arrancar se usa sólo si ese monitor todavía tiene ese modo.
- Con otro programa adelante (Alt+Tab) la completa se minimiza y Windows recupera su resolución; los diálogos propios y el
  segundo monitor no la minimizan. F11 sale de ella.

## Escalado de la imagen

- `render_scale` menor a 1 calcula la vista 3D más chica; la interfaz va siempre a resolución completa. "Simple" es la
  ampliación bilineal; "FSR 1" es el de AMD (`third_party/fsr1`, leído junto al exe; sin esos archivos, queda la simple).
- "FSR 3.1" (`src/gfx/upscale.cpp`, `src/gfx/dx12/o3d/temporal.cpp`): `amd_fidelityfx_dx12.dll` junto al exe. Dibuja sin MSAA y
  corrida una fracción de píxel por cuadro. Los vectores salen de la profundidad (cámara) y de volver a dibujar los vehículos
  que se movieron y los árboles con viento; agua y lluvia van a la máscara reactiva. Si falla, sigue con FSR 1 y avisa en el log.
- Escala automática: `HelloO3dRenderer::set_dynamic_scale` dibuja en una esquina de las mismas texturas, sin recrear nada.
- "DLSS" (`src/gfx/streamline.cpp`): experimental, nunca probado en una placa RTX. Nada de NVIDIA está en el repo ni en el
  paquete: quien lo quiera baja Streamline (https://github.com/NVIDIA-RTX/Streamline/releases) y deja `sl.interposer.dll`,
  `sl.common.dll`, `sl.dlss.dll` y `nvngx_dlss.dll` junto al exe. Se cargan sólo con una placa NVIDIA y con DLSS elegido, después
  de verificar la firma, por la vía que Streamline documenta para programas que no lo enlazan (envuelve la cadena de imágenes).
  Usa los mismos vectores, profundidad y corrimiento que FSR 3.1; al 100 % es DLAA. Si algo falla, sigue con FSR y el log dice
  por qué; si cierra el editor, `feditor_dlss.txt` lo deja apagado en el arranque siguiente.

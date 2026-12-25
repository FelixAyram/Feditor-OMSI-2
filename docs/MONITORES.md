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

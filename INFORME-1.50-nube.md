# Feditor 1.50, lo hecho en la nube

Rama `claude/nice-lamport-iwtodq`. Nada se fusionó a `main` ni se publicó.

## Medido acá (procesador, sin placa de video)

| Qué | 1.49 | Ahora |
|---|---|---|
| Tráfico, cruce con 75 autos | 931 µs por paso | 640 µs (−31 %) |
| Lo mismo con tu bus en el medio | 1112 µs | 745 µs (−33 %) |
| Vereda, 20 personas | 1,9 µs | 1,8 µs |
| Bus en la parada, 12 personas | 9,7 µs | 9,3 µs |
| Choque preciso, 40 autos y 3 al lado del bus | 1,2 µs | 2,0 µs |
| Huesos de una persona | 1,1 µs | 1,8 µs con animaciones nuevas (vienen apagadas) |
| Pájaros, perros, ratas, hojas y basura | no estaban | 14 µs, 42 modelos distintos en pantalla, 32.700 triángulos, 3,8 MB |

El tráfico decide lo mismo que antes: los tests comparan cada búsqueda rápida del lugar del auto con la completa.
Los FPS reales no se midieron: faltan en la PC.

Modelos, triángulos de cerca (antes → ahora): paloma 370 → 646, perro 1128 → 1442. De lejos quedan unos 160 y 580.

## Probado en la nube

- openOMSI: 1084 tests bien, 0 mal. Biblioteca Rust de Feditor: 197 bien, 2 mal. Los dos son de mandos y ya fallaban antes
  (`a_gamepad_edits_while_nobody_drives…` y `a_hat_held_from_before…`).
- En Linux, `src/test/linux_tests.sh clean room surface elsewhere`: bien. `node relay/test.mjs`: 22 bien.
- El C++ de Windows sólo pasó una revisión de sintaxis con mingw (38 archivos). Lo que marca son cosas que le faltan a mingw, no
  errores nuevos. **No se compiló con Visual Studio ni se abrió el programa.** `coop_session.cpp` no se pudo revisar así
  (falta `natupnp.h`), pero compila y pasa en la prueba de Linux.

## Compilar en la PC

1. `build.bat` aplica `patches/openOMSI-1.50-nube.patch`. Sin ese parche la biblioteca Rust no compila.
2. `python tools/traducir.py` traduce los textos nuevos con la página de Google. Desde la nube Google no contesta.

## Mirar en Windows

**FPS, hasta 3 % de diferencia.** Mismo mapa, lugar, cámara y hora, con el panel de rendimiento, 60 segundos cada vez:
- `FEDITOR_WILD=0` contra normal (animales); `FEDITOR_CLIPS=0` contra `1` (animaciones).
- Árboles nuevos: apagados y prendidos. Usan cerca del doble de memoria en las copas.
- Interiores: a 10 m de una fachada, con y sin `assets/rooms/rooms.dds`, reiniciando. En un dibujador por procesador, la fachada a
  pantalla completa tardó 7 a 12 % más, así que **los interiores son lo que más puede pasarse del 3 %**.
- "Detección realista del material" prendida y apagada en una calle de adoquines.

**Menú de inicio.** Abrir un mapa desde el menú en DirectX 12, Vulkan y OpenGL: el paso del menú al editor es lo más delicado.
Probar "Conducir", "Abrir sólo para ver", cerrar y un segundo mapa. `FEDITOR_START_TEMPLATE=1` vuelve al modo anterior.

**Cabina.** Con O apagado, pasar por un botón del bus y por uno de un `.sco` a menos de 50 m: nombre arriba, variable abajo, y clic.

**Interiores, relieve y sonidos.** Prender "Interiores en las ventanas" y "Profundidad de paredes y calles" (vienen apagados). El
registro debe decir `window rooms: 38 photographed rooms`. Andar por asfalto, adoquín, baldosa y ripio con `FEDITOR_TYRE_LOG=1`.

**Mapas en otro disco.** Crear uno vacío, abrirlo en Feditor y en OMSI, mover uno grande, cancelar a la mitad y traerlo de vuelta.
Desconectar el disco y mirar la lista y el limpiador.

**Limpiador.** Analizar, mover una carpeta chica y restaurarla. Lo quitado va a `<OMSI>\.feditor\limpieza\<fecha>`.

**Enlace para IA.** Crear el enlace, pedir árboles, "Aplicar", Ctrl+Z y "Cortar". Pedir que borre: debe negarse. Cerrar
`cloudflared.exe`: debe avisar con el enlace nuevo. Probar copiar y pegar con ChatGPT gratis.

## Límites

- Interiores, relieve y detección del material: sólo DirectX 12. Las copas nuevas de los árboles no están en OpenGL.
- Las animaciones nuevas vienen apagadas; son 11, sacadas de un paquete de 89.
- Muy cerca de una vidriera, algunos pisos y muebles se ven estirados.
- Las rejillas sólo suenan si son una textura propia bajo la rueda.
- Las estaciones siguen los meses del hemisferio norte.
- Los autos todavía pueden retroceder sin bocina a más de 90 m, al estacionar o tras 45 s trabados frente a otro auto.
- La rampa se reconoce por variables del bus con "ramp" en el nombre.
- En un mapa de otro disco, sus objetos, splines y fotos aéreas siguen en el disco de OMSI.
- La dirección del enlace de Cloudflare cambia cada vez. Una fija necesita una cuenta del autor: no se hizo.
- No se probó el enlace con ninguna cuenta real de IA.
- El README de la 1.49 dice que el MCP sólo funciona dentro de la PC: corregirlo en las notas de la 1.50.
- En `main` sigue el parche viejo de openOMSI, el de la 1.48.

## Fuentes de las medidas de los animales

[Paloma](https://en.wikipedia.org/wiki/Rock_dove), [aleteo](https://cob.silverchair.com/jeb/article-pdf/3381492/jexbio_176_1_31.pdf),
[rata](https://gbif.org/species/197825758), [bóxer](https://thekennelclub.org.uk/breed-standards/working/boxer) y
[Jack Russell](https://ukcdogs.com/jack-russell-terrier). Gaviota, gorrión y labrador salen de conocimiento general.
Las habitaciones son de [Poly Haven](https://polyhaven.com), CC0. Los sonidos de ruedas se generan, no son grabaciones.

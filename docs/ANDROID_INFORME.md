# Feditor para Android: informe

Aplicación propia en `android/`, inspirada en openOMSI pero sin código de su app, sus pantallas ni sus controles. Usa los
lectores de mapas, el generador de líneas (`src/routegen`) y la simulación de vehículos (`ffi/omsi_vehicle_ffi`) de este
repositorio.

## Qué hace

| Etapa | Estado |
|---|---|
| 1. Carpeta y mapas | Elegís una carpeta (propone `Download/Feditor`); detecta OMSI 2, add-ons, `.zip` y buses; dice qué le falta a cada mapa y lo dibuja por zonas |
| 2. Conducir | Volante, pedales, puertas, luces y cámaras táctiles, tránsito, gente y paradas |
| 3. Editar | Mover, girar, agregar, duplicar y borrar objetos y calles; altura del terreno; deshacer; guarda con copia previa en `Feditor_backup` |
| 4. Crear mapas | De una línea real (ciudad y número, o enlace de OpenStreetMap) o de una zona, con casas y fotos aéreas |

## Qué no hace todavía

- Mods de Proton Bus: se detectan y se listan, no se abren.
- Archivos `.rar` y `.7z`: hay que descomprimirlos antes.
- Mapas de noche, espejos, textos sobre objetos y texturas que se desplazan: no se dibujan.
- Crear mapas desde un archivo GTFS, ampliar un mapa ya creado o editar horarios: solo en la PC.
- Para crear un mapa hace falta el «acceso rápido» a los archivos: son miles de archivos y por el selector de Android tardaría horas.
- Mientras se crea un mapa, Feditor tiene que quedar abierto en pantalla.

## Diferencias con la PC al crear mapas

Fotos aéreas de Esri a 1024 puntos por zona; fachadas a la mitad de tamaño; sin decoración de objetos reales. Las fotos no oficiales
de Google, que son las habituales en la PC, rechazaron las descargas de la prueba.

## Memoria medida

Medida en Linux, con dibujo por software; **en un celular todavía no se midió**.

| Caso | Memoria del proceso |
|---|---|
| Conducir 60 s en el mapa de prueba, a 320x180 | 290 MB, estable |
| Ver un mapa creado de 3 zonas, a 960x540 | 372 MB |
| Crear un mapa de 3 zonas (480 casas) | 723 MB de pico |
| Crear un mapa de 12 zonas (2040 casas) | 1003 MB de pico |

## Qué se probó y dónde

- **Linux:** 88 comprobaciones de mapas y edición y 16 de conducción, sin fallos. Mapas creados con datos reales de Mar del Plata (línea 562 y una zona de la costa).
- **Emulador (Android 14):** elegir carpeta, detectar, «Ver qué le falta», abrir y mover un mapa. Lo demás (editar, guardar, conducir, crear mapas) tiene su prueba escrita, pero todavía no hay un resultado completo.
- **Celular real:** la primera versión abrió y dibujó un mapa de OMSI, con las caras al revés (corregido después). Conducir y crear mapas no se probaron todavía en un celular.
- **PC:** dos archivos compartidos cambiaron (`src/map/map_create.cpp` y `src/routegen/route_map_gen_build.inc.cpp`), solo en la parte que no es de Windows. La versión de Windows no se compiló acá, y falta abrir en la PC un mapa guardado o creado en el celular.

## Probar en el celular

1. Instalá `Feditor-android.apk` (permití instalar de orígenes desconocidos). Si decía que la firma no coincide, desinstalá la versión anterior: los mapas de la carpeta no se borran.
2. Copiá tu OMSI 2, o solo `maps`, `Sceneryobjects`, `Splines`, `Texture` y `Vehicles`, a `Download/Feditor`.
3. Abrí Feditor, elegí esa carpeta y tocá un mapa. «Ver qué le falta» lista los archivos que no están.
4. Editar: «Objetos», elegí uno, tocá el suelo, movelo, guardá. Abrí el mismo mapa en la PC.
5. Conducir: elegí un bus; motor, freno de mano, D, acelerar.
6. Crear: «Crear mapa», por ejemplo Mar del Plata, línea 562, 3 zonas, con wifi.
7. Si algo falla: menú, «Acerca de», y mandá el registro.

## Construir

`ANDROID_HOME=… android/build.sh` deja `android/out/Feditor-android.apk` (SDK, NDK r27, cmake, ninja, JDK 17, Rust y python3 con Pillow).
La firma es de prueba y se crea en cada equipo; no está en el repositorio. GitHub Actions deja la misma APK como artefacto
`Feditor-android`, con otra firma de prueba.

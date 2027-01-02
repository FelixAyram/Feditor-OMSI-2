# Feditor para Android: informe

Aplicación propia en `android/`, inspirada en openOMSI pero sin código de su app, sus pantallas ni sus controles. Usa los
lectores de mapas, el generador de líneas (`src/routegen`) y la simulación de vehículos (`ffi/omsi_vehicle_ffi`) de este
repositorio.

## Qué hace

| Etapa | Estado |
|---|---|
| 1. Carpeta y mapas | Elegís una carpeta (propone `Download/Feditor`); detecta OMSI 2, add-ons, `.zip` y buses; dice qué le falta a cada mapa y lo dibuja por zonas |
| 2. Conducir | Volante, flechas o inclinar el celular; puertas, luces y cámaras táctiles; punto de entrada, recorrido, horario, hora y fecha a elección; minimapa; tránsito que ve al bus, gente y paradas |
| Mapa vivo | Scripts `.osc` de los objetos, textos sobre los objetos, noche con faros, faroles y luz interior |
| 3. Editar | Mover, girar, agregar, duplicar y borrar objetos y calles; altura del terreno; deshacer; guarda con copia previa en `Feditor_backup` |
| 4. Crear mapas | De una línea real (ciudad y número, o enlace de OpenStreetMap) o de una zona, con casas y fotos aéreas |

## Qué no hace todavía

- Mods de Proton Bus: se detectan y se listan, no se abren.
- Archivos `.rar` y `.7z`: hay que descomprimirlos antes.
- Los espejos no se dibujan y los objetos del mapa no suenan.
- De noche se calculan hasta 8 luces a la vez en la imagen: las más cercanas.
- Crear mapas desde un archivo GTFS, ampliar un mapa ya creado o editar horarios: solo en la PC.
- Para crear un mapa hace falta el «acceso rápido» a los archivos: son miles de archivos y por el selector de Android tardaría horas.
- Mientras se crea un mapa, Feditor tiene que quedar abierto en pantalla.

## Idiomas

Los 18 de la PC. Español e inglés, escritos a mano; los otros 16 son traducción automática de Google (`android/translate.py`) y nadie los revisó.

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

- **Linux:** 132 comprobaciones de mapas, edición, scripts, horarios y luces y 16 de conducción, sin fallos. Mapas creados con datos reales de Mar del Plata (línea 562 y una zona de la costa).
- **Emulador (Android 14):** elegir carpeta, detectar, «Ver qué le falta», abrir, mover, editar y guardar un mapa. Conducir arranca, pero todavía no hay un resultado completo de esa prueba ni de la de crear mapas.
- **Celular real:** la primera versión abrió y dibujó un mapa de OMSI, con las caras al revés (corregido después). También se condujo; aparecieron partes transparentes y tránsito que no veía al bus (corregidos). Lo nuevo (pantalla de manejo, minimapa, recorridos, noche, 60 imágenes por segundo) no se probó todavía en un celular, ni se midieron ahí memoria y velocidad.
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

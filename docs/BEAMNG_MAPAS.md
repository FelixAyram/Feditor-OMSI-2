# Mapas entre OMSI 2 y BeamNG.drive

Código: `src/beamng_convert/`, cabecera `include/omsi/beamng_map.hpp`, prueba `src/test/beamng_test.cpp`.

**Estado:** probado con archivos, no en los juegos: **nadie abrió todavía un mapa convertido en BeamNG ni en OMSI.** El lector de
`.cdae` versión 31 sólo se probó con un archivo armado por la misma prueba.

Niveles reales de la comunidad que pasaron de BeamNG a OMSI y volvieron a BeamNG. De cada uno se compararon los vértices de los
objetos sueltos: ninguno se corrió más de 2 cm. No están en el repositorio.

| Nivel | De dónde salió | Qué dio en OMSI |
|---|---|---|
| Learn To Fly (formato viejo, 2016) | Lo pasó FelixAyram; recurso 1211 de beamng.com | 16 tiles, 215 objetos, 364 árboles |
| German Autobahn (sin terreno) | <https://www.beamng.com/resources/german-autobahn.23023/> | 267 tiles, 3930 splines, 219760 árboles |
| River Highway (8 x 8 km) | <https://www.beamng.com/resources/river-highway.18662/> | 784 tiles, 35645 splines, 8958 objetos, 230049 árboles, en unos 50 s |

Otros seis, gratis y de la página oficial, pasaron de BeamNG a OMSI; cinco volvieron a BeamNG. En una comparación anterior, de los
objetos que pasaron, casi todos los vértices quedaron en su lugar; lo que no coincidía quedaba fuera del terreno (ya se convierte),
iba en versión simple o era contenido agregado (prefabs y postes). De Car Jump Arena no se pudieron comparar los vértices.

| Nivel | De dónde salió | Qué dio en OMSI |
|---|---|---|
| Advanced Island Redux (formato viejo) | <https://www.beamng.com/resources/advanced-island-redux.1399/> | 198 tiles, 12616 splines, 2321 objetos |
| Rutas Argentinas | <https://www.beamng.com/resources/rutas-argentinas.21122/> | 133 tiles, 15892 splines, 8603 objetos, 12916 árboles |
| San José Stripe California | <https://www.beamng.com/resources/san-jose-stripe-california.40916/> | 7733 calles, 157 cruces con semáforo, 900 carriles que esperan la luz |
| Spring Grove Pensylvania | <https://www.beamng.com/resources/spring-grove-pensylvania.38085/> | 784 tiles, 104878 árboles, 8 cruces con semáforo |
| RLS Industrial Village | <https://www.beamng.com/resources/rls-industrial-village.37915/> | 153 tiles, 20338 splines, 5292 objetos, 23124 árboles |
| Car Jump Arena (100 km de largo) | <https://www.beamng.com/resources/car-jump-arena.1362/> | 435 tiles, 1563 objetos. No vuelve a BeamNG: pasa de 40 km de lado |

Los semáforos de San José y Spring Grove se compararon después de ir y volver: 880 de 897 y 35 de 37 tienen a menos de 12 m uno
original con el mismo ciclo, segundo a segundo.

Un mapa real de OMSI pasó a BeamNG: Region Grundorf V4, de Erilambus, SGTVP, TobiB. y cedric p.
(<https://www.modhoster.com/mods/region-grundorf>): 198 tiles, 6211 splines, 7604 objetos, 52606 árboles, 833 caminos de tránsito y 47
puntos de aparición, 19 cruces con semáforo y 97 semáforos que se prenden. Otros 196 quedaron apagados, la mayoría porque su cruce es
del juego base. Se probó sin OMSI instalado, así que faltaron las calles y objetos que vienen con el juego. Todas las
texturas que nombra el `.zip` están adentro.

## De BeamNG a OMSI

| En BeamNG | En OMSI |
|---|---|
| Terreno `.ter` | Tiles de 300 m con 61x61 alturas. Avisa cuánto detalle se pierde, en promedio y en el peor lugar |
| Capas del terreno | Hasta diez texturas de suelo, con sus máscaras |
| DecalRoad | Splines `.sli` con arcos, pendiente y peralte. Con `drivability` mayor que 0 llevan carriles para el tránsito. Las invisibles quedan como spline que sólo se ve en el editor |
| MeshRoad | Spline con tapa, costados y fondo |
| TSStatic (`.dae`, `.cdae` versión 31) y Prefab | `.o3d` y `.sco`, con choque sólo en las paredes, o manejables si son puentes, rampas o pisos |
| Bosque | Árboles de OMSI (Trees_MC) del mismo alto; si no están instalados, uno dibujado por Feditor. Lo que no es árbol va como objeto |
| WaterPlane, WaterBlock, River | El agua del tile. En OMSI ocupa el tile entero: avisa si puede inundar terreno bajo |
| PointLight, SpotLight | Luces que se prenden de noche con los faroles |
| SpawnSphere | Puntos de entrada |
| Semáforos (`signals.json`) | Cada ciclo es un cruce invisible con `[traffic_lights_group]`. 4 m del carril pasan a ser del cruce y ahí espera el tránsito. Al costado va un semáforo de Feditor que se prende |

Se leen los dos formatos de nivel: el nuevo (`items.level.json`) y el viejo, hasta 2018 más o menos (`.mis`, `.cs` y `.forest`, en
`src/beamng/bng_torque.cpp`). Los `.cdae` viejos (versión 26) no se leen: se usa el `.dae` que traen al lado.

No pasan: agujeros del terreno, calcomanías sueltas, pasto suelto, sonidos, humo, zonas con programa, vehículos puestos.
Lo que el nivel tiene fuera de su terreno también pasa: se agregan tiles con suelo inventado, hasta 1500 en total.
Un modelo de más de 120000 caras pasa en su versión simple, si trae una.

Semáforos: los del nivel quedan como adorno apagado, porque OMSI no puede prender esos modelos. Los que titilan quedan fijos. Si hay
dos en el mismo lugar con luces distintas (por ejemplo, uno sólo para doblar) queda el primero. Los carteles de pare y de ceda el
paso no mandan en OMSI.

El tránsito de OMSI sigue cada calle pero no dobla en las esquinas: los cruces se ponen a mano en el editor.

**Contenido del juego base:** nunca se copia. Un objeto del juego se reemplaza por una caja lisa del mismo tamaño y una
textura por un color liso, y todo queda en la lista de avisos. Para medir esos objetos hace falta indicar la carpeta de BeamNG;
sin ella quedan afuera. Los niveles que vienen con el juego se rechazan. Si el autor de un mod copió archivos del juego adentro
de su nivel, el programa no lo puede saber: pedile permiso al autor y revisalo antes de repartir el mapa.

## De OMSI a BeamNG

| En OMSI | En BeamNG |
|---|---|
| Terreno y texturas de suelo | `.ter` y materiales de terreno. Baja un poco debajo de las calles para no taparlas |
| Splines | Mallas `.dae` con textura y choque, una por tile |
| Objetos `.o3d` y `.x`, cruces | `.dae` con sus materiales |
| Árboles | Bosque (`forest4.json`) |
| Carriles de autos | DecalRoad transparentes de un solo sentido, unidos de punta a punta |
| Agua | WaterBlock. Los tiles vecinos de igual altura se juntan |
| Luces de faroles (`[maplight]`) | PointLight, hasta 400. Quedan prendidas también de día |
| Semáforos de autos | `signals.json`, con el mismo ciclo. La cabeza conserva su modelo y se le agregan tres luces. Si hay rojo y amarillo juntos, o luz apagada, sale también `signalControllerDefinitions.json` |
| Puntos de entrada | SpawnSphere. Si no hay, se pone uno en la primera calle |

Sale un `.zip` con `info.json`, `main.level.json`, los grupos `items.level.json`, `art/` y `forest/`. Los JSON van sin BOM. Nunca pisa
un `.zip` que ya existe: le pone un número.

Semáforos que no pasan: los de peatones, tranvías y buses quedan apagados, y los pasos a nivel quedan abiertos porque en BeamNG no hay
trenes. Los que esperan un pedido (un botón, un bus) siguen siempre el mismo ciclo. Las tres luces usan `colorPaletteMap` con los colores
que el juego le pasa al objeto: así lo dice la documentación de BeamNG, pero **falta verlo en el juego**. De noche pueden verse
oscuras, porque no emiten luz propia.

No pasan: horarios, paradas, sonidos, textos que OMSI dibuja, vías de tren.
Lo que no hizo Feditor va como algo liso del mismo tamaño, salvo que se marque `others` (con permiso de sus autores). Los `.o3d`
cifrados se saltean siempre: sólo se usa su tamaño.

## Probarlo en la PC

1. Compilar como siempre. El programa de prueba se llama `beamng_test`.
2. Correrlo sin nada más: hace su propio nivel en la carpeta temporal y tiene que terminar en `0 bad`.
3. Un mapa de OMSI a BeamNG:

   ```bash
   beamng_test out "C:\...\OMSI 2" "Carpeta del mapa" "%LOCALAPPDATA%\BeamNG\BeamNG.drive\current\mods" mi_mapa
   ```

   La carpeta de mods cambia según la versión del juego; en BeamNG se abre desde el administrador de mods.
4. Abrir el nivel en BeamNG y mirar:
   - que el terreno suba y baje para el mismo lado que en OMSI y que no tape las calles;
   - que los carteles se lean bien (no en espejo) y que no falten caras;
   - que el auto aparezca sobre la calle, mirando para donde va el punto de entrada;
   - que se choque con las casas y se maneje sobre calles y puentes;
   - que los semáforos cambien de color, que se vea una sola luz por vez y que el tránsito pare en rojo;
   - que el tránsito circule por su carril (tecla F11, capa de navegación) y qué hace en los cruces;
   - que el suelo tenga textura y no se vea negro;
   - que el agua esté a su altura y las luces no sean demasiado fuertes.
5. Un mod de nivel a OMSI (el último dato es la carpeta del juego, opcional):

   ```bash
   beamng_test in "C:\...\OMSI 2" "C:\...\nivel.zip" "Mapa nuevo" "" "C:\...\BeamNG.drive"
   ```
6. Abrir el mapa primero en Feditor y después en OMSI y mirar lo mismo: alturas, calles apoyadas, objetos sin espejo, puntos de
   entrada, tránsito.

## Lo que tiene que llamar la ventana

Todo está en `include/omsi/beamng_map.hpp`, espacio `omsi::beamng_map`:

- `list_levels(source)`: los niveles de un `.zip` o carpeta, para elegir.
- `run_import(ImportOptions, Progress)` y `run_export(ExportOptions, Progress)`: bloquean, así que van en un hilo propio.
- `Progress`: `frac` (0 a 1), `done`, `ok` y `cancel` se leen y escriben sin candado. `stage`, `error`, `notes`, `lost` y `out` se leen con
  `mu` tomado. Poner `cancel` en `true` corta y borra sólo lo que esa corrida creó.
- `Progress::lost`: lo que no se pudo pasar: qué es, su nombre, por qué y cuántas veces.
- `clean_level_name(nombre)`: el nombre que acepta BeamNG. `find_mods_dir()`: la carpeta de mods de esta PC, vacía si no hay.
- En `ImportOptions`, `center_x`, `center_y` y `radius_m` importan sólo una parte del nivel. Entran hasta 1500 tiles.

Los textos usan `tr_lit`; faltan sus traducciones a los otros idiomas.

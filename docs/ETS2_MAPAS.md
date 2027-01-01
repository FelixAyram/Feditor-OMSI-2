# Mapas entre Euro Truck Simulator 2 y OMSI 2

El código está en `src/ets2/` y la cabecera en `include/omsi/ets2_map.hpp`. No depende de Windows ni de la ventana.

**Importante:** lo que dice «probado» está probado con archivos. **Nadie abrió todavía el resultado en Euro Truck Simulator 2 ni
en OMSI**, y tampoco se compiló todavía en Windows.

## De Euro Truck Simulator 2 a OMSI

| Del juego | En OMSI |
|---|---|
| Calles | Splines en arcos, con un `.sli` propio por tipo de calle: sus carriles, su ancho y sus líneas. Una sigue a la otra. |
| Terreno de calles, terrenos sueltos y parches | La red de 5 m de OMSI. Debajo de las calles queda un poco más bajo. |
| Cruces prefabricados | Un objeto con sus carriles para la IA y sus semáforos (los tiempos del juego). Los del mod llevan su modelo; los del juego, asfalto liso. |
| Cruces cuyo archivo no está | Uno simple entre sus calles, con un carril por mano. |
| Modelos del mod | Su modelo y sus texturas (`.o3d`, `.sco`). |
| Modelos del juego | Una caja lisa del mismo tamaño. No se copia nada de SCS. |
| Árboles | Los de OMSI (`Trees_MC`), de la misma altura. |
| Carteles | Los del mod, con su modelo y sin las letras. Los del juego, una placa lisa. |
| Punto de entrada | Uno, «Inicio», en el carril más cerca del centro. |
| Tránsito | La lista de autos de OMSI y una densidad según la hora. |

No pasa: filas de casas (el juego las arma solo), cercos y cables, objetos animados, empresas, garajes, surtidores, ferris,
disparadores, sonidos, peatones, postes de semáforo (el tránsito los respeta, el poste hay que ponerlo), texturas guardadas con
GDeflate, y todo lo cifrado. Los puentes y túneles del juego quedan afuera porque una caja cerraría la calle.

**American Truck Simulator** usa los mismos archivos: sus mapas también pasan a OMSI, eligiendo como `game_dir` la carpeta de ATS.
Al revés, de OMSI sale sólo un mapa para ETS2: la calle y el pasto elegidos son de ETS2.

**Mods que agregan zonas** al mapa del juego (`europe`, `usa`) y no traen un mapa propio: se convierte sólo lo que agrega el mod
(`MapInfo::addon`); con `whole_map = true`, también lo del juego. Casi siempre hay que elegir un radio: en OMSI entran hasta
1.500 tiles.

**Sin la carpeta del juego** faltan los carriles, los cruces y los tamaños de casi todo: hay que elegirla.

### Mapas con candado

Hay mods que no están cifrados: sólo están marcados como si lo estuvieran. Con `ImportOptions::open_locked` (en la consola,
`--locked`) se abren los de estas tres clases:

- un `.zip` que dice tener contraseña y no la tiene;
- un `.scs` HashFS sin la lista de sus archivos: las partes del mapa se buscan por su nombre (`europe`, `usa` y las palabras del
  nombre del archivo) y las definiciones por lo que dicen;
- los `.sii` revueltos («3nK»).

Viene apagado. Es para uso propio: el mapa que sale no se reparte sin permiso de su autor, y el programa lo avisa. Lo cifrado de
verdad (un `.zip`, `.7z` o `.rar` con contraseña, los `.sii` «ScsC») sigue cerrado: hay que pedírselo al autor.

Las calles se dibujan de nuevo con asfalto de Feditor, así que lo que esté pintado en la textura de la calle no pasa. Lo que es un
objeto del mod (un cartel, una pintada sobre una pared) queda en `Sceneryobjects\feditor_ets2_<mapa>\texture` y se puede cambiar
ahí, o borrar el objeto en el editor.

## De OMSI a Euro Truck Simulator 2

Sale un mod con un mapa aparte, en tamaño real.

| De OMSI | En el juego |
|---|---|
| Splines con carriles para autos | Calles del juego (`ger1` si no se pide otra): deberían tener tránsito y GPS. |
| Terreno | Franjas de terreno con las mismas alturas y un pasto del juego. |
| Cruces (`.sco` con carriles) con 2 a 5 calles que llegan a ellos | Un prefabricado propio, con un carril por mano, semáforos y puntos para el GPS. |
| Otros cruces y pisos | Un modelo para manejar encima, sin tránsito. |
| Objetos hechos con Feditor | Su modelo y sus texturas (`.bmp`, `.tga`, `.dds`, `.png`, `.jpg`). |
| Objetos de otros autores | Una caja o un piso liso del mismo tamaño. Con `others = true` van como son: sus autores tienen que estar de acuerdo. |
| Árboles | Uno simple hecho por Feditor, de la misma altura. |
| Primer punto de entrada | Donde abre el editor del juego. |

No pasa: calles de una mano o de más carriles (salen con la calle elegida), veredas, vías, sonidos, luces, recorridos y
horarios, modelos `.o3d` cifrados, semáforos sin verde y rojo fijos. No se crean ciudades, garajes ni empresas.

**Los modelos necesitan un paso más.** El juego sólo carga lo que hacen las Conversion Tools de SCS (gratis). Feditor deja los
modelos en el formato que ellas toman, en una carpeta aparte (`Progress::models`). Con `objects = false` salen sólo calles y
terreno, y no hace falta ese paso.

## Cómo probarlo en la PC

Un mapa de ETS2 en OMSI:

1. En la ventana, o con `ets2_test import <OMSI 2> <mapa> <carpeta nueva> <archivo .scs> --game <carpeta de ETS2>`. Para ver los
   nombres de los mapas: `ets2_test maps <archivo .scs>`. Si es muy grande: `--near x z radio`.
2. Abrí el mapa en Feditor y mirá calles, cruces y terreno.
3. Abrilo en OMSI desde «Inicio» y esperá a que aparezca el tránsito: mirá si cruza los cruces y si para en rojo.

Un mapa de OMSI en ETS2:

1. Empezá por un mapa chico y sin objetos. Exportá a `Documentos\Euro Truck Simulator 2\mod`, o con
   `ets2_test export <OMSI 2> <carpeta del mapa> <carpeta mod> <nombre>`.
2. Si hay modelos: poné la carpeta de `Progress::models` dentro de la de las Conversion Tools, escribí su nombre en
   `extra_mount.txt`, corré `convert.cmd`, y copiá lo que queda en `rsrc\<carpeta>\@cache` dentro de la carpeta del mod.
3. Activá el mod, abrí el juego con la consola habilitada y escribí `edit <nombre>`.
4. Usá *Map > Recompute map* y guardá.
5. Mirá el registro `game.log.txt`: ahí dice si falta una calle, un modelo o un cruce. Después manejá.

## Para la ventana

Todo en `omsi::ets2`. Las dos funciones largas van en un hilo propio.

- `list_maps(mods, game_dir, &notas, open_locked)`: los mapas que hay en esos archivos (`MapInfo`).
- `open_locked` va en las dos: una casilla apagada, «Abrir mapas con candado (sólo para uso propio)».
- `run_import(ImportOptions, Progress)`: `omsi_root`, `mods`, `game_dir`, `map`, `folder`, `radius_m` y `center_x/z` (0: todo),
  `terrain`, `objects`, `whole_map`. Un buen centro es `MapInfo::start_x/start_z`.
- `run_export(ExportOptions, Progress)`: `omsi_root`, `map_dir`, `mods_dir`, `name`, `title`, `author`, `terrain`, `scs`,
  `objects`, `others`, `models_dir`, y la calle y el pasto del juego (`road_look`, `road_variant`, `road_color`, `road_edge`,
  `ground`).
- `clean_name(texto)`: un nombre que el juego acepta. `find_mods_dir()`: la carpeta `mod` del usuario.
- `Progress`: `frac`, `stage` (avance), `cancel` (poner en `true` y esperar `done`: borra lo que escribió), `ok`, `error`,
  `notes`, `skipped` (lo que no se pudo pasar: qué, por qué y cuántos), `out`, `zip`, `models`. Los textos se leen con `mu`.

## Qué está probado

Con `ets2_test` (archivos hechos ahí mismo, en Linux con g++; el código también pasa por clang): archivos `.scs` de las dos
versiones, dañados y cifrados; sectores de ida y vuelta; un mapa de OMSI que va y vuelve con las calles a menos de 25 cm;
modelos, imágenes y cruces; que los carriles de las calles sigan en los del cruce; cancelar; no pisar nada.

Con mapas de otros, sólo para estudiar. Ni ellos ni sus modelos están en el repositorio:

- **N-Map / Niedersachsenmap 3.5**, de SNmaper (ETS2, versión 901), bajado de modhoster.com, donde lo publicó su autor: 380 km de
  calles, 1.007 tiles y 1.641 cruces. Sin la carpeta del juego, así que con cruces simples y sin casas.
- **indy500**, de *autodrome* de Vojta Molda (licencia MIT, GitHub), de una versión vieja (854): 1,2 km de calles, 4 tiles.
- **Otros 24 mods de mapas** (10 de ETS2 y 14 de ATS) bajados de modhoster.com, de versiones 876 a 907 (mods de 2020 a diciembre de
  2026). Se leyeron enteros todos sus sectores (más de 2.100) y de cada uno se convirtió todo, o un radio de 5 km si no entraba en
  OMSI. De ETS2: Paris Rebuild, Road to Athens, Trucker Meeting A7, Elbtal, Greece, Asia Dream, Heart of Africa, RusCentry,
  Beyond, Road into Wilderness. De ATS: Western Canada, Alaska Expansion, CanaMania, Eastern Expansion, Great America, Mid
  Atlantic, Michigan, Dakotas, North West, Hawaii, Vermont, Ecuador, Rock River, Alaska Ice Road. Todos sin la carpeta del juego.
- Con candado: Bulgaria in Focus (315 km de calles, 1.365 tiles) y Car Training Ground (85 km, 305 tiles). Sin `--locked` no se
  abren y el programa lo dice; con `--locked` se convierten enteros.
- **Tettau** (OMSI), bajado de omsiworld.com: 54 km de calles y 91.397 objetos. Volvió de ETS2 con sus 151 tiles y el terreno a
  8 cm de promedio (1 m o más en el 1 % de los puntos, sobre todo cerca de las calles).

## Qué falta comprobar

- Compilar en Windows con Visual Studio: con MinGW compila sin avisos, pero no se corrió.
- Abrir los dos resultados en los juegos: que carguen, que se pueda manejar, que el tránsito circule y pare en los semáforos.
- Importar con la carpeta del juego 1.60: se hizo con archivos chicos que la imitan.
- Que las Conversion Tools acepten los modelos y los cruces. Lo más dudoso son los semáforos y los choques de los cruces.
- En el terreno de ETS2 no se usan los perfiles de colinas ni los corrimientos de costado.

## Textos nuevos, sin traducir

La tabla de idiomas está en `src/ui/i18n_lit.cpp`. Faltan ahí:

- %.1f km de calles en %d partes, %d pedazos de terreno.
- %d cruces y edificios, %d objetos del mod, %d cajas de reemplazo y %d árboles.
- %d objetos (%d son árboles) y %d cruces con carriles.
- %d tiles, %.1f km de calles en %d splines.
- Abrilo una vez en el editor del juego y usá Map > Recompute map y guardalo: así rehace sus cuentas antes de jugar.
- Archivos cifrados
- Armando el .scs
- Buscando las calles
- Calles de más de dos carriles
- Calles de una sola mano
- Carteles del juego
- Casas, árboles, cruces y objetos
- Cercos, guardarraíles y cables
- Cruces de más de cinco calles
- Cruces del juego
- Cruces sin calles que lleguen a sus carriles
- Cruces sin su archivo
- Cruces, casas, árboles, carteles y objetos
- De %d tipos de calle no se encontraron los carriles: van con uno por mano. Elegí también la carpeta del juego para tenerlos.
- Definiciones cifradas
- Disparadores, sonidos, peatones y otros
- Edificios y objetos del juego
- Edificios y patios prefabricados sin su modelo
- El cartel está, sin lo que dice.
- El juego las arma solo al azar: todavía no se convierten.
- El mapa es de una versión del juego más nueva que la que Feditor conoce: puede faltar algo.
- El mapa no tiene calles ni terreno.
- El mapa no tiene tiles.
- El nombre de la calle o del suelo no es uno del juego.
- El nombre del mapa va con letras de la a a la z, números y _, hasta 12.
- El nombre no puede tener \ / : * ? " < > |
- El tránsito los respeta, pero el poste hay que ponerlo a mano en el editor.
- Empresas, garajes y surtidores
- En esa zona no hay calles ni terreno.
- Escribiendo el mapa
- Escribiendo el mod
- Ese mapa no está en los archivos elegidos, o no se puede leer.
- Están protegidas por su autor: no se abren.
- Están protegidos por su autor: no se abren.
- Faltan, o están guardadas de una forma que Feditor no abre: queda un color liso.
- Ferris y trenes
- Filas de casas
- Fondos, montañas y puentes de más de 150 m: una caja taparía el mapa.
- Haciendo el terreno
- Haciendo las calles
- Haciendo los cruces
- Haciendo los objetos
- La zona es demasiado grande para un mapa de OMSI. Elegí un radio más chico.
- Letras de los carteles
- Leyendo el mapa de Euro Truck Simulator 2
- Leyendo el mapa de OMSI
- Los modelos están aparte: pasalos por las Conversion Tools de SCS antes de abrir el mapa, o el juego no los encuentra.
- Modelos cifrados
- Modelos muy grandes del juego
- No está el .sco en tu OMSI.
- No está el .sli en tu OMSI.
- No está en los archivos elegidos: elegí también la carpeta del juego y los otros archivos del mod.
- No hay ninguna parte del mapa en esa zona.
- No se copian sin su permiso: queda una caja o un piso liso del mismo tamaño.
- No se pidieron.
- No se pudo armar el .scs.
- No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.
- No son calles para vehículos.
- No tienen verde y rojo fijos: el cruce queda sin esas luces.
- OMSI no tiene nada parecido.
- Objetos animados
- Objetos de otros autores
- Objetos lejos de las calles
- Objetos sin modelo
- Objetos sin su archivo
- Objetos sin su modelo
- Poné un nombre para la carpeta del mapa
- Postes de semáforo
- Puentes, túneles y pórticos del juego
- Quedan con asfalto liso y un carril por mano entre sus calles. Con la carpeta del juego salen como son.
- Quedan fuera de los tiles del mapa.
- Salen con la calle elegida, que es de dos manos.
- Salen con la calle elegida, que tiene uno por mano.
- Se puede manejar encima, pero el tránsito no los cruza.
- Semáforos con un programa especial
- Son de SCS: no se copian, queda un color liso.
- Son propios del juego y no pasan.
- Sonidos, luces y otros que el juego no tiene, o que no se pudieron leer.
- Splines sin su archivo
- Su modelo es de SCS y no se copia: quedan con asfalto liso y sus carriles.
- Su modelo y sus letras no se copian: queda una placa lisa.
- Sus modelos son de SCS y no se copian: queda una caja lisa del mismo tamaño.
- Texturas del juego
- Texturas que no se pudieron leer
- Todavía no se convierten.
- Una caja cerraría la calle: quedan afuera.
- Una parte del mapa no se entendió y queda afuera:
- Van con los árboles de OMSI, de la misma altura.
- Van con un árbol simple de Feditor de la misma altura.
- Veredas, vías, muros y otros splines
- Vías y caminos sin carriles
- Ya existe un mapa con ese nombre de carpeta
- Ya hay modelos con ese nombre: borrá su carpeta o poné otro nombre.
- Ya hay un mod con ese nombre en esa carpeta.
- no es un mapa en el formato del juego (los guardados como texto no se leen).
- Árboles y plantas del juego
- Árboles
- El mapa está protegido por su autor. Si es para uso propio, probá con «Abrir mapas con candado».
- El mapa está cifrado de verdad: no se abre sin su autor.
- Se abrió con «Abrir mapas con candado»: es para uso propio. No lo repartas sin permiso de su autor.
- No se encontró ningún mapa en esos archivos.
- No hay ningún mapa en esos archivos, o su autor escondió la lista. Si es para uso propio, probá con «Abrir mapas con candado».

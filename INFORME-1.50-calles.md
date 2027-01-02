# Informe 1.50: calles, cruces, caídas, terminales, líneas, paradas, herramientas y tranvías

Rama `claude/magical-hypatia-v2w6ix`, desde `main` (`cd315e5`). Un commit por bloque. No se tocaron dársenas, la
conversión de ETS2 y BeamNG, la vía suelta de Pleasure Beach ni el nombre del andén de Burlington Road West.

**Nada de esto se vio en Windows.** El generador se compiló para Windows en la nube y corrió bajo Wine, con mapas reales;
las ventanas sólo se compilaron archivo por archivo (sintaxis), no se abrieron.

## Cómo probar

Todas las pruebas propias:

```bash
route_map_gen_test selftest
```

Una parte sola (las nuevas: `carriles`, `caidas`, `casas`, `lineas`, `paradas_pais`, `herramientas`, `tranvias`):

```bash
route_map_gen_test selftest carriles
```

Mirar un mapa ya hecho: qué carriles no se unen y qué muros cruzan una calle:

```bash
route_map_gen_test lanes <carpeta de OMSI> <mapa>
```

## Resultado de las pruebas en la nube

- Las 27 partes se corrieron salvo `faroles`, que bajo Wine se cuelga al borrar su carpeta (en `main` también).
- Pasan todas menos 6 comprobaciones de `carteles`, que dependen de las fuentes instaladas (en `main` también fallan).
- La prueba completa, sin elegir parte, da 8 fallas, las mismas que `main` en este entorno: esas 6 y 2 que necesitan datos
  que acá no hay (`bay: the network is there` y `hong kong: its lines`). Después se cuelga en `faroles`.
- Falta correrlas en Windows, con Visual Studio.

## Al unir con `claude/nice-lamport-iwtodq`

Contra `main` no hay conflictos. Contra esa rama hay tres, chicos:

- `CMakeLists.txt`: dejar los archivos de las dos.
- `src/routegen/stop_looks.cpp`: dejar la línea de ésta (`s.walk - more`) y, debajo, la que agrega la otra
  (`if (l.coat == Coat::red) ...`). Probado así: las partes de paradas pasan.
- `include/ui/i18n_lit_gen.inc`: dejar las líneas de las dos.

## 1. Calles y cruces

| Mapa | Carriles que no se unen, antes → ahora | Muros sobre un carril, antes → ahora |
|---|---|---|
| Darlington, Tubwell Row | 128 → 11 | 13 → 0 |
| Budapest, Kelenföld | 98 → 17 | 5 → 0 |
| Budapest, Újpalota | 162 → 2 | sin medir aparte |
| Miskolc | 60 → 9 | 5 → 0 |
| Tiszaújváros | 31 → 7 | sin medir aparte |
| Rhyl | 78 → 11 | sin medir aparte |
| Grays | 116 → 9 | **34 → 40 (sin resolver)** |

Zigzags del cordón: Tubwell Row 35 → 3, Kelenföld 72 → 4, Újpalota 7 → 2.

Qué falta:

- **Grays**: quedan muros que cruzan un carril, seis más que antes.
- Las veredas que no se unen entre sí siguen como en `main`.
- Cuatro semáforos del mapa siguen sin aparecer (nodos 249629183, 6768372189, 13704610489 y 290221112; en `main` tampoco).
- Las cajas amarillas salen sólo de la foto aérea. Pasarelas peatonales: sin trabajar.

## 2. Caídas

Se corrigieron dos causas encontradas leyendo el código: un objeto se liberaba mientras otro hilo lo leía, y las
herramientas de calle usaban un `.sli` que no se había podido leer (lectura en 0x10). **Las caídas informadas no se
reprodujeron**, así que no está probado que fueran éstas. El congelamiento al exportar tampoco se reprodujo.

## 3. Terminales y edificios

Ningún edificio sobre la calzada ni en el patio de una terminal; edificios con patio, andenes, torres de enfriamiento y
aspecto de Hungría. En Miskolc dos edificios (504 y 127 m²) quedan afuera porque no había forma de correrlos.

Qué falta: refugios propios de las terminales; las terminales de Újpalota y Viareggio no se generaron; Rhyl, Lucca y
Lakeside no tienen andenes en OpenStreetMap. Los edificios de Hong Kong son del
[PR 24](https://github.com/FelixAyram/Feditor-OMSI-2/pull/24).

## 4. Líneas que faltaban en la lista

- «X93 Scarborough» pasó de 0 a 5 líneas, con aviso; la 24 de Transpora, de 0 a 57 paradas.
- Estambul 76D, 145T, 145M y 522 aparecen. Su trazado sale de OpenStreetMap y se avisa que no es oficial.
- No están: 109 y 555 de Scarborough (de temporada) y 21 y 26 de Transpora en enero. Los archivos publicados no las traen.

## 5. Paradas por país

Gran Bretaña, Argentina y Asturias, sólo con pruebas automáticas: **no se generó un mapa real para verlas**.

## 6. Herramientas

- **Sumar una línea** a un mapa hecho. Probado con un mapa de la 18 de Blackpool más la 24 entera: 62 tiles nuevos, 4
  viajes y 87 vueltas. De los archivos viejos sólo cambian `TTData/Busstops.cfg`, `feditor_recorrido.txt`, `global.cfg`
  y el `.hof`. Antes se deja un punto de restauración.
- Como los tiles viejos no se tocan, la línea saltea las paradas que no tienen poste en ellos (16 de 112 en esa prueba)
  y se corta donde el mapa viejo no tiene la calle. También queda alguna calle nueva sin salida contra un rincón viejo vacío.
- Corregido después de mirar ese mapa: una calle de menos de 2 m entre dos cruces no se ponía, y el cruce quedaba sin esa
  boca (rotonda de Whinpark Avenue). Puntas de calle que no
  llegan a donde deberían: 36 → 27, siete de ellas ya estaban en el mapa viejo; las demás son sobre todo contra rincones viejos vacíos.
  En ese mapa quedan 51 de 43 017 carriles sin unir bien (eran 44 de 42 338), casi todos giros muy cerrados dentro de un cruce.
- «Seleccionar todo» en la lista de líneas (apagado con más de 150), borrar varios tiles, aviso de primer inicio y aviso de
  mapa de ETS2 protegido, sin abrirlo.
- **Tiempo que falta**: ya existía y tenía prueba; también se ve al sumar una línea. No se cambió.

## 7. Tranvías, trolebuses y costa

- **Tendido continuo**: sigue sobre un tramo corto sin etiqueta entre dos que la tienen (vía hasta 400 m, calle hasta
  120 m), nunca donde el mapa dice que no hay. En Budapest queda un hueco de 23 m, en una calle de mano contraria.
- **Postes fuera de la calzada**: ya estaba bien en `main`. Medido en 3 mapas: 0 de 441 postes sobre un carril. Sin
  cambios ni prueba nueva.
- **Andenes con cartel**: cada andén tiene su nombre, también los enfrentados y los de la línea elegida.
- **Vía guiada** (`highway=bus_guideway`): dos franjas de hormigón por mano, cordones guía y grava. Antes salía como
  Metrobús. Los cordones se ven, pero no guían al colectivo.
- **Costanera**: baranda, bancos y refugios junto al mar donde hay un paseo y una calle cerca; abierta en las bajadas a la
  playa y en los muelles. Sin textos ni marcas, para cualquier ciudad. En Blackpool: 747 m de baranda y 25 bancos y refugios.
- El arco luminoso que ya estaba en `assets/places/lugares.kit` **conserva el texto «BLACKPOOL»**. Es el nombre de la
  ciudad, no una marca; cambiarlo requiere Blender (`tools/places/piezas.py`).

## 8. Workshop

La rama `workshop` ([PR 27](https://github.com/FelixAyram/Feditor-OMSI-2/pull/27), de otra sesión) está mezclada acá.

- Entró sin conflictos. El generador y `workshop_test` compilan con ella; `workshop_test`, sin servidor, pasa, y también las
  3 pruebas del servidor en `tools/workshop_server`.
- Sus textos estaban sólo en español e inglés: ahora están en los 18 idiomas. Los tradujo la IA y nadie los revisó.
- Tiene su tarjeta en Novedades, con un botón que lo abre. No lleva foto: se ve el dibujo de siempre, hasta que haya
  una en `assets/ui/news/workshop.jpg`.
- Compartir, bajar y crear un perfil contra el servidor real no se probó desde acá.

Aparte, a `src/vehicle/oo_vehicle_stub.cpp` le faltaban siete funciones y Feditor no enlazaba sin cargo o sin openOMSI.
Están agregadas; el archivo compila, pero ese armado completo no se probó.

## Qué generar en Windows y qué mirar

| Mapa | Qué mirar |
|---|---|
| Darlington, Tubwell Row | cruces sin muros, cordones, doble línea amarilla en las esquinas |
| Budapest, Kelenföld y Újpalota | uniones de carriles, terminal, fachadas |
| Miskolc (tranvía) | edificios fuera de la calle, tendido, cartel en cada andén |
| Tiszaújváros | torres de enfriamiento, caminos sin vereda |
| Rhyl, Grays, Lucca, Lakeside | terminales; en Grays, los muros que quedan |
| X93 Middlesbrough – Scarborough | que salga entera |
| Estambul 145T | el aviso de trazado no oficial |
| Londres, Manchester, Cardiff, Edimburgo | poste y dársena pintada de cada lugar |
| Buenos Aires | vereda libre junto a los refugios |
| Oviedo y Ribadeo | poste rojo sólo en Asturias |
| Blackpool, Promenade | costanera, tranvía y carteles |
| Budapest, Keleti | tendido del trolebús |
| Cambridge, Histon & Impington | vía guiada |

Ventanas:

1. Abrir un mapa de la 18 de Blackpool, sumar la 24, guardar y volver a abrir. Después, usar el punto de restauración.
2. Borrar varios tiles de una copia y revisar los horarios.
3. Abrir Feditor con `FEDITOR_TEST_ASK=hello` para ver el aviso de primer inicio.
4. Elegir un mapa de ETS2 protegido: debe avisar y no abrirlo.
5. Abrir Workshop: que liste, comparta un mapa y genere uno compartido. Después, «Sacar del Workshop».
6. Comparar los FPS de un mapa de Blackpool con los de 1.49. No se pudieron medir en la nube; la costanera suma un objeto
   por tile.

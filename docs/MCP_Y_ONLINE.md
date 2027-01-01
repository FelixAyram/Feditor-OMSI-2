# MCP y juego online

Rama `claude/wizardly-hypatia-funbq2`, hecha sobre la rama por defecto (la 1.48). Este documento es para quien la junte con la 1.49, la compile en Windows y la pruebe en pantalla.

**Estado en una línea:** la lógica y el servidor están probados en Linux; lo que se pega al editor sólo pasó una revisión de compilación (MinGW, 0 errores). **Nada se ejecutó en Windows ni se vio en pantalla.**

## 1. MCP: conectar una IA

### Cómo se conecta

En la ventana del Asistente se enciende la conexión. Ahí Feditor muestra la dirección y la clave. Hay dos maneras, con las mismas 37 herramientas:

- **Por programa:** el cliente ejecuta `Feditor.exe --mcp`, que habla por su entrada y salida con el editor abierto. No hace falta copiar la clave.
- **Por HTTP:** `http://127.0.0.1:8747/mcp` (si el puerto está ocupado prueba hasta 8756), con `Authorization: Bearer CLAVE`.

En los ejemplos, cambiá la ruta del programa y la clave por las tuyas. La clave da acceso al editor: no la subas a ningún lado.

**Claude Desktop** (`claude_desktop_config.json`), **Cursor** (`~/.cursor/mcp.json`) y **LM Studio** (Program → Install → Edit mcp.json):

```json
{ "mcpServers": { "feditor": { "command": "C:\\Feditor\\Feditor.exe", "args": ["--mcp"] } } }
```

**Claude Code:**

```bash
claude mcp add feditor -- "C:\Feditor\Feditor.exe" --mcp
```

```bash
claude mcp add --transport http feditor http://127.0.0.1:8747/mcp --header "Authorization: Bearer CLAVE"
```

**VS Code** (`.vscode/mcp.json`; la palabra es `servers`):

```json
{ "servers": { "feditor": { "type": "stdio", "command": "C:\\Feditor\\Feditor.exe", "args": ["--mcp"] } } }
```

**Codex** (`~/.codex/config.toml`). Por defecto corta cada herramienta a los 60 s; conviene subirlo, porque un permiso espera a la persona:

```toml
[mcp_servers.feditor]
command = 'C:\Feditor\Feditor.exe'
args = ["--mcp"]
tool_timeout_sec = 400
```

**Gemini CLI** (`~/.gemini/settings.json`; el tiempo va en milisegundos):

```json
{ "mcpServers": { "feditor": { "command": "C:\\Feditor\\Feditor.exe", "args": ["--mcp"], "timeout": 400000 } } }
```

Ninguno de estos clientes se probó contra Feditor en esta sesión. Los formatos salen de buscar en la documentación de cada uno (ver Fuentes). Un servicio web que corre fuera de tu PC no puede llegar a `127.0.0.1`.

### Protocolo

- Versiones: **2026-07-28** (la última publicada al hacerlo), 2025-11-25, 2025-06-18 y 2025-03-26.
- **Avance:** con `progressToken` manda `notifications/progress`, siempre creciente, como mucho tres por segundo y al menos uno cada 10 s. Por HTTP va como eventos (SSE) si el cliente los acepta; si no, una sola respuesta JSON.
- **Cancelar:** `notifications/cancelled`, o cortar la conexión HTTP. Lo que esperaba a la persona se retira.
- **Errores:** los del protocolo con su código; los de una herramienta como resultado con `isError` y una explicación. Imágenes en JPEG.
- **HTTP:** sólo escucha en 127.0.0.1, pide la clave y revisa `Origin` y `Host`.

### Herramientas nuevas (15; las 22 de antes siguen igual)

| Herramienta | Qué hace | Permiso |
|---|---|---|
| `list_maps`, `open_map` | Ver los mapas y abrir otro. Lo que se pide mientras abre espera hasta 60 s. | abrir: sí |
| `find_place` | Buscar un lugar o las líneas de colectivo de una ciudad en OpenStreetMap. | no |
| `make_map` | Crear un mapa completo: zona (50 a 1000 m de radio) o 1 a 4 líneas, con casas, árboles, faroles, semáforos, autos, vías y decorado a elección. | sí |
| `map_progress`, `cancel_map` | Seguir o parar. Sólo se puede parar un mapa que pidió una IA. | no |
| `get_reference_view` | La foto de arriba de un lugar, con centro, tamaño, metros por píxel, fuente y el color de los puntos pedidos. | no |
| `take_picture` | Captura con cámara, hora, fecha y clima. Después vuelve todo a como estaba. | no |
| `drive_test` | Espera la carga, pone un bus, lo maneja el conductor automático 5 a 300 s y resume: FPS, 1 % peor, cuadro más largo, GPU, distancia, velocidad, tiempo detenido y errores del registro. Saca el bus si lo puso. | no |
| `read_log` | Avisos y errores del registro, sin la carpeta de OMSI ni el nombre de usuario de Windows. | no |
| `inspect_object` | Medidas de un objeto. | no |
| `make_building` | Casa o edificio: medidas, pisos, techo, alas, y por fachada ventanas, puertas, material y color. Guarda `.sco`, `.o3d` y texturas propias. | sí |
| `add_details` | Agrega detalles a un objeto como otro objeto encima, a uno o a todos los iguales cargados. | sí |
| `read_vehicle`, `tune_vehicle` | Leer y cambiar los números de un bus, siempre en una copia al lado. | cambiar: sí |

### Permisos y límites

- Lo que pide permiso muestra un plan en el Asistente y espera **Aplicar**, como antes.
- **Deshacer** saca del mapa el edificio o los detalles. Sus archivos quedan en `Sceneryobjects\Feditor_IA\`, y la copia de un bus también queda: esos archivos se borran a mano. Un mapa generado es una carpeta nueva; nunca pisa otra.
- Las rutas que manda la IA tienen que estar dentro de la carpeta de OMSI, sin `..` ni unidades. No hay herramienta para ejecutar comandos.
- `take_picture` y `drive_test` no piden permiso porque no guardan nada, pero sí mueven la cámara. Se niegan si la persona está manejando, caminando o jugando. Escape corta la prueba.

### La foto de referencia

- Sólo usa Esri World Imagery, la foto aérea de la Ciudad de Buenos Aires, MapTiler (con tu clave) y OpenStreetMap. **Google y Bing quedan afuera**, aunque estén elegidos en Feditor: decisión mía por sus términos y porque Feditor los usa sin acceso oficial.
- No se guarda: el temporal se borra enseguida. Las texturas de las casas las dibuja Feditor; nunca salen de la foto.
- La imagen sí viaja a la IA que la pide. Si es un servicio en internet, la recibe ese servicio. No revisé contrato por contrato si cada proveedor permite ese uso: **conviene leer los términos de Esri y de MapTiler antes de publicar**.

## 2. Juego online

### Qué hay

- **Movimiento:** cada mensaje lleva su hora; hay reloj común, búfer que se adapta, adelanto corto con tope y corrección suave. El vehículo propio nunca se toca desde la red.
- **UDP para lo que se mueve** y TCP para lo que tiene que llegar. Si UDP no pasa, todo va por TCP; la pantalla dice cuál se usa, el ping y la pérdida.
- **Historia juntos:** el anfitrión pone hora, clima y tránsito; cada uno conserva su plata y su avance. Al salir vuelve lo que tenías.
- **El bus del otro:** se compara ruta relativa y huella del archivo. Si es el mismo, se ve. Si falta o es distinto, se ve su forma en hasta 48 cajas, con su nombre. El mod no se envía.
- **Pantalla de sesión:** crear, entrar con código o mensaje pegado, copiar invitación, recientes, quién está, errores en palabras claras y reconexión durante 3 minutos.
- **Mensajes en el celular:** sala y privados, globo y contador aunque esté guardado, 300 letras, freno por frecuencia, texto limpio, silenciar y expulsar. Hasta 8 personas.

### Qué se logra (medido en una red simulada)

Bus urbano hasta 50 km/h, 5 minutos, 20 mensajes por segundo. «Atraso» es cuánto después ves al otro; a esa velocidad son 1,6 a 3,6 m con UDP. **No es «sin lag».**

| Ping | Pérdida | UDP: atraso | UDP: error máx. | Sólo TCP: atraso | Sólo TCP: error máx. |
|---|---|---|---|---|---|
| 50 ms | 0 % | 112 ms | 0,03 m | 112 ms | 0,03 m |
| 50 ms | 1 % | 136 ms | 0,03 m | 175 ms | 0,04 m |
| 50 ms | 3 % | 148 ms | 0,03 m | 248 ms | 0,32 m |
| 50 ms | 5 % | 153 ms | 0,05 m | 292 ms | 0,04 m |
| 100 ms | 0 % | 145 ms | 0,03 m | 145 ms | 0,03 m |
| 100 ms | 1 % | 165 ms | 0,03 m | 194 ms | 0,05 m |
| 100 ms | 3 % | 182 ms | 0,03 m | 279 ms | 0,09 m |
| 100 ms | 5 % | 187 ms | 0,03 m | 324 ms | 0,07 m |
| 200 ms | 0 % | 218 ms | 0,03 m | 218 ms | 0,03 m |
| 200 ms | 1 % | 238 ms | 0,03 m | 330 ms | 0,67 m |
| 200 ms | 3 % | 256 ms | 0,03 m | 453 ms | 0,70 m |
| 200 ms | 5 % | 260 ms | 0,03 m | 502 ms | 0,47 m |

«Error» compara lo dibujado con el recorrido real de ese momento atrasado. No hubo saltos en ningún caso. El túnel de internet va por TCP, así que le corresponde la parte derecha.

- De invitado a invitado, pasando por el anfitrión (100 ms cada uno, 3 %): 259 ms.
- Línea muy mala (100 a 350 ms, 10 % de pérdida, repetidos y desordenados): 362 ms, 0,02 m, sin saltos.
- Con un archivo de 20 MB saliendo a 1 MB/s, un movimiento espera como mucho 20 ms.

### Quién ve tu IP

- **Código directo:** la IP del anfitrión va dentro del código y él ve la de quien entra. Los invitados no se ven entre ellos.
- **Por internet (túnel):** nadie de la partida; Cloudflare ve las dos.
- **En tu red:** la partida se anuncia con el código a los equipos de la misma red, salvo que apagues «Que me vean en mi red».
- El tráfico directo **no va cifrado**: la clave sólo identifica a quien entra.

### Límites conocidos

- El tránsito compartido es el que rodea al anfitrión, con la pintura por defecto; de los articulados sólo la parte de adelante.
- De los demás no se ven luces, puertas ni guiños, ni su pintura. Las cajas de un articulado van rígidas.
- Chocar contra otro jugador es chocar contra algo que no se mueve.
- Si un invitado duerme en la Historia, no cambia la hora de todos.
- No hay tope de frecuencia para los cambios de edición que manda alguien ya aceptado en la sala.

## 3. Pruebas

Se corren con:

```bash
src/test/linux_tests.sh
```

Acepta nombres para correr sólo algunas: `online room mcp server house tune`.

| Prueba | Qué cubre | Resultado |
|---|---|---|
| `online` | Formato, suavizado, forma, chat, sala; red simulada y 800.000 mensajes dañados; con ASan y UBSan | 153.976, 0 mal |
| `room` | El `coop_session.cpp` real entre procesos por 127.0.0.1, con corte y vuelta | 59, 0 mal |
| `mcp` | Protocolo, versiones, argumentos de las 37 herramientas, avance y cancelación | 182, 0 mal |
| `server` | El `mcp_server.cpp` real por HTTP y por `--mcp`: clave, Origin, Host, SSE, cancelar, espera de mapa; con un editor de mentira | 58, 0 mal |
| `house` | Medidas, techos, aberturas, archivos escritos y vueltos a leer | 237, 0 mal |
| `tune` | La copia cambia sólo lo pedido y el original queda igual | 2.368, 0 mal |

`room` y `server` usan un reemplazo chico de Windows (`src/test/posix`), no Winsock. Las casas se miraron con un dibujante propio de la prueba, no en el editor.

### Sólo escrito: falta probar en Windows

1. Compilar con MSVC y abrir el editor.
2. Conectar por lo menos un cliente MCP por programa y otro por HTTP.
3. `make_map` chico (radio 100), `map_progress`, `cancel_map` y `open_map`, también con cambios sin guardar.
4. `make_building` y `add_details`: que se vean bien, apoyen en el piso, tengan choque y se deshagan.
5. `get_reference_view` en un mapa con coordenadas: que centro, norte y escala coincidan.
6. `take_picture` con hora y clima, y que todo vuelva. Con la ventana minimizada tiene que avisar.
7. `drive_test` con un bus normal y uno articulado; Escape en el medio; cancelar desde el cliente.
8. `tune_vehicle`: que la copia aparezca y ande. Algunos buses leen constantes de archivos que comparten con otros modelos.
9. Partida entre dos PC: en la misma red, por código directo (UPnP) y por túnel. UPnP, túnel y Winsock no se probaron.
10. Mismo bus, bus faltante, bus distinto y articulado. Textos y tamaños de la pantalla de sesión y del celular.
11. Historia juntos: que al salir vuelvan hora, clima y tránsito, y que no se mezcle la plata.

## 4. Puntos de enganche

Módulos nuevos, en `src/app/detail/modules/`: `mod_online_hooks`, `mod_online_play`, `mod_online_lobby`, `mod_online_phone` y `mod_mcp_more` (`.inc.cpp`). Lógica: `src/net/online/*`, `src/editor/own_building.cpp`, `src/editor/vehicle_tune.cpp`.

| Archivo | Cambio |
|---|---|
| `CMakeLists.txt` | 9 fuentes en `omsi_core` y 3 pruebas opcionales |
| `map_editor_app.cpp` | 4 `#include` después de `coop_session.hpp` |
| `map_editor_run_setup_06.inc.cpp` | `mod_online_hooks` antes de `mod_coop`; los otros cuatro después de `mod_assistant_mcp`, en este orden: play, lobby, phone, mcp_more; `online_ui();` después de `play_frame();` |
| `map_editor_run_loop_03.inc.cpp` | `online_frame(script_dt);` después de `coop_frame_tick();` |
| `mod_omsi_bus.inc.cpp` | Declarar `online_boxes` después de `parked_buses`; llamarla antes del bucle de `bus_obstacles` |
| `mod_coop.inc.cpp` | `coop_abs`, `fnum`, textura de árbol y largo de calle validados; avatar oculto si maneja (`online_stand`); pestaña de sesión (`online_lobby`); chat flotante oculto al jugar |
| `mod_phone.inc.cpp` | App 16 «Mensajes»: visible, nombre, lista, color, dibujo, contador y página (7 líneas) |
| `mod_assistant.inc.cpp` | `as_.extra`: trabajo que se hace al aplicar el plan |
| `mod_assistant_mcp.inc.cpp` | `ia_more`, `ia_more_plan`, `ia_more_tick`, `ia_more_left` y los campos `mine`, `ready`, `outside`, `failed`, `told` |
| `coop_session.cpp`, `mcp_protocol.cpp`, `mcp_server.cpp` | Ampliados; no son puntos de enganche, pero pueden chocar al juntar |

Si el celular de la 1.49 ya usa el número de app 16, hay que cambiarlo en sus siete líneas. `mod_mcp_more` usa `story.on`, `play_shared.on`, `bus_drive_active` y el conductor automático: si cambiaron de nombre, va a fallar ahí al compilar.

## 5. Decisiones

- No se abrió pedido de cambios, no se tocó `main`, la web ni `src/beamng` o `src/ets2`.
- `add_details` no modifica el objeto: agrega otro encima. Así el original del autor queda igual.
- Las capturas van a la IA y no quedan en el disco.
- `make_map` usa líneas de OpenStreetMap, no archivos GTFS, y siempre la foto de Esri.
- Los carteles de los edificios generados no llevan letras.
- No se usó código ni archivos de mods de terceros. Las texturas se generan.

## 6. Fuentes

- [Especificación de MCP](https://modelcontextprotocol.io/specification)
- Clientes: [Claude Code](https://code.claude.com/docs/en/mcp), [VS Code](https://code.visualstudio.com/docs/copilot/reference/mcp-configuration), [Codex](https://developers.openai.com/codex/mcp), [Cursor](https://cursor.com/docs/mcp), [Gemini CLI](https://geminicli.com/docs/tools/mcp-server.md), [LM Studio](https://lmstudio.ai/docs/app/mcp)
- Datos de mapas: colaboradores de [OpenStreetMap](https://www.openstreetmap.org/copyright) (ODbL)

## 7. Textos sin traducir

Están en español con `tr_lit("...")` y no aparecen en los archivos de traducción de esta rama. Alguno puede ser anterior, tocado al cambiar su línea.

```text
"  (anfitrión)"
"  (no lo tenés: ves su forma)"
"  (tu copia es distinta: ves su forma)"
"  (vos)"
"%.0f m alrededor de %.5f, %.5f"
"%.1f x %.1f m, %d pisos, %.1f m de alto"
"(a todos)"
"(en línea)"
"(silenciado)"
"Abrir otro mapa:"
"Abrí Feditor, pestaña Sesión, pegá este mensaje entero y tocá Entrar:"
"Agregalos desde la lista de quién está en una partida."
"Agregar amigo"
"Agregar detalles a:"
"Ahí no hay ningún código de Feditor."
"Al código le falta una parte."
"Al jugar"
"Amigos"
"Baja datos de internet y tarda varios minutos, de fondo"
"Borrar"
"Caminar por el mapa"
"Carpeta nueva:"
"Chocar con los demás"
"Codigo de sala invalido"
"Codigo invalido"
"Compartir mi hora, mi clima y mi tránsito"
"Con el mapa que tenés abierto. Vos ponés la hora, el clima y el tránsito."
"Con un código directo: la del anfitrión va adentro del código y él ve la de quien entra. Los invitados no se ven entre ellos."
"Conectado otra vez a la sala"
"Conectando..."
"Copia propia de un vehículo:"
"Copiar invitación"
"Crear partida"
"Crear un objeto propio:"
"Crear una partida"
"Cualquiera conectado a tu misma red puede entrar sin que le pases el código."
"Código copiado"
"Código de tu misma red o VPN."
"Código directo por internet: el anfitrión va a ver tu dirección IP."
"Código por internet: nadie ve tu dirección IP."
"Dejar de caminar"
"Dejar de intentar"
"El anfitrion te saco de esta sala"
"El anfitrión cerró la partida."
"El anfitrión te sacó de la partida."
"El archivo del autor no se modifica"
"El código, o el mensaje entero"
"El generador no pudo empezar."
"El mapa del anfitrión está sólo en la memoria: el tuyo no se toca."
"El mapa se está generando de fondo."
"El objeto original no se modifica"
"En esa computadora no hay ninguna partida abierta ahora."
"En mi casa o por VPN"
"En tu casa: sólo direcciones de tu propia red, que no sirven desde afuera."
"En tu red"
"Entrando a la partida"
"Entrar a una partida"
"Entrar"
"Es una copia del mapa del anfitrión: los cambios se guardan en el suyo."
"Ese código no es de esta partida. Pedile a tu amigo que te lo copie de nuevo."
"Ese código ya venció: cada partida tiene uno nuevo. Pedile el de ahora."
"Esperá %.0f s para escribir de nuevo"
"Esta computadora no está en ninguna red."
"Estás en la partida"
"Exportar perfil"
"Expulsar"
"Generar un mapa nuevo:"
"Hay cambios sin guardar: Feditor pregunta qué hacer con ellos"
"Importar perfil"
"Invitación copiada: pegala en el chat de tu amigo"
"Invitar"
"La hora, el clima y el tránsito los pone el anfitrión; tu plata y tu avance son tuyos. Al salir vuelve lo que tenías."
"La partida está llena: entran hasta 8 personas."
"La partida no contesta. Fijate que tu amigo la tenga abierta; si están en casas distintas, que elija «Por internet»."
"La sala mando datos que no se entienden"
"La sala no responde"
"Listo: la copia ya está entre los vehículos."
"Lo que tarda un mensaje en ir y volver, y cuántos se pierden."
"Los movimientos van por el camino rápido (UDP)."
"Los movimientos van por la misma conexión que el resto (TCP): con pérdida se atrasa más."
"Mapa"
"Mensaje"
"Mensajes"
"Muy largo: se mandan %d letras"
"Más opciones"
"No lo tenés"
"No se pudo guardar el objeto."
"No se pudo guardar la copia."
"No se pudo volver a la sala"
"No va a poder volver a esta partida."
"Nombres sobre los vehículos"
"Objeto creado: está en el catálogo, en Feditor_IA."
"Otra versión"
"Otro programa está usando ese puerto. Cerralo o cambiá el número en «Más opciones»."
"Pegar"
"Perfil exportado a "
"Perfil importado"
"Podés seguir: lo que hagas en el mapa se manda al volver."
"Poner"
"Por internet"
"Por internet: nadie de la partida. Todo pasa por un túnel de Cloudflare, que es quien ve las dos."
"Preparando la conexión por internet..."
"Puerto"
"Que me vean en mi red"
"Quién está"
"Recientes"
"Salir de la partida"
"Se cortó la conexión y no volvió."
"Se cortó la conexión. Vuelvo a intentar en %d s (intento %d)."
"Se perdio la conexion con el anfitrion"
"Se probó demasiadas veces con un código equivocado. Esperá un minuto."
"Silenciar"
"Sin conexión"
"Sirve mientras el anfitrión no haya cerrado esa partida."
"Sólo el código"
"Te invito a jugar en Feditor. Mapa"
"Tienen versiones distintas de Feditor. Actualicen los dos a la última."
"Todavía estás solo: pasale la invitación a alguien."
"Todavía no hay mensajes"
"Todos"
"Tu color"
"Tu nombre"
"Tu partida está abierta"
"Version del editor distinta"
"Volver a leer"
"Y ponerlo en el mapa"
"Ya hay alguien con tu perfil en la partida."
"Ya hay alguien con tu perfil en la sala"
"objetos"
"versión vieja"
"¿Quién ve mi dirección IP?"
```

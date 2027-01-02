<div align="center">

<img src="docs/assets/logo.svg" alt="Logo de Feditor" width="96">

# Feditor OMSI 2

**Editá un mapa de OMSI 2 y manejá un bus por él, al mismo tiempo.**

[![versión](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=versión&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![descargas](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=descargas&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![licencia](https://img.shields.io/badge/licencia-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · **Español** · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Descargar para Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/#video"><img src="docs/assets/video/install-es-play.jpg" alt="Video: cómo descargar e instalar Feditor" width="640"></a>

**[▶ Video: cómo descargar e instalar Feditor](https://felixayram.github.io/Feditor-OMSI-2/#video)**

[Página web](https://felixayram.github.io/Feditor-OMSI-2/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Guías](https://felixayram.github.io/Feditor-OMSI-2/#guias) · [Reportar un error](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Apoyar](#apoyar-feditor)

<img src="docs/assets/screens/hero.jpg" alt="La ventana de Feditor: una ciudad de OMSI 2 en la vista 3D con los paneles de edición alrededor" width="100%">

</div>

<div align="center">

### Ayudá a que Feditor siga mejorando para todos ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-apoyar-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donar-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor es gratis y de código abierto, y va a seguir así. Si te ahorra horas de trabajo, un cafecito ayuda a seguir. [Otras formas de ayudar](#apoyar-feditor)

<a id="top-supporters"></a>

### Donadores destacados

Gracias por ayudar a que Feditor siga adelante:

| | Donador | Cantidad | Proyecto / web |
|:---:|:---|---:|:---:|
| 🥇 | **La mamá de Felix** ❤️<br><sub>para Claude Max jaja, Navidad de 2026</sub> | **100 USD** | Ninguno |
| 🥈 | **Hristofor**<br><sub>en Ko-fi</sub> | **5 USD** | Ninguno |

</div>

> **Novedad: convertí mapas entre OMSI 2 y Proton Bus, en los dos sentidos.** Llevá tu mapa de OMSI a Proton Bus Simulator con sus calles, líneas, paradas, gente y tráfico, o traé un mapa de Proton a OMSI y editá su terreno. [Ver las novedades](#novedades-de-la-146)

Feditor es un editor de mapas para OMSI 2, gratis y de código abierto. Abre tus mapas tal como están y los guarda en sus
formatos originales. Con el editor abierto podés poner un bus de tu instalación y manejarlo: movés una calle y la recorrés al segundo.

Sin publicidad, sin cuentas y sin versión paga. Necesitás Windows 10 u 11 y tu propio OMSI 2. La única descarga oficial
está en [Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**En esta página:** [Novedades de la 1.50](#novedades-de-la-150) · [Qué podés hacer](#qué-podés-hacer) ·
[Instalar](#descargar-e-instalar) · [Requisitos](#requisitos-del-sistema) · [Controles](#controles) ·
[Rendimiento](#rendimiento-cómo-llegar-a-60-fps) · [Preguntas](#preguntas-frecuentes) · [Compilar](#compilar-desde-el-código)

---

## Novedades de la 1.50

**Workshop, Feditor para Android y mejores calles.** Bajá buses y compartí tus líneas sin salir de Feditor, y llevate tus mapas al celular.

- **Workshop:** en la barra de arriba. Descargá buses con un clic y compartí las líneas que generás para que otros las hagan en su PC. El primer bus es un regalo mío: el **King Long XMQ6127G a gas**, con las líneas 65, 151, 109 y 64 de Buenos Aires. Está hecho con ayuda de IA.
- **Feditor para Android:** abrí, editá, creá y manejá mapas desde el celular. Es un archivo aparte, `Feditor-1.50-android.apk`, para Android 5 en adelante. No trae archivos de OMSI 2: copiá los tuyos a `Download/Feditor`.
- **Calles y cruces:** los carriles se unen mucho mejor: en tres mapas de prueba, los cortes entre tramos bajaron de 1113 a 60. Hay menos zigzags en los cordones y muchos menos muros cruzando la calle. Las terminales y las calles quedan libres de edificios.
- **Sumar una línea a un mapa ya hecho,** sin tocar lo que tenía. Puede saltear paradas donde el mapa no tiene el poste, o dejar alguna calle sin unir en el borde. También podés borrar varios tiles a la vez y seleccionar todas las líneas.
- **Calles con vida:** pájaros, perros, hojas y basura, y copas de árboles más naturales.
- **Hong Kong en 3D:** los edificios reales del Gobierno de Hong Kong (Open3Dhk, https://3d.map.gov.hk/) en los mapas generados. Lo aportó **KF8311**. Hay que bajar los datos aparte.
- **Exportar mapas a ETS2 y BeamNG (experimental):** para uso personal. Para ETS2 hacen falta las Conversion Tools de SCS.
- **Más líneas en la lista:** X93 de Scarborough, 24 de Transpora y varias de Estambul, con aviso cuando el trazado no es oficial.

**Arreglos:** mucha menos gente flotando, objetos `.o3d` de versión 3 que no se veían (gracias, Sebbie Johal), precipicios donde faltaba la altura del terreno, cerros lejanos cortados contra el cielo y los desvíos del tranvía de Blackpool.

**Para saber:** la distancia ahora viene en un tile y 500 metros para todos; se sube en Ajustes → Distancia y carga. Los mapas ya hechos hay que generarlos de nuevo para ver las calles nuevas. El primer arranque después de actualizar puede tardar unos 20 segundos.

## Novedades de la 1.49

**Tu historia en el mapa.** El botón Conducir ahora te deja a pie, con un celular: pedís trabajo, autos, viajes y colectivos, y volvés a tu casa.

- **Modo Historia:** elegís dónde aparecer y qué persona sos. Trabajos de chofer, encargos, garaje, combustible, hambre y sueño, con el avance guardado.
- **Viajes:** pedí un auto o una moto desde el celular, pará un taxi en la calle, o mirá qué línea te deja cerca, dónde para y cuánto hay que caminar.
- **Casas en las que se entra:** comprá al contado o en cuotas, abrí la puerta, cociná, dormí y pintá los cuartos. También podés vender la casa o alquilarla.
- **Dársenas:** Feditor mira la foto de cada parada y sugiere dónde hay una. La aceptás o marcás otra con un clic, y la calle se ensancha ahí.
- **Calles generadas:** cada calle mantiene un solo ancho medido, las curvas cerradas dejan pasar a un bus de 12 metros y las terminales tienen dos carriles. Hay camiones en los depósitos y ambulancias en los hospitales.
- **Conectar una IA (MCP):** ahora son 45 herramientas. Tu IA puede crear un mapa, una casa con sus medidas o detalles para un objeto, sacar fotos y hacer una prueba de manejo. Viene apagado, funciona sólo dentro de tu PC y los cambios esperan tu «Aplicar».
- **Jugar en línea (experimental):** pantalla de sesión nueva, mensajes en el celular y movimiento más suave. Si no tenés el bus del otro, ves su forma. Hasta 8 personas. Entre dos casas por internet todavía no se probó.
- **Tráfico:** los autos frenan antes del agua y la grúa se lleva los averiados.
- **Horarios europeos:** además de GTFS, se importan recorridos y horarios en formato NeTEx.
- **Convertir entre Proton Bus y OMSI 2:** mapas y buses, en los dos sentidos, desde «Convertir mapas y buses», en la pantalla donde se crea o se elige un mapa. Los buses de Proton convertidos con la 1.48 hay que convertirlos de nuevo.

Los mapas hechos con versiones anteriores hay que actualizarlos o generarlos de nuevo para ver las calles nuevas.

## Novedades de la 1.48

**Una ciudad entera en pocos clics.** Elegís un lugar o una línea y Feditor arma sus calles, edificios, estaciones, comercios y transporte con datos abiertos, para OMSI 2 y para Proton Bus Simulator.

| ![Estación de Adrogué, generada](docs/assets/screens/148-adrogue-estacion.jpg) | ![Paso a nivel de Adrogué, generado](docs/assets/screens/148-adrogue-paso-a-nivel.jpg) |
|---|---|
| ![La costa de Blackpool con su tranvía, generada](docs/assets/screens/148-blackpool-costa.jpg) | ![Una avenida de Buenos Aires con sus semáforos, generada](docs/assets/screens/148-patricios-semaforos.jpg) |

- **Subtes:** los mapas nuevos traen sus túneles, estaciones, escaleras y gente en el andén, con trenes que pasan.
- **Estaciones de tren:** andenes con techo y cartel, edificio, pasos a nivel y túneles peatonales.
- **Comercios, esquinas y estaciones de servicio:** vidrieras y toldos según el rubro, mesas, kioscos y buzones; surtidores, techo iluminado y cartel de precios, sin marcas.
- **Calles:** las avenidas anchas ya no salen angostas; los semáforos, las paradas y los faroles son los de cada país, y los postes de tranvía ya no quedan en medio de un cruce.
- **Terreno:** relieve también fuera de Europa, muros, cercos y taludes.
- **Seguir después:** si se corta la generación de un mapa, podés retomarla la próxima vez que abras Feditor. Al ampliar un mapa, arrastrá para marcar varias zonas, o marcalas todas con un botón.
- **Asistente (menú Herramientas):** escribí «poné árboles a los dos lados de esta calle» o «llená esta manzana de casas», mirá el cambio en el mapa y aplicalo. Funciona sin internet, en español, inglés, portugués y alemán.
- **Conectar una IA (MCP):** un programa de IA tuyo puede mirar el mapa y proponer cambios. Viene apagado, funciona sólo dentro de tu PC y cada cambio espera tu «Aplicar», salvo que le des permiso. Un Ctrl+Z lo deshace.
- **Buses entre Proton Bus y OMSI, en los dos sentidos:** en la ventana de Proton Bus, pestaña «Buses». Las pantallas y algunos botones de cada bus no pasan. Pedile permiso al autor antes de compartir un bus ajeno.
- **Pack de vehículos (opcional):** ahora son 37 vehículos sin marca, con recolectores de basura, ambulancias, patrulleros, taxis y una grúa, más un subte, un tren, un trolebús y un trambús. La tecla L prende los faros.
- **Lluvia y nieve en los vidrios:** gotas y nieve en las ventanillas, limpiaparabrisas que las barre, vidrios que se empañan y charcos que reflejan la calle.
- **Manejo:** el bus ya no se hunde en pozos que no existen ni salta mientras carga el mapa, y los recorridos salen agrupados por sentido, con los ramales aparte.
- **Tráfico:** los autos ya no desaparecen delante tuyo, respetan la cola de los articulados y el editor se traba menos cuando hay muchos.
- **Creador de splines:** modelá una calle o una vía mirando el resultado, con cámara WASD, deshacer y rehacer. Las texturas de un objeto se cambian y se ven antes de guardar.
- **Carteles en otros alfabetos:** los textos que no entran en el idioma de Windows se guardan completos.
- **Vulkan en más placas:** Feditor encuentra sola la versión que acepta tu placa y la recuerda.

Con el pack de vehículos instalado, Feditor copia sus vehículos a las carpetas de tu OMSI 2. No reemplaza nada tuyo. Los mapas hechos con versiones anteriores hay que actualizarlos o generarlos de nuevo para ver los cambios.

## Novedades de la 1.47

- **Conducir:** un botón arriba de todo para jugar en vez de editar. Elegís a pie, en coche, con trabajo o en una línea, y Escape abre la pausa con su menú.
- **Celular nuevo:** pantalla de inicio, aplicaciones, modo claro y oscuro y sonidos suaves propios (Ctrl+T).
- **Pack de vehículos (opcional):** se baja aparte, desde el botón Tráfico. 30 coches sin marca, con interior, conductor y puertas que se abren al estacionar, y que también podés manejar. Reemplazan a los coches del tráfico del mapa, o se mezclan con ellos.
- **Personas:** si las atropellan caen con el cuerpo suelto y después se levantan. Andar en la calle es más suave para gente, coches y trenes.
- **Lluvia en las calles:** el agua corre hacia el cordón, forma charcos y, si lo activás, inunda la calle. Las ruedas la apartan y el agua honda frena al bus.
- **Mano izquierda:** en los mapas del Reino Unido, Hong Kong y otros, la gente espera y sube de su lado. Los mapas ya hechos se corrigen al actualizarlos.
- **Estaciones y terminales:** los mapas nuevos llevan los andenes del tren, las calles internas de las terminales y las paradas de tranvía, y las vías cruzan por sus puentes.
- **Cruces y carriles:** las avenidas con calles laterales conservan su curva, los carriles de bus salen también en el medio de la calle, y los semáforos sin lugar en la esquina se ubican cerca.
- **Lugares propios:** las grandes terminales de tren llevan fachada, torres y nave vidriada; las estaciones chicas, las terminales de buses y las paradas rojas de Asturias tienen su modelo, y Blackpool su torre, su arco y sus luces.
- **Edificios a los que les faltaban paredes:** los modelos con las caras al revés, como algunos de Hong Kong, se ven enteros en el editor. En OMSI les van a seguir faltando: el registro dice cuáles son.
- **Editor:** girar un objeto enganchado a otro desde el panel ahora funciona, hay botones para marcar todas las líneas o ninguna, y «Conducir» en cada mapa de la lista, también en los de otros.
- **Edificios:** ya no se inventan casas sobre estaciones, obras y vías, y un edificio con rampa de estacionamiento ya no desaparece.
- **Túneles y alturas:** los túneles bajo un cerro llevan su techo, y las alturas se usan aunque Windows no deje guardarlas en el disco.
- **Letras de otros países:** los nombres de calles y paradas ya no salen como «???». Los mapas que ya los tienen así hay que generarlos de nuevo. Todavía no se ven los emoji, el hindi sale con letras sueltas, y el árabe y el hebreo se leen al revés en algunas ventanas.
- **OpenGL:** ya no se cierra al abrir un mapa.
- **Manejar trenes:** pegá el link de un ramal de OpenStreetMap en el paso de la línea, con la estación de salida y la de llegada, y Feditor hace el mapa con sus vías, estaciones, horarios y viaje de vuelta. Los `.zug` instalados aparecen en la lista de buses, en «Trenes»: siguen los rieles y paran en las estaciones. Por ahora las señales son solo decorado, y los tramos en túnel van sobre el suelo.
- **Vías que parecen vías:** los mapas generados con trenes ahora llevan desvíos de verdad (durmientes largos, agujas, corazón, motor y farol), cables con sus postes donde OpenStreetMap dice que la línea los tiene, postes de telégrafo donde no, señales, y cruces con barreras donde una calle cruza la vía.
- **Trenes sobre sus rieles:** las ruedas golpean en cada junta, más fuerte y más seguido según el peso y la velocidad, cada vagón se mueve con su propia suspensión, y las curvas cerradas tomadas rápido chirrían y sacan chispas. El minimapa muestra el recorrido del tren.
- **Tráfico con carácter:** hay conductores pacientes y otros apurados que tocan más bocina. Ven antes al que se les cruza, lo esquivan, y retroceden si no queda otra o si les tocás bocina dos veces. Algunas motos y bicis pasan en rojo.
- **Gente a pie:** ante un bocinazo vuelve atrás o se apura, corre en vez de caminar acelerada, a veces te hace señas para que pases, y le agradece al que la deja cruzar.
- **Micros de larga distancia:** en «Armá tu línea» dos puntos seguidos pueden estar a cientos de kilómetros. La ruta entre ellos se pide a los servidores públicos de OSRM, con datos de OpenStreetMap. Un viaje así no entra en un solo mapa: se genera por etapas.
- **Puentes y túneles:** en los mapas nuevos, las autopistas y calles elevadas suben por sus rampas sobre pilares, y los túneles y pasos bajo nivel van por debajo del suelo con su boca y su techo. Las calles de distinto nivel ya no se cruzan entre sí.
- **Edificios de todo el mundo:** donde ni OpenStreetMap ni las otras fuentes tienen casas, o les falta la altura, se usa el GlobalBuildingAtlas de la Universidad Técnica de Múnich (CC BY-NC 4.0: uso no comercial).
- **Objetos con tus fotos:** en Herramientas, «Crear un objeto con tus fotos» arma un edificio o un cartel con las medidas y fotos que elijas, y lo deja listo para colocar. Usá fotos tuyas o de uso libre.
- **Cruces:** las calles de tierra y los pasajes ya no llevan sendas, líneas de pare ni rampas amarillas inventadas, y dos cruces cercanos ya no se funden en una sola mancha de asfalto.
- **Árboles:** los jardines y las calles arboladas tienen sus árboles también donde el mapa no los marca uno por uno. El lector de la foto aérea ahora reconoce las copas oscuras, y los jardines y campos llevan pasto y tierra en vez de cemento.
- **Volante:** si ya lo tenés configurado, manejás con él desde el arranque. La palanca de cambios, la pedalera y el freno de mano aparte ya no mueven el mouse.
- **Salida del bus:** en los mapas nuevos arranca en la parada, no unos metros más adelante.
- **Carga:** la búsqueda de objetos espera a que termine de cargar el mapa, para no pelear por el disco.
- **Si la placa de video se reinicia:** Feditor guarda lo que estabas haciendo y se vuelve a abrir solo, en lugar de quedar congelado.

Los mapas hechos con versiones anteriores hay que actualizarlos o generarlos de nuevo para ver los cambios de calles y edificios.

## Novedades de la 1.46

- **Alturas y edificios medidos:** donde el país publica sus mediciones, los mapas nuevos usan su propio relieve (Mapterhorn; casi toda Europa, Estados Unidos, Japón y otros) y el contorno y la altura real de cada edificio: Hong Kong, Países Bajos, Francia, Estonia, Nueva York, las ciudades japonesas de PLATEAU y, en Alemania, Renania del Norte-Westfalia, Baviera, Renania-Palatinado, Berlín y Brandeburgo. En el resto sigue como antes, con las alturas mundiales de 30 m. Para otra ciudad de awesome-citygml, dejá su archivo en la carpeta que abre «Edificios CityGML propios». Buenos Aires (cada volumen de la ciudad, 168 MB que se bajan una sola vez) y São Paulo también usan la altura medida de cada edificio.
- **Texturas reales de los edificios:** PLATEAU, de Japón, publica muchos de sus edificios fotografiados desde el aire. Feditor te avisa cuando la zona las tiene, las baja y pone esos edificios con su forma y sus fachadas. Para otras ciudades que las publican, dejá el archivo CityGML con sus imágenes en la misma carpeta. Se puede apagar.
- **Unir mapas:** ya no sale el aviso de que los mapas están demasiado lejos para unir el terreno: se unen a cualquier distancia, y un objeto perdido a kilómetros ya no molesta.
- **Al abrir:** un mensaje corto recuerda que Feditor es gratis, que recomendarlo ayuda y cómo donar si podés. Con un clic seguís.
- **Líneas de otros años:** buscá una línea como era en otro año, aunque ya no exista. Desde 2012 sale de la historia de OpenStreetMap; de antes, como 2007, sólo lo que alguien guardó en OpenHistoricalMap o en un archivo de horarios viejo. Las calles son las de hoy y el horario es inventado. Lucca y Viareggio de 2005 vienen incluidas, con sus paradas y sus horarios reales (gracias, Luciano).
- **Mapas generados:** alturas más parejas en lomas, terrazas y autopistas elevadas, lado de manejo a elección, y las calles de un pack de splines instalado en lugar del dibujo de Feditor.
- **Lista de objetos:** «Guardar y usar» funciona también si no le pusiste nombre.
- **Proton Bus:** la ventana ya no se congela al elegir una carpeta, y podés pegar una ruta para que busque ahí. Tiene su propia tarjeta junto a crear, fusionar y desde una línea, y encuentra los mapas de mods que ya tenga Proton. También va el suelo pintado (adoquín, asfalto). Los objetos con archivos protegidos por su autor no se copian: van otros simples del mismo tamaño hechos por Feditor (casas, faroles, carteles, refugios), y los cruces los arma el generador de cruces de Feditor. Cada línea puede llevar buses de IA con la frecuencia de su horario, y las salidas van en la imagen del recorrido y en `horarios.txt`. Los mapas que trae Proton adentro no se pueden convertir, y Proton no permite fijar un modelo de bus de IA por línea.
- **Traer mapas de Proton:** las casas y calles entran del lado correcto, el terreno toma la forma del suelo del mapa y lo reemplaza, y los caminos de autos y buses quedan sobre la calle con las curvas redondeadas. También entran los caminos escritos directo en los archivos del mapa.
- **Minimapa:** ahora muestra también los carriles sobre los cruces que son objetos.
- **Vida en la calle:** más gente caminando y esperando, en la cantidad que elijas. Van hasta una parada, suben a un auto estacionado, bajan de uno y siguen a pie, o esperan en el cordón a un auto que va a parar en doble fila. Dos bocinazos mandan a otro lugar a un auto en doble fila.
- **Tráfico:** bicis, monopatines y motos van por el costado y se apartan con la bocina, con una colisión más chica. El tráfico lejano puede actualizarse menos seguido para ahorrar procesador. Las luces ya no se despegan de los autos, y frenan bien antes de doblar una esquina.
- **Tu bus:** se puede reparar después de un choque, rebota menos al chocar rápido y hay una colisión precisa opcional que sigue su forma real, espejos incluidos. Ver colisiones también dibuja en azul el suelo de las calles (`.sli`). Las pinturas se ven más nítidas. La presión de las ruedas es más fácil de cambiar.
- **Tu viaje:** se elige paso a paso: línea, día, recorrido y hora de salida. El cartel «Parada solicitada» avisa cuando alguien quiere bajar de tu bus, y el viaje termina solo en la última parada cuando bajaron todos.
- **Manejo:** el volante tiene su propio modo (K) y sus ajustes de force feedback, separados del mouse. El mouse no se sale de la ventana al manejar. Todo se pausa cuando cambiás de programa.
- **Calles y objetos:** las calles con un perfil de altura más angosto que la calzada ahora sostienen el bus, y el bus ya no choca con la parte invisible de los objetos. Las calles que salían negras se ven con sus colores. Los cruces puestos inclinados ya no levantan ni hunden a los autos y al bus.
- **Cruces:** los autos de la IA pasan si de verdad tienen lugar, y cuando dos se traban en un cruce uno retrocede y deja pasar al otro. Ya no suben a la vereda para entrar a un estacionamiento ni dan la vuelta en medio de una calle que sigue.
- **Sonido de las gomas:** cada goma suena según la velocidad, el piso, la presión, la temperatura, la carga y los golpes, y el relieve del material del piso se escucha. Se puede bajar o apagar.
- **Botón Tráfico:** al lado de Buses en la barra de arriba, con los ajustes de autos y gente.
- **Tránsito por la izquierda:** en mapas del Reino Unido y otros, la gente espera del lado de la vereda y no en la calle, y ya no flota a la altura del cartel de la parada.

## Novedades de la 1.45

- **Exportar a Proton Bus:** llevá un mapa a Proton Bus Simulator con sus líneas, paradas, gente que sube, minimapa y miniatura.
- **Importar de Proton Bus:** traé un mapa de Proton y manejalo en Feditor y openOMSI. El mapa sigue siendo de su autor: para publicarlo hace falta su permiso.
- **Apoyar el proyecto:** después de una hora de uso, Feditor muestra una sola vez cómo colaborar. Sigue siendo gratis.

## Novedades de la 1.44

- **Unir mapas:** el resumen sale en inglés si no usás el editor en español. Además, dos mapas con el mismo nombre ya no muestran un cartel rojo ni se confunden en la lista.
- **Calles nuevas:** una calle puesta con N ya no queda enterrada cuando el terreno sube o baja lejos de donde empezaste.
- **Relieve real:** al bajar las alturas, la vista acompaña al terreno en vez de quedar muy arriba o muy abajo.
- **Buscar texturas:** los resultados salen siempre en el mismo orden, con las copias de invierno y de otras estaciones al final.
- **Ventanas cortadas:** se ven enteros los botones de cuatro ventanas de propiedades.
- **Traducciones:** se tradujeron al inglés varios textos que quedaban en español al elegir y editar buses, en el editor en línea y en la información de los objetos.
- **Controles de la cámara:** estaban mal explicados en la guía. La cámara gira apretando la rueda y se acerca o se aleja arrastrando con el botón derecho.

## Novedades de la 1.43

- **Decoración y fondos:** los mapas nuevos traen puentes colgantes, atirantados, de arco y de hierro, andenes, campanarios, monumentos, torres, grúas y molinos donde los marca OpenStreetMap, algunos árboles más grandes, y un paisaje que sigue más allá del borde del mapa. Se elige cuánto: nada, normal o mucho. Al agregar tiles a un mapa ya hecho, lo de afuera del borde no se extiende. Todavía no salen los ríos más grandes (los que OpenStreetMap divide en más de 160 partes).
- **Trenes y tranvías:** al crear un mapa podés elegir uno de los trenes y uno de los tranvías que tenés instalados en OMSI 2 (o ninguno), y andan todo el día por las vías del mapa. Pasan sin parar en las estaciones y solo donde la vía va a nivel del suelo: en puentes y túneles el recorrido se corta. Feditor no trae trenes propios. En el editor, ahora también circulan los trenes de los mapas que ya los tenían en sus horarios.
- **Casas inglesas:** fuera de Londres, los mapas del Reino Unido usan frentes nuevos del norte y el centro de Inglaterra (ladrillo rojo, piedra, revoque), hechos con fotos de licencia libre; los autores están en `assets/looks/england/AUTORES.txt`.
- **National Express:** varias líneas con el mismo número y la misma empresa ahora salen por separado, cada una con su destino. También aparecen las de larga distancia (Rhylie).
- **Faroles:** ya no quedan parados sobre el asfalto de otra calle cuando dos corren pegadas o se juntan.
- **Recuadro rojo:** se arregló el error que aparecía al ver objetos en 3D en las listas (Rhylie).

## Novedades de la 1.42

- **Actualizar un mapa en su lugar:** un mapa ya generado se rehace con las mejoras nuevas en la misma carpeta. Quedan los objetos y calles que agregaste, moviste o borraste, el terreno y tus tiles; los horarios se escriben de nuevo. Los cruces que no cambiaron no se calculan otra vez, y podés volver a la versión anterior.
- **Liberar espacio en el disco:** en el menú Mapas, una ventana muestra lo que dejó Feditor y ya nadie usa, con su tamaño, y lo borra si vos querés.
- **Mandar registros de errores:** en Ayuda, y solo después de un cierre inesperado, un botón arma el archivo, le quita tu usuario de Windows, correos y claves, lo copia y abre Discord, GitHub o Gmail para que lo pegues. Nada se manda solo.
- **Mapas incompletos:** si un archivo del mapa no se pudo escribir, Feditor lo avisa como error, con el motivo y el espacio libre, en vez de decir «Mapa terminado».
- **Milán (ATM):** el archivo oficial trae los recorridos con las coordenadas mal convertidas; Feditor las corrige y sus líneas ya se pueden generar.
- **Respaldo si OpenStreetMap no responde:** Feditor ya pasaba de un servidor a otro; ahora además podés guardar en tu PC las calles de toda la región (te dice el tamaño antes de bajarla, una sola vez) y, si ninguno contesta, el mapa sale de ese archivo. Lo encontrás debajo del progreso de la generación. Datos de OpenStreetMap, archivos de Geofabrik.
- **Actualizaciones obligatorias:** desde esta versión, si hay una más nueva Feditor pide instalarla para seguir. Sin internet, o si la instalación falla, se abre igual.
- **Recuperación de cambios:** si el editor se cierra de golpe, al volver a abrirlo ofrece el mapa con los cambios que no habías guardado.
- **Listas de objetos:** al crear un mapa podés elegir con qué faroles, árboles, casas, refugios, carteles, bancos y tachos se arma. Las listas se hacen a mano o de un mapa que ya tenés, marcando con casillas cuáles y viéndolos en 3D (idea de Rhylie).
- **Depósitos de la ciudad:** un botón busca los que figuran en OpenStreetMap; elegís uno y las líneas salen de ahí y vuelven. Ahora también sirven los que están en una calle sin salida (Luciano).
- **Volver a bajar las calles:** si corregiste algo en OpenStreetMap, el mapa ya no usa la copia vieja.
- **Paseos peatonales:** salen con su ancho y con la bicisenda aparte (Luciano).
- **Blackpool:** la torre, los arcos de luces sobre la Promenade y las vías del tranvía embutidas en el pavimento (Liam).
- **Buscar líneas por nombre:** en ciudades donde las líneas no tienen número alcanza con una palabra del recorrido.

## Novedades de la 1.41

- **Paradas italianas:** línea amarilla alrededor de la parada y «BUS» pintado en las dos puntas.
- **Lomas y sendas elevadas:** donde OpenStreetMap marca una, ahora sale con relieve. En las sendas elevadas las rampas llevan franjas amarillas (en el Reino Unido siguen con su estilo).
- **Campings:** casillas con galería, casas rodantes y carpas, en filas.
- Hay que generar el mapa de nuevo para verlo. Las tres ideas son de Luciano, del Discord.
- **Contador de usuarios:** Feditor baja una sola vez un archivito de GitHub para saber cuánta gente lo usa. No manda datos tuyos y se puede apagar ([detalles](https://github.com/FelixAyram/Feditor-OMSI-2/blob/main/README.es.md#contador-de-usuarios)).
- **Donaciones:** Feditor sigue siendo gratis. Si querés ayudar, están las formas en la sección [Apoyar Feditor](https://github.com/FelixAyram/Feditor-OMSI-2/blob/main/README.es.md#apoyar-feditor).

## Novedades de la 1.40

- **Calles finas:** en barrios como Recoleta, las calles de un sentido que el mapa marca con un solo carril ya no salen de 3 metros. Hay que generar el mapa de nuevo.
- **Casas sobre la calle:** se descarta un edificio cuyo contorno cruza la calzada.
- **Rampas en las veredas:** placas grises con relieve, alas amarillas y franja podotáctil, con el cordón al ras de la calle. Van en la senda de vereda a vereda y en las esquinas de los mapas nuevos.
- **Marcas, carteles, rejas e isletas:** escribís un texto (SLOW, 20, lo que quieras) o elegís una flecha, un triángulo o una zona rayada, y queda pintado sobre lo que haya abajo. También hay carteles de límite, de paso y de destinos, isletas con balizas y rejas.
- **Límite de velocidad de cada calle:** el generador pone el límite real según OpenStreetMap, con cartel donde cambia (y pintado en el Reino Unido). El tráfico lo respeta y el minimapa lo muestra, en mph donde corresponde.
- **Lomos y pasos de agua:** con la misma herramienta de vereda a vereda dibujás lomos largos o cortos, reductores de goma, tachas y badenes para el agua.
- **Senda de vereda a vereda:** marcás dos veredas y la senda se adapta a lo que haya abajo: calles distintas, cruces u objetos. El cordón se ve bajado en las dos puntas, sin cambiar los archivos de la calle. Podés ajustar ancho, bajada, baldosa táctil y tipo.
- **Más detalles británicos:** lomos partidos, sendas elevadas, rejas en las esquinas con semáforo, carteles, «SLOW» y el límite pintados, y balizas en las isletas.
- **Bajadas en las esquinas:** los cruces nuevos traen el cordón bajado y baldosa táctil donde se cruza.
- **Tránsito de otro mapa:** elegís un mapa que tengas instalado, por ejemplo London, y tu línea usa sus autos y los buses de sus depósitos. También se puede cambiar en un mapa ya hecho.
- **Estilo británico:** los mapas del Reino Unido pintan sus cruces, cebras y paradas como allá: doble línea cortada y triángulo donde se cede el paso, zigzag y globos ámbar en las cebras, y el recuadro amarillo «BUS STOP». También se elige a mano en el generador de líneas y en el creador de cruces.
- **Líneas enteras:** una línea que da la vuelta en medio de una calle ya no queda cortada en ese punto.
- **Depósito a mano:** en la vista previa, el botón «Depósito» te deja marcar la calle donde está. Con más clics dibujás por dónde va hasta donde empieza la línea. La vuelta se calcula sola.
- **Líneas sin vuelta:** si la empresa publica la vuelta en una ruta sin número, como la A de La Spezia, ahora se encuentra. Las líneas circulares muestran adónde van y no la terminal de la que salieron.
- **Al estacionar**, el chofer baja y se va caminando a la vereda, a veces con un acompañante. Antes sólo bajaba gente en doble fila.
- **Autos estacionados:** alguien viene de la vereda, da la vuelta al auto, sube y sale manejando. Si está apretado, maniobra hacia adelante y atrás.
- **Autos en doble fila:** a veces esperan a alguien de la vereda, que sube como acompañante.
- Pasa cerca de la cámara, con la gente y el tráfico encendidos. Las puertas no se ven abrir, porque los autos de OMSI son de una sola pieza.

## Novedades de la 1.39

- **Depósito:** en los mapas de línea nuevos, el turno empieza en un depósito, va vacío hasta la terminal y vuelve al terminar. Usa el depósito que figure en OpenStreetMap; si no hay, elige una calle tranquila cerca. Es una parada con su cartel y su punto de inicio, todavía sin edificio propio.
- **Autos de frente:** si dos no pasan, uno se mete en un hueco libre o retrocede hasta que pase el otro. Frente a tu bus, se corren ellos. Las motos también, y las bicis pueden subir a la vereda.
- **Autos que estacionan:** los de atrás los pasan enseguida si hay lugar, sin hacer fila.
- **Doble fila:** baja una persona y camina a la vereda. La puerta no se ve abrir, porque los autos de OMSI son de una sola pieza.
- **Peatones:** unos pasean, otros van apurados y alguno corre. Corren si el semáforo los agarra cruzando.
- **Pasajeros:** ya no se ven con partes faltantes ni «al revés».

## Novedades de la 1.38

Ahora podés manejar una línea entera sin salir de Feditor.

![Gente subiendo a un bus con la línea y el destino en el cartel](docs/assets/screens/gente-subiendo.jpg)

- **Elegí línea, recorrido y viaje** del mapa en «Elegir línea…». El bus va a la primera parada y la hora se pone sola. Si cambiás de bus en el camino, seguís el mismo viaje.
- **Carteles:** tu bus y los del tráfico muestran su línea y su destino. Si el `.hof` no trae ese destino, el de tu bus se completa en memoria, sin tocar tus archivos.
- **Navegador:** recorrido, dónde doblar y a cuántos metros, velocidad y límite de la calle, parada actual y siguiente, y si vas a horario. Se queda al ocultar la interfaz, y te orienta si te salís del recorrido.
- **Gente:** espera en las paradas, sube si el bus va para su lado, se sienta y baja en su parada. Otros caminan por las veredas del mapa.
- **Tráfico:** los autos aprovechan el hueco si pisás su carril. Con dos bocinazos, el que tenés enfrente retrocede unos metros; con el intermitente puesto, el de al lado avanza o retrocede.
- **Volantes, joysticks y mandos** para manejar y para editar, con fuerza en el volante, en Ajustes > Controles ([ver la página](docs/assets/screens/controles.jpg)).
- **Gomas dobles:** las ruedas de atrás se detectan mejor, la goma se dibuja más suave contra el cordón y el bus sube cordones despacio, sin envión.
- **Manejo:** P pausa todo, Escape devuelve la interfaz, la cruz del mouse ya no se ve doble y el menú de arriba no baja al acelerar en pantalla completa.
- **Árboles 3D** que salían sin tronco, ahora lo tienen.
- **Discord:** si querés, tu perfil muestra que estás usando Feditor. No dice qué mapa ni qué archivos abrís.

| El navegador en la línea 115 | Buscan asiento y se sientan | Los autos pasan por el hueco |
|---|---|---|
| ![El navegador muestra el recorrido y la próxima parada](docs/assets/screens/navegador.jpg) | ![Un pasajero camina por el pasillo y otro ya está sentado](docs/assets/screens/pasajeros.jpg) | ![Un auto pasa junto a un bus que pisa su carril](docs/assets/screens/hueco.jpg) |

La fuerza en el volante se probó con un volante simulado, no con uno real. Si algo anda raro con el tuyo, contanos cuál es. El cartel del MAN de Berlín se lee poco de día por el reflejo del vidrio.

## Novedades de la 1.37

![Playa Bristol generada, con arena, carpas y sombrillas](docs/assets/screens/playa-bristol.jpg)

- **Playas:** arena que se oscurece junto al agua, carpas, sombrillas, caminos de madera y casillas de guardavidas. Donde hay playa ya no aparece un muro en la orilla.
- **Bosques:** suelo de hojas, arbustos, troncos caídos y muchos más árboles, primero junto a las calles.
- **Plazas:** más pasto y más árboles, aunque la foto aérea sea de invierno.
- **Guardar mapas grandes sin perder nada:** en mapas que no entran enteros en memoria, al alejarte, volver y guardar podían faltar objetos a menos de 1 m del borde de un tile. También podían repetirse o reaparecer calles que moviste o borraste, y perderse los postes de una calle movida a otro tile.
- **Pincel de tráfico:** repetir la misma regla ya no deja un paso de deshacer vacío.
- **Ampliar un mapa viejo** conserva su pintura; las texturas nuevas se suman al final.
- **Ventana de novedades:** los puntos ya no tapan el botón Anterior, dice en qué página estás y aparece siempre adelante. Después de actualizar, Feditor abre por encima de las otras ventanas.
- **Texturas del juego:** al elegirlas para las calles, Feditor ya no toma láminas con baches ni líneas pintadas.

| Un bus propio en una calle generada | La goma se aplasta de verdad (tocá para ver el video) |
|---|---|
| ![Un bus de la línea 126 en una calle generada](docs/assets/screens/bus-126.jpg) | [![La goma contra un cordón, a 120 y a 60 psi](docs/assets/video/goma-3d.jpg)](docs/assets/video/goma-3d.mp4) |

Playas, plazas y bosques piden generar el mapa de nuevo. El video es una reconstrucción con la física de Feditor. Esta versión no se revisó dentro de OMSI 2.

## Novedades de la 1.36

![Feditor abre con las fotos de tus mapas](docs/assets/screens/explorador-mapas.jpg)

| Cruce de Innsbruck | Armá tu línea |
|---|---|
| ![Un cruce de Innsbruck generado, con sus islas](docs/assets/screens/cruce-innsbruck.jpg) | ![La ventana para armar una línea propia sobre la foto aérea](docs/assets/screens/arma-tu-linea.jpg) |

- **Más FPS:** FSR 1 y FSR 3.1 agrandan una imagen más chica, Mantener FPS baja la escala sola para sostener 30 o 60, y hay un límite de FPS. Con FSR 1 al 67 %, X10 Berlin manejando un bus pasó de 107 a 147 fps de media, y de 69 a 82 en el 1 % más lento.
- **DLSS, experimental:** para placas NVIDIA RTX. Su licencia no deja incluirlo: Ajustes dice qué archivos de NVIDIA hay que agregar. No lo probamos en una RTX.
- **Elegí la resolución:** ventana, pantalla completa sin bordes o una resolución propia, en el monitor que quieras.
- **Notebooks y PC viejas:** Sombreado simple y Reflejos fijos de OMSI alivian la placa de video.
- **Abre siempre con tus mapas:** la ventana vieja del comienzo ya no está. En el explorador también cambiás la carpeta de OMSI 2, abrís un mapa sólo para ver y elegís los gráficos.
- **Armá tu línea:** ¿no está publicada? Tocá su recorrido y sus paradas en el mapa, y Feditor hace el resto.
- **Líneas completas:** cuando la empresa publica una línea en tramos, entran todos. La vista previa tiene un buscador de paradas.
- **Calles más parejas:** menos lomos y cuestas imposibles, muchos menos carriles que se cortan, calles que pasan por debajo de las vías, e islas y carriles más parecidos a los reales en los cruces.
- **Varios objetos a la vez:** + Agregar deja marcar varios juntos, también entre los que usa otro de tus mapas.
- **Deshacer y rehacer, revisados:** probamos crear, mover, borrar, pegar, reemplazar, pintar y esculpir con cientos de pasos y corregimos lo que fallaba.
- **Guardar sin perder calles:** al guardar, algunas calles y objetos podían no volver al abrir el mapa de nuevo.
- **Guardar objetos sin dañar acentos:** al guardar los paths de un .sco, las letras como ß, ü o ñ quedaban ilegibles para OMSI. Si editaste paths con una versión anterior, la copia .bak que está al lado del archivo tiene el original.
- **Lluvia más liviana** y sin rayas con FSR 3.1.

Medido con un Core i3-12100F, una Radeon RX 570 y 1600×900, sin VSync. Las 1004 pruebas automáticas del simulador salen bien. Esta versión no se revisó dentro de OMSI 2. Los cambios en calles y cruces piden generar el mapa de nuevo.

## Novedades de la 1.35

![Las motos, bicis y monopatines eléctricos nuevos](docs/assets/screens/dos-ruedas.jpg)

| Adelantamientos | Buscador de líneas por país |
|---|---|
| ![Un auto que pasa a un vehículo más lento en una calle de doble mano](docs/assets/screens/adelantamiento.jpg) | ![El buscador de líneas con un país elegido y las líneas encontradas](docs/assets/screens/buscador-lineas.jpg) |
| **Bus articulado en la vista previa** | **Flechas de ruta** |
| ![Un bus articulado con sus dos mitades en la vista previa](docs/assets/screens/vista-previa-articulado.jpg) | ![Una flecha de ruta pasado un cruce, con la línea y su destino](docs/assets/screens/flecha-de-ruta.jpg) |

- **Menos tirones:** el mapa, los autos estacionados y los horarios se preparan aparte y entran de a poco. Hamburg Linie 20, con 46 autos, anduvo a 60 fps parejos. El cuadro más largo duró 32 ms; en la 1.34 eran unos 300.
- **Agregar un bus ya no congela el editor:** buscar su archivo de destinos (.hof) podía frenarlo hasta 47 segundos. Ahora se busca aparte y los carteles se completan después.
- **Tráfico en mapas que quedaban vacíos:** cuando un mapa no dice qué autos usa, Feditor toma los de su grupo por defecto. En la prueba había 23 autos a los 3 segundos.
- **Cambiar de mapa sin cierres:** el editor podía cerrarse si los horarios cambiaban mientras sus buses circulaban.
- **Guardar ya no pierde calles en los bordes:** las calles y objetos apoyados justo en el borde de un tile podían perderse o quedar repetidos al guardar. Ahora cada uno se guarda una sola vez, en su tile. Lo que ya se perdió con una versión anterior no vuelve solo: si te falta algo cerca de un borde, buscalo en una copia de tu mapa.
- **Abrir un mapa no mueve sus calles:** al cargarlo, una calle que no coincidía exacto con el final de la anterior se corría hasta tocarla, y quedaba así si guardabas.
- **Deshacer no toca el resto del mapa:** Ctrl+Z podía borrar lo que se había cargado después de ese paso. Al guardar, esos tiles quedaban vacíos.
- **Vista del conductor (F1) sin saltos:** el tablero saltaba hasta 19 píxeles de un cuadro al otro. Ahora son 2 o 3.
- **Buscador de líneas por país:** primero el país, después el número, la empresa o el barrio en un solo campo. Una vez leído el país, la búsqueda anda sin internet.
- **Los autos manejan y estacionan como la gente:** pasan a los lentos cuando ven lejos y van más despacio donde queda poco lugar. Estacionan de frente si hay espacio y marcha atrás si el hueco es justo.
- **Lugar para tu bus:** si un auto estorba cuando doblás, avanza, se corre o retrocede. Dos bocinazos cortos lo apuran.
- **Motos, bicis y monopatines nuevos:** nueve modelos, con ropa, caras y cascos distintos, y luces que funcionan. En el semáforo apoyan un pie.
- **Cubiertas y suspensión de un bus real:** la goma se aplasta según la presión y los badenes sacuden menos el bus. Los cables que cruzan la calle lo levantaban hasta 1,7 m; ahora no pasa de 4 cm.
- **Flechas de ruta desde el editor:** Herramientas > Flechas de ruta pone las flechas del juego para un recorrido entero o de a una, y las cambia o las quita.
- **Buses articulados enteros:** la vista previa muestra las dos mitades, gira más fluida y dice cuánto falta para cargar.
- **Mejores fachadas:** los pisos italianos ya no salen estirados, los edificios altos se repiten menos y se fueron las paredes onduladas de Palermo.

Medido con un Core i3-12100F, una Radeon RX 570 y una pantalla de 60 Hz, manejando un bus 90 segundos en cada mapa. X10 Berlin, con 187 autos, dio 59 fps de media y una pausa de 0,3 segundos. Las 990 pruebas automáticas del simulador salen bien. Esta versión no se revisó dentro de OMSI 2.

Para tener en cuenta: las fachadas nuevas piden generar el mapa de nuevo. Mientras se carga una textura, el objeto se ve gris un momento. Las juntas chicas y los lomos de burro se sienten un poco más que antes. Con OpenGL la vista del conductor todavía puede temblar un poco.

Los resultados dependen de la PC, el mapa y los ajustes.

## Novedades de la 1.34

![Una avenida de Buenos Aires generada, con su Metrobús y casas a los dos lados](docs/assets/screens/zona-buenos-aires.jpg)

| Buenos Aires, línea 34 | Viareggio | La Spezia |
|---|---|---|
| ![Un cruce del mapa generado de Buenos Aires](docs/assets/screens/zona-cruce.jpg) | ![Un puente sobre el canal y un cruce del mapa generado de Viareggio](docs/assets/screens/zona-viareggio.jpg) | ![Una calle del mapa generado de La Spezia](docs/assets/screens/zona-la-spezia.jpg) |

| Zona real | Tráfico con más vida |
|---|---|
| ![La herramienta Zona real con un rectángulo marcado en el mapa y la lista de lo que hay ahí](docs/assets/screens/zona-herramienta.jpg) | ![Autos que doblan en un cruce y una moto al lado](docs/assets/screens/trafico-vivo.jpg) |
| **Segunda vista** | **Flechas de ruta** |
| ![Una segunda vista 3D desde arriba, sobre la principal](docs/assets/screens/segunda-vista.jpg) | ![Una flecha de ruta pasado un cruce de La Spezia, con la línea y su destino](docs/assets/screens/flecha-de-ruta.jpg) |

- **Cruces según su foto:** cada uno se lee de la foto aérea y de OpenStreetMap, y recibe los cordones, sendas e isletas que más se le parecen. Las veredas bajan en pendiente hasta el terreno en vez de terminar en una pared. Antes de los últimos arreglos de esta versión, nuestra revisión automática encontraba fallas graves en 1 de 550 cruces de Buenos Aires (línea 34), 1 de 1071 de Viareggio y 0 de 919 de La Spezia.
- **Casas donde están de verdad:** contornos y alturas salen de OpenStreetMap, Overture y Google Open Buildings, con rejas, garajes y bajadas de autos. Frentes, techos y calles siguen a la ciudad: Buenos Aires (con Palermo, Colegiales, Flores, la zona de la 9 de Julio y San Francisco Solano), Londres, París, Irlanda, Polonia, Alemania, Países Bajos, Italia, España y Estados Unidos, con fotos de licencia libre. Las calles también pueden usar las texturas que ya tenés en OMSI.
- **Zona real:** en Terreno > Zona real marcás un lugar y Feditor lo llena con lo que hay ahí: agua con el terreno hundido, muelles, árboles, plazas, vías de tren, flechas y sendas peatonales.
- **Líneas de colectivo sólo desde GTFS:** recorridos, paradas y horarios salen de los datos de cada empresa.
- **Flechas de ruta como en Grundorf:** las flechas del propio juego cuelgan pasado cada giro de la línea, con el destino, y también donde sigue derecho o donde no hay que entrar. OMSI 2 las muestra con las flechas de ruta activadas.
- **Cruces a mano, más rápido:** arrimás una calle a otra y el cruce se hace solo, o hacés clic en medio de una calle para abrir una lateral. Hay herramientas nuevas para dársenas, carriles de giro, canteros, bifurcaciones, lomos de burro y pasos a nivel.
- **Tráfico con más vida:** los autos buscan lugar, estacionan y se van, y algunos quedan en doble fila. Motos y bicis se meten entre carriles. Ambulancias y patrulleros piden paso. Elegís cuánto de cada cosa.
- **Sonido y brillo:** el tráfico se oye desde donde está, y su pintura ya no parece cromada.
- **Ruedas con volumen:** el colectivo apoya la cubierta entera. Radio, llanta, ancho, presión y suspensión se ajustan por rueda, con la cubierta y la llanta marcadas en 3D.
- **Dos monitores:** una segunda vista, o los paneles, en su propia ventana.
- **Sin mapa vacío al cargar:** el editor aparece cuando sus calles y objetos ya están puestos. Mientras tanto, la tarjeta de carga los va contando.

Estos mapas se revisaron en Feditor, no dentro de OMSI 2. El tráfico, el sonido y las ruedas nuevos pasan sus pruebas automáticas, pero todavía tienen poco uso. Los mapas generados antes hay que generarlos de nuevo para tener los cambios.

## Novedades de la 1.33

- **Enganchar con Ctrl sin que se dé vuelta:** al mover una calle o un objeto y mantener Ctrl, se une al extremo que está bajo el mouse en el sentido que ya tenía. Antes podía girar 180° con mover apenas el mouse.
- **Tab elige la posición:** con Ctrl apretado, Tab da vuelta la calle o pasa por las posiciones posibles de un cruce. Un cartel al lado del mouse lo recuerda.
- **Los carriles se alinean solos:** la calle que movés usa el carril que corresponde. F9 lo cambia a mano.
- **Objetos en su lugar:** los .sco con carriles quedaban corridos al engancharse. Ahora también podés usar Ctrl al colocar un objeto nuevo.

## Novedades de la 1.32

- **Reflejos en tiempo real, nuevos:** los vidrios se ven oscuros desde afuera y muestran los árboles, las casas y el cielo que tienen alrededor, sin deformarse. Podés elegir la resolución (hasta 1024), la distancia y cada cuánto se actualizan.
- **Árboles con volumen:** los árboles cercanos ya no son láminas cruzadas. Tienen tronco redondo y miles de hojas en toda la copa.
- **Tutorial guiado:** trece lecciones cortas que muestran en pantalla dónde tocar. Se repiten cuando quieras desde Ayuda, y el botón «?» explica la pestaña abierta.
- **Tráfico más vivo:** en los mapas sin caminos dentro de los cruces, los autos ya no desaparecen en las esquinas. El editor une los carriles.
- **Varios buses a la vez:** el botón Buses agrega buses, elige cuál manejás, los mueve con el mouse y los quita. No se guardan en el mapa.
- **Suspensión con tope:** al llegar al límite sube el bus, en vez de atravesar los tapa ruedas. El recorrido se ajusta y las ruedas se pueden ver en 3D.
- **Archivo .hof automático:** los mapas hechos desde una línea ya traen destinos y paradas para los carteles.
- **Manejo:** pantalla completa, zoom con clic derecho, cámara más suave y que no atraviesa el asiento.
- **Alturas más suaves al generar mapas:** los datos de altura incluyen techos y árboles, y las calles parecían una montaña rusa. Ahora se limpian: en nuestra prueba en Buenos Aires las pendientes bajaron a la mitad.
- **Idioma nuevo:** neerlandés.
- **Correcciones:** vidrios que se dibujaban encima de todo, carteles que quedaban en blanco, objetos .x que se veían mal, rayas blancas en vidrios de algunos buses, relieve de la calle según el ángulo y calles «onlyeditor» que se veían al manejar.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.31

- **Buscador de líneas más fácil:** «Mapa desde una línea» ahora va por pasos. Escribí la ciudad y elegí de la lista, o escribí sólo el número (por ejemplo 84) y filtrá por país. Al marcar una línea se eligen la ida y la vuelta.
- **Más idiomas:** italiano, polaco, ucraniano, checo, turco, húngaro, rumano, neerlandés, luxemburgués, japonés y coreano. Son traducciones automáticas: si ves algo raro, avisá.
- **Ajuste automático de gráficos:** una prueba corta recorre tu mapa y elige la calidad para tu PC. También hay una calidad Mínima para notebooks con poca memoria de video.
- **Panel de rendimiento:** tocá los FPS para ver promedio, mínimo, 1 % bajo, procesador y placa de video.
- **Mejor rendimiento:** en nuestra prueba, Grande Porto en Ultra pasó de unos 72 a 90 fps (Ryzen 5 3400G y RX 570, 1600×900). De cerca las texturas quedan nítidas, y a lo lejos usan menos memoria.
- **Exportar el 3D de Google Earth** (no oficial) para uso personal y educativo.
- **Casas optimizadas (opcional, en prueba):** el generador puede hacer sólo las paredes que se ven desde las calles.
- **Opción para no guardar registros** y una ventana de novedades con botones para probar cada cosa.
- **Correcciones:** texturas que quedaban negras al cambiar la calidad, y deshacer y rehacer al mover objetos.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.30

- **El doble de fps en mapas pesados:** en nuestra prueba, Grande Porto en Ultra con todo el tráfico pasó de unos 35 a 70 fps, y el tirón más largo, de unos 0,7 a 0,1 segundos (Ryzen 5 3400G y RX 570, 1600×900). Lo que queda tapado por edificios ya no se dibuja, y las texturas y los modelos se preparan en segundo plano.
- **Menos memoria:** en la misma prueba, la memoria de video bajó de 4,9 a 3,0 GB. Ultra ahora usa MSAA x4 con SMAA en lugar de x8, porque en nuestras fotos no se notó diferencia. Si tenías x8 guardado, pasa a x4 y podés volver a elegirlo en los ajustes.
- **Tráfico y semáforos:** los autos de la IA ya no se inclinan al pasar bajo los cables del tranvía, y los semáforos se encienden aunque el mapa todavía esté cargando.
- **Mapas hechos desde una línea, más exactos:** las calles y los carriles siguen de largo en las uniones, los tramos entre dos cruces ya no se enciman ni dejan huecos, y las curvas en las uniones son suaves.
- **Horarios que nombran bien cada carril:** en los mapas generados, algunos tramos y paradas apuntaban a otro tile, y a todos les faltaba el número de carril que usa OMSI 2. Si ya tenés un mapa generado, abrí «Ampliar el mapa abierto» y tocá «Corregir los horarios»: antes guarda un punto de restauración.
- **Ampliar un mapa trae las calles reales:** en los mapas con sólo las calles del recorrido, los tiles nuevos salían vacíos. Ahora vienen con sus calles, cruces, casas y árboles.
- **Coordenadas reales como en OMSI 2:** los tiles se ubican con las mismas cuentas que usa el juego.
- **Carga sin frenarse:** la primera vez, el mapa podía quedarse quieto mientras se leían todas las tipografías. Ahora se leen aparte.
- **OpenGL:** los autos con textura de transparencia aparte se veían casi invisibles. Corregido.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.29

- **Las calles coinciden en los mapas con coordenadas reales:** en esos mapas, las calles podían verse corridas hacia un costado donde se juntan dos tiles, y más cuanto más lejos estabas del punto de partida. En Berlin-Spandau el corrimiento más grande era de 93 cm; ahora es de 6 cm, y en promedio de 1 cm. Los archivos del mapa estaban bien y no hay que repararlos. Si moviste calles en Feditor para cerrar esos huecos, volvé a mirar esos lugares.
- **Los mapas pesados andan mejor:** en nuestra prueba, Grande Porto en Ultra, con todo el tráfico cambiado por buses articulados, pasó de unos 31 a 37 fps, con la mitad de tirones largos (Ryzen 5 3400G y RX 570).
- **Menos memoria de video:** las texturas ahora se comprimen al cargar. En la misma prueba, el uso bajó de 6,5 a 4,8 GB.
- **Los puntos de partida quedan donde los ponés:** en los mapas con coordenadas reales, mover uno podía guardarlo en otro lugar. Corregido.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.28

- **Manejar es más fluido en mapas pesados:** en nuestra prueba, el mapa de las líneas 84 y 59 juntas, en Ultra y con 400 autos, pasó de 78 a 94 fps de promedio, y el tirón más largo de 210 a 46 ms (Ryzen 5 3400G y RX 570).
- **El tráfico ya no frena la imagen:** se calcula aparte y la imagen no lo espera. Los articulados y los autos estacionados tampoco la congelan al aparecer.
- **Los mapas grandes se completan antes:** los que tienen muchísimos objetos, como Grande Porto, terminan de cargarlos varias veces más rápido.
- **Espejos del bus a tu gusto:** en Ajustes > Gráficos elegís sombras, distancia, resolución, imágenes por segundo y detalle, o los apagás. Sólo se dibujan los espejos que se ven.
- **Semáforos que siempre se leen:** las sombras ya no los oscurecen, se ven desde lejos y también iluminan de día.
- **Luces más lindas:** los faros de los autos, de los buses y de la calle se ven más naturales.
- **Los recorridos empiezan donde deben:** algunos ponían el bus en otro lugar cuando el mapa no decía dónde está la primera parada. Corregido.
- **Menos para dibujar:** las piezas muy chicas y lejanas que nadie llega a ver se dejan afuera.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.27

**Un mapa de OMSI 2 desde una línea de colectivo real, en pocos clics.**

1. **Buscá la línea:** escribí la ciudad y el número. Cada resultado dice desde dónde y hasta dónde va, y ya no se mezclan líneas de otros países que se llaman igual.
2. **Mirá el recorrido:** toda la línea aparece en pantalla completa sobre la cuadrícula de tiles, con las calles que se van a generar en color.
3. **Ajustalo:** sumá o sacá calles, extendelas hasta el borde del tile, cambiá carriles y ciclovías, decidí dónde hay casas y elegí el bus. El metrobus, las autopistas, las avenidas y las ciclovías cercanas se suman con un clic cada uno. También podés deshacer.
4. **Generá:** Feditor arma calles, cruces, semáforos, casas, árboles, paradas y horarios en segundo plano. En nuestra prueba, una zona de 4 tiles tardó unos 80 segundos (Ryzen 5 3400G); las líneas largas tardan más.

![Vista previa del recorrido de la línea 84 de Buenos Aires](docs/assets/screens/route-preview-es.jpg)

| Buscar la línea | Ajustar calles, carriles y casas | Horarios reales |
|---|---|---|
| ![Búsqueda de la línea 84 de Buenos Aires con los dos sentidos](docs/assets/screens/route-search-es.jpg) | ![Una calle elegida en la vista previa con sus carriles, ciclovía y casas](docs/assets/screens/route-street-es.jpg) | ![Salidas de un día hábil, hora por hora](docs/assets/screens/route-timetable-es.jpg) |

- **Horarios reales:** donde la ciudad publica sus horarios en un archivo GTFS, el mapa los usa, con días hábiles, sábados y domingos por separado. La vista previa los muestra en una tabla.
- **Crear mapa nuevo** ahora pregunta cómo querés empezar: con una línea, con las calles de un lugar real, vacío en un lugar real o vacío y ficticio.
- **Editar un cruce después:** hacé clic en un cruce hecho con Feditor y elegí "Editar cruce". Ves la lista de sus calles, podés sacarlas o agregar otras, y el cambio se ve al instante en el mapa.
- **Fotos aéreas:** se fueron los servidores que ya no responden, la resolución sigue lo que cada servidor tiene de verdad y tus claves se prueban con un clic.
- **Tráfico IA:** los embotellamientos en los cruces se vuelven a destrabar.

**Para tener en cuenta:** los horarios son tan recientes como el archivo publicado; el de Buenos Aires, por ejemplo, es de 2019. Algún cruce puede necesitar un retoque. Probamos los mapas generados en Feditor y openOMSI, no dentro de OMSI 2.

## Novedades de la 1.26

- **Mucho más rápido con mapas grandes y tráfico:** en nuestra prueba, el mapa de las líneas 84 y 59 juntas, en Ultra y con el tráfico al máximo, pasó de 38 a 125 fps con la cámara quieta y de 34 a 100 volando sobre el mapa (Ryzen 5 3400G y RX 570).
- **Menos tirones:** el tráfico se calcula aparte y ya no frena la imagen.
- **Sombras y rayos de sol** que cuestan mucho menos, con la misma imagen.
- **Paths visibles:** mostrar miles de rieles ya casi no baja los fps.
- **Semáforos lejanos:** los que estaban a más de 300 metros de la cámara quedaban fijos; ahora cambian todos, también mientras carga el mapa.
- **Autos que no arrancaban:** con muchos fps, los autos parados en un semáforo podían quedarse quietos con la luz en verde. Corregido.
- **Colectivos de línea:** algunos arrancaban bajo tierra después de editar una calle o un cruce. Corregido.
- **Elegir un colectivo:** "Buses IA (horario)" muestra todas las salidas del día por línea; al que todavía no salió lo podés poner ya donde empieza su recorrido o ir a su hora. Y el elegido aparece antes.
- **Congelamiento al cargar:** a veces el editor podía quedar colgado mientras abría un mapa. Corregido.

El resultado depende de la PC, del mapa y de los ajustes.

## Novedades de la 1.25

- **Mapas generados mucho más livianos en openOMSI:** la línea 84 de Buenos Aires completa pasó de 15 a unos 73 fps en la prueba. Los cruces y veredas usan muchos menos tramos.
- **Sólo las calles del recorrido:** el mapa trae las calles por donde pasa el colectivo y el comienzo de las que lo cruzan, no las paralelas. Se puede apagar para tener todas.
- **Todas las líneas que pasan:** también las que sólo cruzan una calle del recorrido.
- **Varias líneas manejables en un mismo mapa:** elegís más de una en la ventana Mapa desde una línea de colectivo.
- **Ruedas que apoyan:** los cruces ya no dejan caer al colectivo en openOMSI, y los objetos quedan a la altura del terreno.
- **Rutas sin cortes:** los recorridos cambian de a un carril por vez.
- **Metrobús y carriles sólo bus** cerrados para los autos.
- **Más parecido a la ciudad real:** más carriles donde los hay, autos estacionados, plazas, cementerios, adoquines donde OpenStreetMap los marca, árboles ubicados según la foto aérea y frentes completos con edificios de OMSI 2.
- **Semáforos** ubicados del lado de enfrente, como en la calle, y sin postes sobre el asfalto.
- **Suelo pintado:** el editor respeta cuántas veces se repite cada textura.

Los mapas hechos con versiones anteriores hay que generarlos de nuevo para tener estas mejoras. Se probaron en openOMSI, no dentro de OMSI 2. En avenidas muy anchas puede quedar algún cruce para retocar.

## Novedades de la 1.24

- **Cruces de un clic:** Herramientas → Cruces de un clic (viene apagado). Pasás el mouse donde se juntan calles, hacés clic y el cruce queda hecho. Si después movés una calle, el cruce se adapta solo. Ctrl+Z lo deshace. Es la primera versión: para un cruce más trabajado conviene el creador de cruces.
- **Tiempos de los semáforos:** el creador de cruces muestra una barra por calle y por senda peatonal. Arrastrás los verdes, ves el cruce en cualquier segundo y te avisa si dos verdes se cruzan.
- **Ampliar un mapa generado:** en la ventana Mapa desde una línea de colectivo elegís tiles vecinos y se suman con sus calles y casas, unidos a lo que ya hay. Tus tiles no se tocan. Solo para mapas generados desde esta versión.
- **Objetos en fila:** Herramientas → Objetos en fila al costado pone luces, árboles o conos cada tantos metros junto a las calles elegidas.
- **Splines más fáciles:** las miniaturas de los .sli muestran la forma y los carriles, y con Ctrl la calle nueva se engancha a un carril.
- **Los materiales se ven en el editor:** relieve, profundidad, brillo y metal de los mapas que generás con el botón Materiales. Se apaga en Ajustes → Gráficos.
- **Lluvia:** el asfalto mojado refleja la escena y el reflejo ya no parpadea.
- **Mapas desde una línea:** calles que siguen mejor su curva real, puentes y túneles con más altura libre, casas a la altura de la calle, y cruces y calles iguales que se reutilizan en lugar de repetir archivos.
- **Rendimiento:** Tracks ya no frena al moverte con una ruta elegida, y al saltar lejos las calles aparecen primero (13 segundos en lugar de 34 en la prueba).

## Novedades de la 1.23

### Un mapa desde una línea de colectivo

**Mapas → Mapa desde una línea de colectivo.** Elegís ciudad y línea, y Feditor arma el mapa en segundo plano: calles con
sus carriles, cruces, puentes, autopistas, semáforos, casas, árboles, paradas, rutas y horarios. Podés entrar a editar
cuando está listo el primer tile.

![Una avenida del mapa generado que pasa por debajo de una autopista](docs/assets/screens/busline.jpg)

- **De dónde salen los recorridos**: OpenStreetMap, un archivo GTFS tuyo, o el catálogo mundial de empresas de transporte
  (GTFS, el formato que las empresas le entregan a Google Maps).
- **Modelar en Make mesh .o3d**: figuras listas (cubo, plano, círculo, esfera y más), imán, foto satelital de fondo,
  buscador de texturas y cuentagotas.
- **Materiales**: genera normal map, altura, oclusión, rugosidad, metal y ORM desde las texturas de un .sco o .sli.
- **Pinceles**: el círculo, el cuadrado y el lazo se ven sobre el terreno.

## Novedades de la 1.22

### Una sola ventana de ajustes

Todas las opciones están ahora en **Ajustes**, por página: gráficos, distancia y carga, ayudas visuales, interfaz, sonido,
tráfico y bus. Un botón de calidad cambia de una vez todo lo de gráficos, distancia y carga, y después podés ajustar cada
opción.

![La ventana de Ajustes en la página Gráficos, con los presets de calidad y el antialiasing](docs/assets/screens/settings.jpg)

| Preset | Antialiasing | Sombras del sol | Objetos hasta | Tiles alrededor de la cámara | fps en la 1.22* |
|---|---|---|---|---|---:|
| **Muy baja** | ninguno, render al 75 % | no | 300 m | 1 | 275 |
| **Baja** | FXAA | 300 m | 450 m | 1 | 230 |
| **Media** | MSAA x2 + SMAA | 500 m | 600 m | 2 | 190 |
| **Alta** | MSAA x4 + SMAA | 900 m | 900 m | 3 | 152 |
| **Ultra** | MSAA x8 + SMAA | 1500 m | 1500 m | 5 | 82 |

<sub>* Medido con la versión 1.22: cámara girando, Radeon RX 570, 1600×900. Es una sola PC y una sola prueba: tus números
dependen del mapa, la placa de video y el tráfico. Desde la 1.30, Ultra usa MSAA x4 con SMAA.</sub>

- **Bordes suaves**: MSAA x2, x4 o x8, FXAA o SMAA, y un refinado que junta 16 imágenes cuando la cámara se queda quieta.
- **Escala de render** de 50 % (más fps) a 200 % (más nítido).
- **Imagen**: sombras de contacto, resplandor de luces, nitidez, brillo y cinco estilos (OMSI, Natural, Cálido, Suave, Vivo).
- **Horizonte**: el borde del mapa cargado se funde con el cielo en vez de cortarse de golpe.

<p>
<img src="docs/assets/screens/city-day.jpg" width="32%" alt="Calle de la ciudad de día">
<img src="docs/assets/screens/city-sunset.jpg" width="32%" alt="La misma ciudad al atardecer">
<img src="docs/assets/screens/night-lights.jpg" width="32%" alt="La ciudad de noche con los faroles encendidos">
<img src="docs/assets/screens/buenos-aires-hospital.jpg" width="49%" alt="Un hospital y una ambulancia con el cielo nublado">
<img src="docs/assets/screens/buenos-aires-street.jpg" width="49%" alt="Una calle arbolada con autos estacionados">
</p>

Estas dos últimas son del mapa *Buenos Aires*, de Mei, visto a pie en el editor.

### Un buscador que sigue tu ritmo

Al agregar un objeto o una calle, el buscador mira solo archivos `.sco` y `.sli` y trabaja en segundo plano, así que
escribir no congela el editor. Encuentra archivos y carpetas por nombre y pone primero las carpetas que más usás.

![El buscador con una palabra escrita y las carpetas, objetos y splines que coinciden](docs/assets/screens/search.jpg)

### 18 idiomas y filtros para daltonismo

La interfaz está en **español, inglés, alemán, francés, portugués, ruso, chino, italiano, polaco, ucraniano, checo, turco,
húngaro, rumano, neerlandés, luxemburgués, japonés y coreano** (**Ajustes → Interfaz**). En la misma página hay filtros para deuteranopia, protanopia y tritanopia con intensidad ajustable, una vista en grises y un tamaño de
texto de hasta 140 %.

<p>
<img src="docs/assets/screens/languages.jpg" width="49%" alt="La lista de idiomas en la ventana de Ajustes">
<img src="docs/assets/screens/colorblind.jpg" width="49%" alt="La vista 3D con un filtro para daltonismo activado">
</p>

El editor también arranca en oscuro, sin ventanas blancas.

## Qué podés hacer

### Manejar un bus dentro del editor

Elegí cualquier bus de tu OMSI 2, ponelo en el mapa y manejalo: con su motor, caja, sonidos, física y scripts.
El editor nunca se cierra: podés seleccionar una
spline, mover un objeto o cambiar la hora del día con el bus andando.

- **Cámaras de la cabina como en OMSI**, sacadas del `.bus` del propio bus (F1 conductor, F2 pasajero, F3 exterior,
  F4 mapa libre), girar la cabeza con el mouse y zoom de precisión como OMSI.
- **Espejos que funcionan**, dibujados como en openOMSI.
- **Día y noche**: faros, luces interiores y tablero se encienden como en el juego.
- Frená, apretá **F7**, bajate y caminá; llevá el bus como un objeto; **F7** otra vez para volver a subir.
- **Bus manejado por IA**: dejá que la IA maneje tu bus por su recorrido, con paradas y semáforos.

![Vista desde la cabina en el tráfico, con el espejo izquierdo mostrando la calle de atrás](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Vista desde la cabina de noche">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="El bus de noche junto a una estación de servicio iluminada">
</p>

### Ver el flujo del tráfico

Los autos IA y los buses IA con horario circulan con el editor abierto: ves al instante si un cruce, un carril o un
programa de semáforos funciona. Hacé click en un auto IA para verlo o borrarlo, click en un auto estacionado para
elegir su car park, y seguí o manejá cualquier bus con horario desde **Herramientas → Buses IA (horario)**. Entre ellos
andan motos, bicis y monopatines eléctricos, y los autos se adelantan y estacionan junto al cordón.

### Editar calles, objetos y paths

- **Splines (`.sli`)**: mover, rotar, encadenar y reajustar calles con gizmos; pendiente, peralte y skew en cada
  extremo; los carriles de autos y peatones se dibujan encima.
- **Objetos (`.sco`)**: seleccioná cualquier objeto para ver sus mallas, texturas y LODs; movelo, rotalo, copialo,
  reemplazá todas sus copias de una vez, colocá prefabs.
- **Editor de paths**: editá los paths de IA de un objeto en su lugar con un wireframe en vivo; *AA* rellena solo los
  huecos entre carriles.
- **Flechas de ruta** (**Herramientas → Flechas de ruta**): poné las flechas del juego a lo largo de un recorrido, cambialas o
  quitalas.
- Tiles, terreno, entrypoints, recorridos y horarios, estaciones, señales, car parks; deshacer (**Ctrl+Z**) y guardar
  (**Ctrl+S**) en los formatos originales de OMSI 2.

![Editando una spline de calle: gizmo, flechas de carriles y la geometría de la spline en el panel](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Un edificio seleccionado en el editor">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="El panel de recorridos y horarios">
</p>

### Editar un bus en vivo (Herramientas → Editar bus)

Con un bus en el mapa, abrí la pestaña **Bus** y ajustalo mientras anda:

- **Cámaras**: todas las de conductor, pasajero y espejos — posición, pivote, FOV, yaw, pitch. Elegís una y mirás a
  través de ella mientras la cambiás.
- **Bounding box** y **suspensión**: tamaño y centro, masa, centro de gravedad, cada eje (muelles, amortiguadores,
  tamaño de rueda, eje motriz). La caja, las cámaras y las ruedas se dibujan sobre el bus en 3D.
- **Gizmos**: hacé click en una cámara o una luz en 3D (o en la lista) y arrastrá sus flechas X/Y/Z para moverla.
- **Agregar** cámaras de conductor, pasajero y espejos, y **duplicar** luces (la copia va al otro lado).
- **Luces**: todas las luces del modelo, marcadas en 3D y con un botón para probarlas; las movidas y las nuevas se
  escriben en el `model.cfg` (con un `.bak`).
- **Repaint**: cambiá la pintura del bus desde la lista.
- Al salir pregunta si actualizar el `.bus`: primero crea un `.bak`, respeta la codificación y los saltos de línea del
  archivo y solo reescribe los números que cambiaron.

![Modo editar bus sobre el mapa: bounding box, ejes, cámaras y todas las luces del modelo marcadas en 3D](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Modo editar bus: lista de cámaras, bounding box y suspensión">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Mirando por una cámara de conductor mientras se edita">
</p>

### Elegir bus con vista previa

Recorré todos tus buses con una vista previa 3D hecha por openOMSI, con los repaints agrupados como en el juego,
y los articulados con sus dos mitades.

![Elegir bus con vista previa 3D y la lista de repaints](docs/assets/screens/bus-picker.jpg)

### Construir mapas en cooperativo

Varias personas editan **el mismo mapa al mismo tiempo**, cada una en su PC, por red local o por internet (túnel de
Cloudflare automático, sin abrir puertos). Panel lateral → **Sesión** → **Crear sala** → **Invitar** → copiá el
código; tus amigos lo pegan en **Unirse con un código**.

### Creador de splines (hacé tus propias calles)

Una herramienta aparte (**Herramientas → Creador de splines**) para hacer splines de calle `.sli` nuevas, de cero o
a partir de una existente: dibujás el perfil en 2D, ves la calle en 3D mientras la armás, asignás texturas, carriles
y paths, y usás las guías de altura (cordón, vereda) para que el perfil coincida con OMSI. Sigue fluido con cientos
de perfiles y texturas pesadas de 4K (se cargan en segundo plano), y tiene temas oscuro, claro y café.

![Creador de splines: perfil en 2D, vista 3D y lista de perfiles](docs/assets/screens/spline-creator.jpg)

### Google 3D como referencia

Bajá los edificios, árboles y terreno en 3D del lugar real (como Google Earth) y mostralos alineados con el tile,
para calcar calles y edificios reales mientras mapeás. Opacidad y altura ajustables, se borra con un clic; no se
escribe nada en el mapa.

![Edificios de Google 3D sobre Berlin-Spandau, alineados con las splines del mapa](docs/assets/screens/google-3d.jpg)

### Explorador de mapas y unión de mapas

El editor abre directo en el **explorador de mapas**: todos los mapas instalados con su imagen, la cantidad de tiles y si
usan WorldCoordinates. Desde ahí creás un mapa nuevo con la plantilla de OMSI o **unís dos mapas en uno nuevo**
(**Mapas → Unir mapas…**): arrastrás y rotás el segundo sobre una vista de tiles con sus calles y vías, ves la distancia y
los tiles que se pisan, elegís los tiles de unión (automático o con clicks) y ajustás las alturas. Se unen objetos,
splines, terreno, entrypoints, líneas, tours, viajes y paradas; los mapas originales no se tocan.

![El explorador de mapas: todos los mapas instalados, más Crear mapa y Unir mapas](docs/assets/screens/map-browser.jpg)

![Unir mapas: el segundo mapa arrastrado y rotado junto al primero, tiles de unión y alturas](docs/assets/screens/merge-maps.jpg)

### Y más

- **Modo peatón** (**F7**): caminá por el mapa y editá a pie con una mira.
- **Snap con Ctrl+Alt** al mover (G): el objeto o la spline se pega al vértice, borde o cara 3D más cercano.
- **Alinear a la spline de abajo** y **Adaptar a la superficie de abajo** para splines sobre puentes u otras calles.
- **Aerial** (foto aérea) y Google 3D también en mapas clásicos: el editor pregunta dónde está el mapa la primera vez.
- **Empaquetador de mapas**: arma un `.zip` con el mapa y todo lo que usa, opcionalmente sin el contenido original ni
  los DLC de Steam.
- **Creador de splines** con vista 3D, editor de mallas `.o3d`, bake de SLI a `.sco`.
- **DirectX 12, Vulkan u OpenGL**, y un **modo laptop** para PCs de 2 núcleos / 4 GB.
- **Calle mojada**: con lluvia, el asfalto, los adoquines y las veredas se oscurecen y reflejan el cielo, el sol y los
  faroles, y se secan de a poco cuando para.
- **Street View** dentro del editor.
- Cielo, clima, estaciones, niebla y sombras en cascada; **actualizaciones automáticas**.

![El menú Herramientas](docs/assets/screens/tools-menu.jpg)

## Por qué Feditor

| | Feditor OMSI 2 | Editor original de OMSI 2 |
|---|---|---|
| Precio | **Gratis** | Incluido con el juego |
| Manejar un bus mientras editás | **Sí**, simulación openOMSI, cámaras de cabina, espejos | No (solo en el juego) |
| Tráfico IA mientras editás | **Sí**: autos, autos estacionados, buses con horario | No |
| Gráficos | DirectX 12, Vulkan u OpenGL; sombras en cascada, MSAA, SMAA, niebla, cielo y hora del día | DirectX 9 |
| Notebooks de pocos recursos | **Modo laptop**: objetivo de 60 fps en una PC de 2 núcleos / 4 GB | — |
| Rendimiento | Streaming multihilo, objetivo 60 fps con varios tiles a la vista | Un hilo |
| Edición cooperativa | **Sí** (red local o internet) | No |
| Caminar el mapa / editar a pie | Sí | No |
| Empaquetar un mapa con sus dependencias | Sí, sin contenido del juego base / DLC | No |
| Código abierto | Sí (AGPL-3.0) | No |

## Descargar e instalar

1. Bajá `Feditor-<versión>.zip` de **[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**
   (no "Source code").
2. Descomprimilo en una carpeta tuya, por ejemplo `C:\Juegos\Feditor` (evitá `Archivos de programa`).
3. Abrí **`omsi_f4_viewer.exe`**.

No hay que instalar nada más: el zip trae el runtime de Visual C++, shaders, fuentes, el creador de splines y el
empaquetador con su propio Python. Tu instalación de OMSI 2 no se toca hasta que guardes un mapa.

Si Windows SmartScreen dice "Windows protegió su PC", tocá **Más información → Ejecutar de todas formas** (pasa con
cualquier programa nuevo sin un certificado pago).

### Primer uso

1. Elegí la **carpeta de OMSI 2** (la que tiene `Omsi.exe`). Se guarda.
2. Elegí un **mapa** y un **entrypoint**.
3. Elegí **editar** o **solo ver**. Guardá con **Ctrl+S**.
4. El idioma se cambia en **Ajustes → Interfaz**.

Consejo: antes de editar un mapa que te importa, hacé una copia de su carpeta en `OMSI 2\maps`.

## Requisitos del sistema

> [!IMPORTANT]
> **Feditor anda en PCs modestas.** Se diseñó y simuló para una notebook de 2 núcleos con 4 GB de RAM y gráficos
> integrados (AMD A6-9220C / Radeon R5). En PCs así activa solo el **modo laptop**.

| | **Mínimo** (modo laptop) | **Recomendado** | **Ideal** (mapas grandes, manejar, cooperativo) |
|---|---|---|---|
| **Sistema** | Windows 10 de 64 bits | Windows 10 / 11 de 64 bits | Windows 11 de 64 bits |
| **Procesador** | 2 núcleos, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 núcleos (Ryzen 3 / Core i3 de 8.ª gen.) | 6 núcleos o más (Ryzen 5 / Core i5) |
| **RAM** | 4 GB | 8 GB | 16 GB |
| **Placa de video** | Integrada con driver clase DirectX 11 u OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 o mejor |
| **VRAM** | Compartida | 1 GB | 4 GB |
| **Disco** | 350 MB libres + tu OMSI 2 | SSD | SSD |
| **Pantalla** | 1366×768 | 1920×1080 | 1920×1080 o más |
| **Qué esperar** | ~60 fps con 300 m de vista, sin sombras | 60 fps con sombras, 1–2 km de vista | más de 60 fps con todo activado |

- **OMSI 2 instalado** (Steam u otra versión) siempre hace falta: Feditor no incluye archivos de OMSI 2.
- **Backends gráficos** — Feditor elige uno solo y, si falla, pasa al siguiente:
  **DirectX 12** (cualquier placa clase DirectX 11: NVIDIA GTX 400+, AMD HD 7000 / RX, Intel HD 4400+) →
  **Vulkan** (vkd3d-proton, drivers Vulkan 1.1 o más nuevos) → **OpenGL 3.3+** → **WARP** (por software, sin placa).
  Forzá uno con `--gfx d3d12|vulkan|opengl|warp` o con el combo **Gráficos** del launcher.
- **Modo laptop**: se activa con 2 núcleos o menos, o 4,5 GB de RAM o menos (o con `FEDITOR_PERF=laptop`): sin
  sombras, texturas de 256 px, radio de vista de hasta 300 m, el 3D al 75 % de la resolución con la interfaz nítida.
  Si después cambiás algo, queda como lo dejes. Los números del mínimo salen de una simulación (Vega 11 limitada a
  2 núcleos), no de un A6 real: ver [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- Internet solo hace falta para el cooperativo por internet, Google 3D y la búsqueda de actualizaciones.

## Controles

| Acción | Tecla / mouse |
|---|---|
| Girar la cámara | Botón del medio (apretar la rueda) + arrastrar |
| Zoom | Botón derecho + arrastrar arriba / abajo |
| Ir a un punto | Click derecho en el suelo |
| Seleccionar | Click izquierdo |
| Mover un nodo / objeto | **G** o las flechas del gizmo |
| Deshacer / guardar | **Ctrl+Z** / **Ctrl+S** |
| Vistas del bus | **F1** conductor · **F2** pasajero · **F3** exterior · **F4** mapa · **Espacio** cámara estándar |
| Ocultar los paths manejando | **Shift+F3** |
| Modo peatón (ciclo) | **F7** |
| Todos los atajos | **Herramientas → Atajos…** |

## Rendimiento: cómo llegar a 60 fps

Elegí una calidad más baja en **Ajustes → Gráficos**: cambia todo de una vez ([tabla](#una-sola-ventana-de-ajustes)). Para
ajustar más fino, en **Ajustes → Distancia y carga** bajá el **radio de tiles** (1–2 para editar, 3–4 para manejar) y subí
el **tamaño mínimo en pantalla**; en **Ajustes → Gráficos** bajá la **escala de render** y la **distancia de sombras**, y
usá el **límite de texturas 256 px** en placas con poca memoria de video. También ayuda poner menos autos IA
(**Ajustes → Tráfico y bus**).

## Actualizaciones automáticas

Al abrirse, Feditor revisa si hay una versión nueva en GitHub y, si la hay, pide instalarla para seguir (sin internet, o si la instalación falla, se abre igual): la descarga, reemplaza
sus archivos y se vuelve a abrir. Tus ajustes y mapas no se tocan. Para desactivar la consulta:
`FEDITOR_NO_UPDATE_CHECK=1`.

### Contador de usuarios

Desde la 1.41, la primera vez que abrís Feditor con internet, baja de este repositorio un archivo de texto muy chico, una sola vez por usuario de Windows. GitHub muestra cuántas veces se bajó, y así sé cuánta gente lo usa. No se crea ningún identificador ni se mandan datos tuyos, de tu PC o de tus mapas; GitHub ve tu dirección IP, igual que cuando se buscan actualizaciones. Para que no te cuente, poné la variable de entorno `FEDITOR_NO_COUNT=1` antes de abrirlo por primera vez.

## Preguntas frecuentes

**¿Es gratis?** Sí: gratis, sin publicidad, sin cuenta, de código abierto (AGPL-3.0). No hay versión paga.

**¿Necesito OMSI 2?** Sí, Feditor lee tu instalación de OMSI 2. No incluye ni descarga contenido de OMSI.

**¿Los mapas editados siguen andando en OMSI 2?** Sí, Feditor guarda en los formatos originales (`.map`, `.sli`,
`.sco`, `global.cfg`…).

**¿Reemplaza al editor de OMSI 2?** Lo complementa: podés usar los dos sobre el mismo mapa.

**¿Anda en mi notebook vieja?** Probablemente: mirá los [requisitos](#requisitos-del-sistema). El modo laptop
se activa solo en PCs de 2 núcleos / 4 GB.

**¿Linux / Mac?** No oficialmente (solo Windows). En Linux puede andar con Proton/Wine + VKD3D, sin garantías.

**Mi placa no tiene DirectX 12.** Las placas DirectX 11 funcionan. Si DirectX 12 falla, Feditor se reinicia con
Vulkan, después con OpenGL y por último con WARP. Forzá uno con `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX` o un
`gfx_backend.txt` al lado del exe.

**¿Tiene virus?** No. Todo el código está acá y el zip se arma desde él. Algunos antivirus desconfían de programas
nuevos sin firma; podés revisar el zip en [VirusTotal](https://www.virustotal.com/).

## Problemas comunes

| Problema | Solución |
|---|---|
| No abre / se cierra al iniciar | Descomprimí **todo** (no lo abras desde adentro del zip) en una carpeta con permiso de escritura. Mirá `logfile.log` y `crash_report.txt` al lado del exe. |
| Pide la carpeta de OMSI 2 cada vez | La carpeta del editor tiene que permitir escritura (no en `Archivos de programa`). |
| Objetos grises | Su textura todavía se está cargando: esperá unos segundos. |
| Pocos fps | Ver [Rendimiento](#rendimiento-cómo-llegar-a-60-fps) y actualizá los drivers de video. |
| Un amigo no se puede unir | Usá **Online (internet)** si no están en la misma red; los dos tienen que aceptar el permiso de red. |

¿Encontraste un error? Abrí un [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) con el `logfile.log` y,
si hubo, el `crash_report.txt`.

## Compilar desde el código

Necesitás Visual Studio 2022 (o Build Tools) con "Desarrollo de escritorio con C++", [CMake](https://cmake.org/)
3.24+, [vcpkg](https://github.com/microsoft/vcpkg) con `glfw3` e `imgui[glfw-binding,dx12-binding,win32-binding]`
(x64-windows) y [Rust](https://rustup.rs/) (cargo) para openOMSI. Para un zip de release: Python 3 con
`pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\ruta\a\vcpkg
build.bat
```

`build.bat` aplica los cambios de Feditor a openOMSI (`patches/openOMSI-feditor.patch`, ver
[patches/README.md](patches/README.md)); la DLL compilada sin ellos mueve el tráfico IA de otra manera.
El programa queda en `build\Release\omsi_f4_viewer.exe`. Para un release: `build_tools.ps1` y después
`package_release.ps1` (arma `dist\Feditor-<versión>.zip`).

## La historia detrás de Feditor

Soy **Felix**, de **Argentina**.

OMSI me acompañó gran parte de mi vida. En los momentos difíciles, subirme a la cabina y hacer un recorrido de
noche con la lluvia en el parabrisas, frenando en cada parada, era lo que me dejaba despejar la cabeza y respirar.
Para mí nunca fue "solo un juego": fue un lugar al que volver.

Y mientras manejaba, siempre quise lo mismo: **crear mis propios mapas**. Las calles de mi ciudad, las líneas que me
sé de memoria. Pero hacer mapas para OMSI es difícil: el editor oficial es viejo, lento, y no podés probar lo que
construís sin cerrarlo y abrir el juego. Mucha gente con ideas buenísimas abandona antes de terminar su primera
calle.

**Feditor es mi forma de devolverle a OMSI lo que me dio**: una herramienta para que crear mapas sea más fácil, más
rápido y más divertido, para cualquiera — desde quien abre un editor por primera vez hasta los mapeadores
veteranos que ya nos dieron tanto. Si ayuda a una persona más a terminar el mapa que soñó, valió la pena.

## Agradecimientos e inspiración

- **[nEditor](https://neditor.eu/en)** de **mmiki26** — un editor de mapas moderno para OMSI 2 y **mi mayor
  inspiración**. Admiro totalmente el trabajo que hay detrás: demostró que mapear para OMSI podía sentirse moderno
  otra vez. Si buscás editores de mapas para OMSI 2, mirá también nEditor. Feditor es un proyecto independiente,
  sin relación con él.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt y Rüdiger Hülsmann) — por crear OMSI y
  mantenerlo abierto a los mods durante tantos años.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — el simulador libre y abierto para los buses y mapas de OMSI 2.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — un editor de mapas simple y abierto para openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — un editor basado en openMapper, con muchas ideas para las calles de Buenos Aires.
- **La comunidad de Blender y de herramientas**, que hizo posible que miles de personas creen contenido:
  **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, importa y exporta `.o3d`,
  `.sco` y `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)**
  (Road-hog123), el **O3D Model Exporter** de **MichauSto** y **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)**
  (pietr26).
- **Cada mapeador, modder, repintor y tester** de la comunidad de OMSI (OMSI WebDisk, strefa-omsi, el Workshop de
  Steam, la comunidad hispanohablante y muchas más): gracias a ustedes OMSI sigue vivo.

## Apoyar Feditor

Feditor es gratis y va a seguir siendo gratis. Si te ahorra horas de trabajo y querés ayudarme a seguir mejorándolo:

- **Cafecito (Argentina, en pesos):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (desde otros países):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/FeditorOMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [abrir en la app de Binance](https://app.binance.com/uni-qr/Um8uXgfH) o escaneá el primer código
- **USDT, sólo por la red BNB Smart Chain (BEP20):** `0xad7f264961124e760a873b073956458adb279020` (segundo código). Lo que se mande por otra red se puede perder.

<img src="docs/assets/donate-binance.png" width="160" alt="Código QR de Binance"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="Código QR de la dirección USDT BEP20">

Donar es opcional y no desbloquea nada: el editor es el mismo para todos. ¡Gracias!

## Contacto y sugerencias

Ideas, sugerencias, una función que te falta o simplemente para saludar — leo todo:

- **Discord:** [unite al servidor de Feditor](https://discord.gg/9TWQfXzUXG): anuncios, ayuda, sugerencias y tus mapas
- **OMSI WebDisk:** [la página de Feditor](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **Correo:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (también en el editor: **Ayuda → Sugerencias y contacto**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Errores:** abrí un [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) con el `logfile.log` adjunto.

Si Feditor te sirve, una estrella en GitHub ayuda a que más gente de la comunidad de OMSI lo encuentre.

Los coches del tráfico parten de modelos de [Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), modificados para Feditor; la lista completa está en `assets/own_cars/creditos.txt`.

## Licencia

**El nombre, el logo y el crédito** quedan reservados al autor, que además pide que le avises antes de reutilizar el código o su lógica: ver `NOTICE.md` y `AGENTS.md`.

Feditor es **software libre** bajo la **GNU Affero General Public License v3.0** (ver `LICENSE`). Usa openOMSI
(AGPL-3.0) como submódulo; los componentes de terceros y sus licencias están en `NOTICE.md`.

OMSI y OMSI 2 son marcas de MR Software / Aerosoft. Feditor es un proyecto independiente de la comunidad, no afiliado
ni aprobado por ellos.

<div align="center">

Hecho en Argentina por **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))

[Página](https://felixayram.github.io/Feditor-OMSI-2/) · [Descargas](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Problemas](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

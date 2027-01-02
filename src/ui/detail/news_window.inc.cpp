// What is new in this version: cards with a picture and, where there is something to try, a button that opens it and
// guides (include/ui/news_window.hpp). Included by map_editor_imgui_panel.cpp after ask_dialogs.inc.cpp.
// FEDITOR_TEST_NEWS=1 shows it in a test run and writes nothing down.

namespace news {

enum class Try { None, Line, Providers, Languages, Speed, Perf, Lowest, Google3d, NoLog, Tour, Buses, Suspension, Reflections, Trees, Lesson, Zone, Traffic, Convert, Workshop };

struct Card {
    const char* picture; // assets/ui/news/<picture>.jpg or .png
    const char* title;
    const char* text;
    Try what;
};

struct State {
    bool open = false, focus = false;
    bool by_hand = false;
    bool shown = false; // the automatic one, this run
    int page = 0;
    int lang_before = -1;
    // the guide
    Try guide = Try::None;
    int step = 0, before = 0, lost = 0;
    ImVec2 bubble{320.f, 120.f};
    // the guided tour (tutorial.inc.cpp)
    bool tour_open = false, tour_focus = false;
    int lesson = -1, entered = -1; // the step whose opening was done
    int tried = 0;                 // cards tried, a bit for each Try
};
inline State g;

inline std::vector<Card> cards() {
    using i18n::tr_lit;
    std::vector<Card> c = {
        {"workshop", tr_lit("Workshop: buses y mapas de otros"),
         tr_lit("Bajá buses, generá en tu PC las líneas que compartieron otros y publicá la tuya. Está en la barra de arriba, en Workshop."), Try::Workshop},
        {"android", tr_lit("Feditor para Android"),
         tr_lit("Abrí, editá, creá y manejá mapas en el celular, con los archivos de OMSI 2 que le copies."), Try::None},
        {"bridge", tr_lit("Mejores calles y cruces"),
         tr_lit("Los carriles se unen, los cordones van más parejos y hay muchos menos muros cruzando los carriles. Sumá una línea a un mapa ya hecho."), Try::None},
        {"people", tr_lit("Calles con vida"),
         tr_lit("Pájaros, perros, hojas y basura, y mucha menos gente flotando en el aire."), Try::None},
        {"levels", tr_lit("Hong Kong en 3D"),
         tr_lit("Los edificios reales de Open3Dhk en los mapas generados, aporte de KF8311."), Try::None},
        {"story_street", tr_lit("Tu historia, desde la vereda"),
         tr_lit("Conducir te deja a pie en el mapa, con el celular para pedir trabajo, vehículos y viajes. Elegís dónde aparecer y qué persona sos."), Try::None},
        {"story_house", tr_lit("Casas en las que se entra"),
         tr_lit("En la historia, comprá una casa al contado o en cuotas, abrí la puerta, cociná, dormí y pintá los cuartos. También la podés vender o alquilar a otros."), Try::None},
        {"story_ride", tr_lit("Que te lleven, o tomá el colectivo"),
         tr_lit("Pedí un auto o una moto desde el celular, pará un taxi en la calle, o mirá qué línea te deja cerca, dónde para y cuánto hay que caminar."), Try::None},
        {"bays", tr_lit("Dársenas en las paradas"),
         tr_lit("Feditor mira la foto de cada parada y sugiere dónde hay una dársena. En la vista previa la aceptás o marcás otra con un clic, y la calle se ensancha ahí."), Try::Line},
        {"proton", tr_lit("Convertí buses y mapas entre Proton y OMSI"),
         tr_lit("Elegís un bus o un mapa, de qué juego es y a cuál va, en los dos sentidos. En los buses, antes te dice qué pasa y qué se pierde. Está en la pantalla de mapas y en el menú Mapas. El trabajo sigue siendo de su autor."), Try::Convert},
        {"tram", tr_lit("Subtes, estaciones y comercios"),
         tr_lit("Los mapas nuevos traen túneles de subte con sus estaciones y trenes, andenes con techo y cartel, y vidrieras, toldos y kioscos donde los marca OpenStreetMap."), Try::None},
        {"assistant", tr_lit("Pedí cambios con palabras"),
         tr_lit("Escribí «poné árboles a los dos lados de esta calle», mirá el cambio en el mapa y aplicalo. Anda sin internet. Si querés, también podés conectar una IA: viene apagado. Está en Herramientas."), Try::None},
        {"traffic_life", tr_lit("Pack de vehículos, con subte y tren"),
         tr_lit("Es opcional: 37 vehículos sin marcas, más un subte, un tren, un trolebús y un trambús. Al instalarlo, Feditor los copia a la carpeta de tu OMSI 2, sin reemplazar nada tuyo."), Try::None},
        {"rain_glass", tr_lit("Lluvia, nieve y vidrios empañados"),
         tr_lit("Las gotas corren por los vidrios del bus, el limpiaparabrisas las saca y los vidrios se empañan por dentro. También hay nieve."), Try::None},
        {"spline_creator", tr_lit("Creador de splines, más cómodo"),
         tr_lit("Modelá una calle o una vía mirando el resultado, moviéndote con WASD y con deshacer y rehacer. Está en Herramientas."), Try::None},
        {"drive_line", tr_lit("Botón Conducir"),
         tr_lit("Dejá de editar y jugá: a pie, en coche, con un trabajo o en una línea. Escape abre la pausa."), Try::None},
        {"navigator", tr_lit("Celular nuevo"),
         tr_lit("Con pantalla de inicio, aplicaciones, modo claro y oscuro, y sonidos propios. Se abre con Ctrl+T."), Try::None},
        {"merge", tr_lit("Tus textos se conservan al guardar"),
         tr_lit("Los objetos con muchos textos, los carteles adosados y los árboles ya no pierden sus datos al guardar el mapa."), Try::None},
        {"tram", tr_lit("Manejá un tren por su vía"),
         tr_lit("Pegá el link de un ramal de OpenStreetMap y Feditor hace el mapa con sus vías, estaciones y horarios. Los trenes que tengas instalados se eligen como un bus y siguen los rieles."), Try::None},
        {"own_line", tr_lit("Micros de larga distancia"),
         tr_lit("En Armá tu línea, dos puntos pueden estar a cientos de kilómetros: Feditor busca la ruta entre ellos. El mapa se genera por etapas."), Try::Line},
        {"bridge", tr_lit("Puentes y túneles de verdad"),
         tr_lit("En los mapas nuevos, las autopistas y los puentes suben con sus rampas y los túneles pasan por debajo del suelo, sin cruzarse con las calles de otro nivel."), Try::None},
        {"levels", tr_lit("Edificios de todo el mundo"),
         tr_lit("Donde faltaban casas o alturas, los mapas nuevos las toman del atlas mundial de edificios de la Universidad Técnica de Múnich."), Try::None},
        {"tower", tr_lit("Objetos con tus fotos"),
         tr_lit("Hacé un edificio o un cartel con tus propias fotos y sus medidas. Está en Herramientas, en Crear un objeto con tus fotos."), Try::None},
        {"italy", tr_lit("Cruces más limpios y más árboles"),
         tr_lit("Las calles de tierra ya no llevan sendas ni veredas inventadas, los cruces chicos no se funden en una mancha de asfalto y los jardines tienen sus árboles."), Try::None},
        {"drive_line", tr_lit("Volante listo desde el principio"),
         tr_lit("Si tenés un volante configurado, manejás con él sin activarlo, y la palanca de cambios ya no mueve el mouse. El bus sale justo en la parada."), Try::None},
        {"proton", tr_lit("Mapas para Proton Bus"),
         tr_lit("Exportá un mapa a Proton Bus con sus líneas, paradas, gente y minimapa, o traé un mapa de Proton a OMSI. Está en el menú, en Exportar a Proton Bus."), Try::None},
        {"levels", tr_lit("Alturas y edificios medidos"),
         tr_lit("Donde el país publica sus mediciones, los mapas nuevos usan su relieve y la altura real de cada edificio. Hong Kong, Reino Unido, Alemania, Países Bajos, Francia, Japón y más."), Try::None},
        {"tower", tr_lit("Edificios con sus fachadas reales"),
         tr_lit("En Japón se bajan solos con sus texturas fotografiadas; de otros países, dejá el archivo CityGML en su carpeta. Buenos Aires y São Paulo ahora usan la altura medida de cada edificio."), Try::None},
        {"own_line", tr_lit("Líneas de otros años"),
         tr_lit("Buscá una línea como era en 2014, o en 2007 si alguien la guardó. Está en Más opciones, al elegir la línea."), Try::Line},
        {"merge", tr_lit("Unir mapas y calles, más claro"),
         tr_lit("Unir dos mapas ya no se confunde si se llaman igual. Las calles nuevas siguen el terreno, la vista acompaña al relieve que bajás y buscar texturas es más ordenado."), Try::None},
        {"bridge", tr_lit("Puentes, estaciones y fondos"),
         tr_lit("Los mapas nuevos traen puentes colgantes, atirantados, de arco y de hierro, andenes, campanarios y monumentos donde los marca OpenStreetMap, y el paisaje sigue más allá del borde del mapa. Vos elegís cuánto: nada, normal o mucho."), Try::None},
        {"tram", tr_lit("Trenes y tranvías en tus mapas"),
         tr_lit("Elegí uno de los trenes o tranvías que tenés instalados y va a andar todo el día por las vías del mapa. Además, más líneas del Reino Unido y casas inglesas nuevas."), Try::None},
        {"tower", tr_lit("Tus objetos, y nada se pierde"),
         tr_lit("Elegí con qué objetos se arma cada mapa, encontrá los depósitos de la ciudad y, si el editor se cierra de golpe, recuperá los cambios al volver a abrirlo."), Try::None},
        {"italy", tr_lit("Sendas elevadas, paradas y campings"),
         tr_lit("Los mapas nuevos traen lomas y sendas con relieve, paradas italianas con «BUS» pintado y campings con carpas y casas rodantes."), Try::None},
        {"people", tr_lit("Gente que sube y baja de los autos"),
         tr_lit("El que estaciona baja y se va caminando. Otro llega desde la vereda, sube a un auto estacionado y sale manejando."), Try::None},
        {"drive_line", tr_lit("Salida y vuelta al depósito"),
         tr_lit("En los mapas nuevos, el turno sale del depósito, va vacío hasta la terminal y vuelve al terminar."), Try::None},
        {"make_room", tr_lit("Se ceden el paso"),
         tr_lit("Si dos quedan de frente, uno se mete en un hueco o retrocede hasta que pase el otro. También las motos y las bicis."), Try::None},
        {"drive_line", tr_lit("Manejá una línea"),
         tr_lit("En «Elegir línea…» elegís línea, recorrido y viaje del mapa. El bus va a la primera parada y su cartel muestra la línea y el destino."), Try::None},
        {"navigator", tr_lit("Navegador en pantalla"),
         tr_lit("Te marca el recorrido, dónde doblar, el límite de la calle, la parada que sigue y si vas a horario. Queda aunque ocultes la interfaz."), Try::None},
        {"people", tr_lit("Gente que sube y baja"),
         tr_lit("Esperan en las paradas, suben si el bus va para su lado, se sientan y bajan en la suya. También en los buses del tráfico."), Try::None},
        {"make_room", tr_lit("El tráfico te hace lugar"),
         tr_lit("Pasan por el hueco si pisás su carril. Con dos bocinazos retroceden, o se corren al costado si tenés el intermitente."), Try::None},
        {"controllers", tr_lit("Volantes, joysticks y mandos"),
         tr_lit("Para manejar y para editar, con fuerza en el volante. Se ajustan en Ajustes > Controles."), Try::None},
        {"twin_tyres", tr_lit("Gomas dobles y cordones"),
         tr_lit("Las ruedas dobles de atrás se detectan mejor y el bus sube cordones despacio, sin envión."), Try::None},
        {"beaches", tr_lit("Playas, plazas y bosques"),
         tr_lit("Los mapas generados llevan arena con carpas y sombrillas, plazas con más pasto y árboles, y bosques con su suelo de hojas. Hay que generar el mapa de nuevo."), Try::None},
        {"more_fps", tr_lit("Más FPS, a tu gusto"),
         tr_lit("En Ajustes > Gráficos, FSR agranda una imagen más chica y Mantener FPS baja la escala sola cuando hace falta. También hay un límite de FPS."), Try::Speed},
        {"screen_mode", tr_lit("Elegí la resolución"),
         tr_lit("En Ajustes elegís ventana, pantalla completa sin bordes o una resolución propia, en el monitor que quieras."), Try::None},
        {"own_line", tr_lit("Armá tu línea"),
         tr_lit("¿Tu línea no está publicada? Tocá su recorrido y sus paradas en el mapa, y Feditor hace el resto."), Try::Line},
        {"levels", tr_lit("Puentes, túneles y cuestas"),
         tr_lit("Las calles generadas suben y bajan más parejas, pasan por debajo de las vías y sus carriles se cortan mucho menos. Hay que generar el mapa de nuevo."), Try::None},
        {"undo_all", tr_lit("Deshacer y rehacer, a prueba"),
         tr_lit("Probamos crear, mover, borrar, pegar, pintar y esculpir con muchísimos deshacer y rehacer, y corregimos lo que fallaba."), Try::None},
        {"several_objects", tr_lit("Varios objetos a la vez"),
         tr_lit("Con + Agregar marcás varios juntos, también entre los que usa otro de tus mapas."), Try::None},
        {"start_maps", tr_lit("Abre siempre con tus mapas"),
         tr_lit("La ventana vieja del comienzo ya no está: Feditor abre con las fotos de tus mapas, y ahí también cambiás la carpeta de OMSI 2."), Try::None},
        {"fewer_stutters", tr_lit("Menos tirones"),
         tr_lit("El mapa, los autos estacionados y los horarios se preparan aparte y entran de a poco, sin frenar la imagen."), Try::None},
        {"overtaking", tr_lit("Adelantan mirando"),
         tr_lit("Los autos pasan cuando ven lugar, vuelven a tiempo y van más despacio cuando queda poco espacio."), Try::Traffic},
        {"make_way", tr_lit("Te hacen lugar al doblar"),
         tr_lit("Si un auto estorba el giro de tu bus, avanza o retrocede. Dos bocinazos cortos lo apuran."), Try::None},
        {"two_wheels", tr_lit("Motos, bicis y monopatines"),
         tr_lit("Rehechos, con más ropa, caras y cascos, y luces que funcionan. Vos elegís cuántos hay."), Try::Traffic},
        {"tyres", tr_lit("Cubiertas y suspensión de un bus real"),
         tr_lit("La goma se aplasta según la presión, los golpes se sienten menos y los cables que cruzan la calle ya no levantan el bus."), Try::None},
        {"arrows_editor", tr_lit("Flechas de ruta desde el editor"),
         tr_lit("En Herramientas > Flechas de ruta las ponés para un recorrido entero o de a una, y las cambiás o las quitás."), Try::None},
        {"bus_preview", tr_lit("Buses articulados enteros"),
         tr_lit("La vista previa muestra las dos mitades, gira más fluida y dice cuánto falta para cargar."), Try::Buses},
        {"parking", tr_lit("Estacionan como la gente"),
         tr_lit("De frente si hay lugar, marcha atrás si el hueco es justo."), Try::Traffic},
        {"cars_everywhere", tr_lit("Autos en más mapas"),
         tr_lit("Los mapas que no dicen qué autos usan ya no quedan vacíos: Feditor toma los de su grupo por defecto."), Try::None},
        {"undo_tiles", tr_lit("Deshacer sin perder partes del mapa"),
         tr_lit("Ctrl+Z ya no borra lo que se cargó después de ese paso."), Try::None},
        {"fronts", tr_lit("Mejores fachadas"),
         tr_lit("Los pisos italianos ya no salen estirados y los edificios altos se repiten menos. Hay que generar el mapa de nuevo."), Try::None},
        {"zone", tr_lit("Zona real"),
         tr_lit("En Terreno > Zona real marcás un lugar y Feditor lo llena con lo que hay ahí: agua con el terreno hundido, muelles, árboles, plazas, vías y sendas."), Try::Zone},
        {"crossings", tr_lit("Cruces según su foto"),
         tr_lit("Al generar un mapa, cada cruce se lee de la foto aérea y de OpenStreetMap. Las veredas bajan en pendiente hasta el terreno, sin paredes."), Try::None},
        {"houses", tr_lit("Casas donde están de verdad"),
         tr_lit("Con sus contornos y alturas reales, y con frentes de cada ciudad: Buenos Aires por barrio, Londres, París, Italia, Alemania y más."), Try::None},
        {"arrows", tr_lit("Flechas de ruta como en Grundorf"),
         tr_lit("Los mapas hechos desde una línea traen las flechas del juego en cada giro, con el destino. En OMSI 2 se ven con las flechas de ruta activadas."), Try::None},
        {"streets", tr_lit("Cruces a mano, más rápido"),
         tr_lit("Arrimá una calle a otra y el cruce se hace solo. También hay dársenas, carriles de giro, canteros, bifurcaciones, lomos de burro y pasos a nivel."), Try::None},
        {"traffic_life", tr_lit("Tráfico con más vida"),
         tr_lit("Los autos estacionan y se van, las motos y las bicis pasan entre carriles, y todos dejan pasar a las ambulancias. Vos elegís cuánto de cada cosa."), Try::Traffic},
        {"wheels", tr_lit("Ruedas con volumen"),
         tr_lit("El bus apoya la cubierta entera y no solo un punto. Ajustás radio, ancho, presión y suspensión de cada rueda."), Try::None},
        {"monitors", tr_lit("Dos monitores"),
         tr_lit("En Vista > Monitores llevás los paneles o una segunda vista 3D a otra pantalla. Con un solo monitor, la segunda vista es una ventana."), Try::None},
        {"loading", tr_lit("Sin mapa vacío al cargar"),
         tr_lit("El editor aparece cuando sus calles y objetos ya están puestos. Mientras tanto, la tarjeta de carga los va contando."), Try::None},
        {"snap", tr_lit("Enganchar sin que se dé vuelta"),
         tr_lit("Al mover una calle o un objeto con Ctrl, se engancha en el sentido que ya tenía. Con Tab elegís otra posición."), Try::None},
        {"tutorial", tr_lit("Tutorial guiado"),
         tr_lit("Lecciones cortas que te muestran en pantalla dónde tocar: moverte, objetos, calles, cruces, terreno, tráfico, horarios y manejar. Se repiten cuando quieras desde Ayuda."), Try::Tour},
        {"buses", tr_lit("Varios buses a la vez"),
         tr_lit("El botón Buses, arriba, agrega buses al mapa. Elegís cuál manejar, los movés con el mouse y los quitás. No se guardan en el mapa."), Try::Buses},
        {"suspension", tr_lit("Suspensión con tope"),
         tr_lit("Las ruedas ya no atraviesan la carrocería: al llegar al tope, el bus sube. Podés elegir el recorrido y ver las ruedas en 3D."), Try::Suspension},
        {"reflections", tr_lit("Reflejos en tiempo real"),
         tr_lit("Los vidrios y la pintura reflejan lo que tienen alrededor. Se ajustan la resolución y cada cuántos cuadros se actualizan."), Try::Reflections},
        {"trees", tr_lit("Árboles más tupidos"), tr_lit("Los árboles cercanos ya no son láminas: tienen tronco redondo y hojas en todo el volumen de la copa."), Try::Trees},
        {"traffic", tr_lit("Calles con más tráfico"),
         tr_lit("Los autos ya no desaparecen en las esquinas de los mapas que no tienen caminos dentro del cruce: el editor los une."), Try::None},
        {"hof", tr_lit("Archivo .hof automático"),
         tr_lit("Los mapas hechos desde una línea ya traen su .hof con destinos y paradas. Para otros mapas, está en la ventana Buses."), Try::Buses},
        {"line_map", tr_lit("Mapa desde una línea, más fácil"),
         tr_lit("Elegí el país y buscá tu línea por número o por nombre, sin escribir la ciudad. Recorridos, paradas y horarios salen de los datos de cada empresa (GTFS)."), Try::Line},
        {"languages", tr_lit("Once idiomas nuevos"),
         tr_lit("Se cambia al instante y podés volver al anterior. También están en Ajustes > Interfaz."), Try::Languages},
        {"speed_test", tr_lit("Prueba de velocidad"),
         tr_lit("Recorre tu mapa unos 25 segundos, mide los FPS y te dice qué calidad anda bien en tu PC. No cambia nada hasta que lo aceptes."), Try::Speed},
        {"perf_panel", tr_lit("Panel de rendimiento"),
         tr_lit("FPS, tiempos de CPU y GPU y memoria sobre la vista 3D, completo o chico."), Try::Perf},
        {"lowest_quality", tr_lit("Calidad Mínima, para notebooks"),
         tr_lit("Para PCs con poca placa de video: menos detalle y menos distancia, a cambio de más FPS."), Try::Lowest},
        {"undo_selection", tr_lit("Deshacer sin perder la selección"),
         tr_lit("Al deshacer o rehacer, lo que tenías seleccionado sigue seleccionado y podés seguir trabajando con eso."), Try::None},
        {"google3d_export", tr_lit("Exportar el 3D de Google"),
         tr_lit("Guarda como malla .obj los edificios que bajaste, para abrirlos en Blender. Solo para uso personal y educativo: no los publiques en tus mapas."), Try::Google3d},
        {"no_log", tr_lit("Usar el editor sin registro"),
         tr_lit("Si querés, el editor no escribe ningún log en el disco. Volvé a prenderlo antes de reportar un error."), Try::NoLog},
    };
    // Windows is in one of the new languages and the editor was not: that card first
    static const bool s_first = i18n::lang_from_windows() >= static_cast<int>(i18n::Lang::It) &&
                                i18n::lang_from_windows() != static_cast<int>(i18n::language());
    if (s_first)
        if (const auto it = std::find_if(c.begin(), c.end(), [](const Card& q) { return q.what == Try::Languages; }); it != c.end())
            std::rotate(c.begin(), it, it + 1);
    return c;
}

// --- the guide -------------------------------------------------------------------------------------------------

struct Step {
    const char* mark;   // guide_mark() of the control; without it (or while it is not drawn) the window is framed
    const char* window; // "" = none
    const char* text;
    bool (*done)(const MapEditorImGuiArgs&); // goes on by itself, null = with the button
    void (*enter)(const MapEditorImGuiArgs&) = nullptr; // opens what it talks about
};

inline std::vector<Step> steps(Try what) {
    using i18n::tr_lit;
    switch (what) {
    case Try::Line:
        return {{"route_search", "###feditor_route",
                 tr_lit("Elegí el país. En el paso siguiente escribí el número, por ejemplo 118, marcá la tuya en la lista y seguí los pasos."), nullptr}};
    case Try::Providers:
        return {{"tile_photo", "###Editor OMSI",
                 tr_lit("En esta pestaña está la fuente de la foto aérea, y más abajo la de las alturas. Elegilas de la lista y bajalas con su botón."), nullptr}};
    case Try::Speed:
        return {{"speed_test", "###feditor_settings", tr_lit("Tocá acá y esperá unos 25 segundos. Al final elegís si usar la calidad recomendada."),
                 [](const MapEditorImGuiArgs&) { return g_speed_test.request || g_speed_test.running; }}};
    case Try::Perf:
        return {{"perf_button", "", tr_lit("Tocá los FPS para abrir el panel."),
                 [](const MapEditorImGuiArgs& a) { return a.panel->imgui_state().gfx.perf_panel != g.before; }},
                {"perf_button", "", tr_lit("Cada clic cambia entre completo, chico y apagado. También con Ctrl+Shift+O."), nullptr}};
    case Try::Lowest:
        return {{"quality_lowest", "###feditor_settings", tr_lit("Esta es la más liviana. Tocala y mirá los FPS."),
                 [](const MapEditorImGuiArgs& a) { return g.before != 0 && current_quality_preset(a) == 0; }},
                {"quality_auto", "###feditor_settings", tr_lit("Y este botón elige la que le conviene a tu PC."), nullptr}};
    case Try::Google3d:
        return {{"g3_get", "###feditor_g3d", tr_lit("Primero bajá los edificios del tile donde estás."), nullptr},
                {"g3_export", "###feditor_g3d", tr_lit("Cuando terminen de bajar, este botón los guarda como .obj en la carpeta que elijas."), nullptr}};
    case Try::Buses:
        return {{"menu_buses", "", tr_lit("Este botón abre y cierra la ventana de buses."), nullptr},
                {"", "###buses_window", tr_lit("Agregá uno o más. Con Mover lo llevás con el mouse: la rueda lo gira y un clic lo deja."), nullptr}};
    case Try::Suspension:
        return {{"susp_limit", "###feditor_settings", tr_lit("Elegí cuánto se puede hundir la suspensión. Con las ruedas en 3D se ve el tope mientras manejás."), nullptr}};
    case Try::Reflections:
        return {{"live_reflections", "###feditor_settings", tr_lit("Activalos acá. Debajo se ajustan la intensidad, la resolución y cada cuántos cuadros se actualizan."), nullptr}};
    case Try::Zone:
        return {{"", "###Editor OMSI", tr_lit("Abrí Zona real en estas pestañas de Terreno. Marcá el contorno en el mapa, elegí qué querés traer y generalo."), nullptr}};
    case Try::Traffic:
        return {{"", "###feditor_settings", tr_lit("En Comportamiento del tráfico elegís cuántos autos estacionan, cuántas motos y bicis hay y cada cuánto pasa una emergencia."), nullptr}};
    case Try::Trees: return {{"dense_trees", "###feditor_settings", tr_lit("Probá los tres niveles y mirá los árboles."), nullptr}};
    case Try::NoLog: return {{"no_log", "###feditor_settings", tr_lit("Marcá esta casilla y el editor deja de escribir el registro."), nullptr}};
    default: return {};
    }
}

inline void stop_guide() {
    g.guide = Try::None;
    g_guide_target = {};
}

#include "tutorial.inc.cpp"

inline void start_guide(const MapEditorImGuiArgs& args, Try what) {
    auto& st = args.panel->imgui_state();
    stop_guide();
    g.guide = what;
    g.step = g.lost = 0;
    g.open = false;
    switch (what) {
    case Try::Line: map_hub::open_route_import(); break;
    case Try::Providers: args.panel->queue_imgui_tool_tab(static_cast<int>(EditorTool::Tile)); break;
    case Try::Perf: g.before = st.gfx.perf_panel; break;
    case Try::Speed:
    case Try::Lowest:
        g.before = current_quality_preset(args);
        st.options_editor_open = true;
        g_settings_page_request = 0;
        break;
    case Try::Google3d: st.google3d_open = true; break;
    case Try::Tour:
        g.tried |= 1 << static_cast<int>(what);
        open_tour();
        break;
    case Try::Convert: map_hub::open_convert_window(true); break;
    case Try::Workshop: map_hub::open_workshop_window(true); break;
    case Try::Buses: st.buses_window = true; break;
    case Try::Zone: args.panel->queue_imgui_tool_tab(static_cast<int>(EditorTool::Terrain)); break;
    case Try::Suspension:
    case Try::Traffic:
        st.options_editor_open = true;
        g_settings_page_request = 5;
        break;
    case Try::Reflections:
    case Try::Trees:
        st.options_editor_open = true;
        g_settings_page_request = 0;
        break;
    case Try::NoLog:
        st.options_editor_open = true;
        g_settings_page_request = 3;
        break;
    default: break;
    }
}

inline void draw_guide(const MapEditorImGuiArgs& args) {
    const bool lesson = g.guide == Try::Lesson;
    std::vector<Step> all;
    std::string lesson_title;
    int lesson_next = -1; // the one after it
    if (lesson) {
        const auto ls = lessons();
        for (std::size_t i = 0; i < ls.size(); ++i)
            if (ls[i].id == g.lesson) {
                all = ls[i].steps;
                lesson_title = ls[i].title;
                if (i + 1 < ls.size()) lesson_next = ls[i + 1].id;
            }
    } else {
        all = steps(g.guide);
    }
    // it is over: back to where it was started from, to go on with the next thing
    const auto finish = [&](bool whole) {
        const Try what = g.guide;
        const int id = g.lesson;
        stop_guide();
        if (what == Try::Lesson) {
            if (whole) {
                args.panel->imgui_state().gfx.tutorial_done |= 1 << id;
                settings_changed(*args.panel);
            }
            g.tour_open = g.tour_focus = true;
            return;
        }
        g.tried |= 1 << static_cast<int>(what);
        if (whole && g.page + 1 < static_cast<int>(cards().size())) ++g.page;
        g.open = g.focus = g.by_hand = true;
    };
    if (g.step >= static_cast<int>(all.size())) return finish(false);
    const Step& s = all[static_cast<std::size_t>(g.step)];
    if (lesson && g.entered != g.step) {
        g.entered = g.step;
        if (s.enter) s.enter(args);
    }
    const auto next = [&] {
        g_guide_target = {};
        g.lost = 0;
        if (++g.step >= static_cast<int>(all.size())) finish(true);
    };
    if (s.done && s.done(args)) return next();

    auto& t = g_guide_target;
    if (std::strcmp(t.wants, s.mark) != 0) {
        t = {};
        t.wants = s.mark;
    }
    const bool marked = *s.mark && ImGui::GetFrameCount() - t.frame <= 1;
    const bool free_step = !*s.mark && !*s.window; // about the map itself: the bubble over the view, nothing framed
    ImVec2 a, b;
    bool frame = true;
    if (marked) {
        a = t.a, b = t.b;
        frame = t.visible;
    } else if (free_step) {
        const ImGuiViewport* mv = ImGui::GetMainViewport();
        a = b = ImVec2(mv->Pos.x + mv->Size.x * 0.5f - g.bubble.x * 0.5f - 12.f, mv->Pos.y + 110.f - ImGui::GetFontSize() * 3.f);
        frame = false;
    } else {
        ImGuiWindow* w = *s.window ? ImGui::FindWindowByName(s.window) : nullptr;
        if (!w || !(w->Active || w->WasActive) || w->Hidden) {
            if (++g.lost <= 90) return;
            if (!lesson) return finish(true); // (its window was closed: tried enough, on to the next card)
            const ImGuiViewport* mv = ImGui::GetMainViewport(); // (a lesson goes on without it)
            a = b = ImVec2(mv->Pos.x + mv->Size.x * 0.5f - g.bubble.x * 0.5f - 12.f, mv->Pos.y + 80.f);
            frame = false;
            w = nullptr;
        }
        if (w) {
            a = w->Pos, b = ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y);
            g.lost = 0;
        }
    }
    if (marked || free_step) g.lost = 0;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize(), gap = 12.f;
    if (frame) {
        const float k = 0.65f + 0.35f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.f), out = marked ? 4.f : 0.f;
        ImGui::GetForegroundDrawList()->AddRect(ImVec2(a.x - out, a.y - out), ImVec2(b.x + out, b.y + out),
                                                ImGui::GetColorU32(theme::rgb(theme::accent, k)), 8.f, 0, 3.f);
    }
    // beside a window, under (or over) a control
    ImVec2 p;
    if (marked) {
        p = ImVec2(a.x, b.y + gap);
        if (p.y + g.bubble.y > vp->Pos.y + vp->Size.y - 8.f) p.y = a.y - gap - g.bubble.y;
    } else {
        p = ImVec2(b.x + gap, a.y + fs * 3.f);
        if (p.x + g.bubble.x > vp->Pos.x + vp->Size.x - 8.f) p.x = a.x - gap - g.bubble.x;
        if (p.x < vp->Pos.x) p = ImVec2(b.x - g.bubble.x - gap, b.y - g.bubble.y - fs * 4.f); // (no room: inside, over its foot)
    }
    p.x = (std::max)(vp->Pos.x + 8.f, (std::min)(p.x, vp->Pos.x + vp->Size.x - g.bubble.x - 8.f));
    p.y = (std::max)(vp->Pos.y + 8.f, (std::min)(p.y, vp->Pos.y + vp->Size.y - g.bubble.y - 8.f));
    ImGui::SetNextWindowPos(p, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(fs * 22.f, 0.f), ImVec2(fs * 22.f, vp->Size.y));
    ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(theme::accent));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    const bool vis = ImGui::Begin("##feditor_news_guide", nullptr,
                                  ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    bool go_on = false, close = false, back = false, step_back = false, follow = false;
    if (vis) {
        if (ImGui::GetCurrentContext()->OpenPopupStack.Size == 0) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        if (lesson) ImGui::TextUnformatted(lesson_title.c_str());
        if (all.size() > 1) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
            ImGui::Text(i18n::tr_lit("Paso %d de %d"), g.step + 1, static_cast<int>(all.size()));
            ImGui::PopStyleColor();
        }
        ImGui::TextWrapped("%s", s.text);
        ImGui::Spacing();
        const bool last = g.step + 1 == static_cast<int>(all.size());
        if (lesson && g.step > 0) {
            if (ImGui::Button(i18n::tr_lit("Anterior##news"))) step_back = true;
            ImGui::SameLine();
        }
        go_on = primary_button(last ? i18n::tr_lit("Listo##news") : i18n::tr_lit("Siguiente##news"));
        if (lesson && last && lesson_next >= 0) {
            ImGui::SameLine();
            follow = ImGui::Button(i18n::tr_lit("Siguiente lección"));
        }
        if (!lesson) {
            ImGui::SameLine();
            back = ImGui::Button(i18n::tr_lit("Volver a Novedades"));
        }
        ImGui::SameLine();
        close = ImGui::Button(i18n::tr_lit("Cerrar##news"));
        g.bubble = ImGui::GetWindowSize();
    }
    ImGui::End();
    if (back) {
        g.tried |= 1 << static_cast<int>(g.guide);
        stop_guide();
        g.open = g.focus = g.by_hand = true;
    } else if (step_back) {
        g_guide_target = {};
        --g.step;
    } else if (follow) {
        finish(true);
        start_lesson(args, lesson_next);
    } else if (close) stop_guide();
    else if (go_on) next();
}

// --- the window ------------------------------------------------------------------------------------------------

// The card's picture, empty when it was not shipped.
inline const std::filesystem::path& picture_file(const char* name) {
    static std::map<std::string, std::filesystem::path> s_found;
    if (const auto it = s_found.find(name); it != s_found.end()) return it->second;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto dir = std::filesystem::path(exe).parent_path() / L"assets" / L"ui" / L"news";
    std::filesystem::path f;
    for (const char* ext : {".jpg", ".png"}) {
        std::error_code ec;
        if (const auto p = dir / (std::string(name) + ext); f.empty() && std::filesystem::is_regular_file(p, ec)) f = p;
    }
    return s_found.emplace(name, f).first->second;
}

inline void draw_picture(const char* name, const ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    ImGui::Dummy(size);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(theme::rgb(theme::mantle)), 10.f);
    if (const auto& file = picture_file(name); !file.empty()) {
        const auto pv = texture_preview(file, 640);
        if (pv.id != 0) {
            dl->AddImageRounded(static_cast<ImTextureID>(pv.id), a, b, ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), IM_COL32_WHITE, 10.f);
            return;
        }
        if (!pv.failed) return; // (being read)
    }
    // no picture: a line with its stops
    const auto at = [&](float x, float y) { return ImVec2(a.x + size.x * x, a.y + size.y * y); };
    const ImU32 road = ImGui::GetColorU32(theme::rgb(theme::surface_hi)), line = ImGui::GetColorU32(theme::rgb(theme::accent, 0.7f)),
                hole = ImGui::GetColorU32(theme::rgb(theme::mantle));
    dl->PushClipRect(a, b, true);
    for (const float w : {26.f, 4.f})
        dl->AddBezierCubic(at(0.f, 0.72f), at(0.35f, 0.85f), at(0.55f, 0.15f), at(1.f, 0.3f), w > 10.f ? road : line, w, 48);
    for (const float k : {0.15f, 0.4f, 0.62f, 0.87f}) {
        const ImVec2 q = ImBezierCubicCalc(at(0.f, 0.72f), at(0.35f, 0.85f), at(0.55f, 0.15f), at(1.f, 0.3f), k);
        dl->AddCircleFilled(q, 9.f, line, 24);
        dl->AddCircleFilled(q, 4.5f, hole, 20);
    }
    dl->PopClipRect();
}

// One button for each new language, "change to it" in itself; the one of Windows first.
inline void language_buttons(const MapEditorImGuiArgs& args) {
    struct New {
        int l;
        const char* own;
    };
    static const std::vector<New> s_new = [] {
        using i18n::Lang;
        std::vector<New> v = {{static_cast<int>(Lang::Cs), "Přepnout na češtinu"},     {static_cast<int>(Lang::It), "Passa all'italiano"},
                              {static_cast<int>(Lang::Lb), "Op Lëtzebuergesch wiesselen"}, {static_cast<int>(Lang::Hu), "Váltás magyarra"},
                              {static_cast<int>(Lang::Nl), "Overschakelen naar Nederlands"}, {static_cast<int>(Lang::Pl), "Zmień na polski"},
                              {static_cast<int>(Lang::Ro), "Schimbă în română"},       {static_cast<int>(Lang::Tr), "Türkçeye geç"},
                              {static_cast<int>(Lang::Uk), "Перейти на українську"},   {static_cast<int>(Lang::Ja), "日本語に切り替える"},
                              {static_cast<int>(Lang::Ko), "한국어로 변경"}};
        const int win = i18n::lang_from_windows();
        std::stable_partition(v.begin(), v.end(), [&](const New& n) { return n.l == win; });
        return v;
    }();
    const int now = static_cast<int>(i18n::language());
    int to = -1, i = 0;
    const float gap = ImGui::GetStyle().ItemSpacing.x, w = (ImGui::GetContentRegionAvail().x - gap * 2.f) / 3.f;
    for (const New& n : s_new) {
        if (i++ % 3) ImGui::SameLine();
        char change[96];
        std::snprintf(change, sizeof change, i18n::tr_lit("Cambiar a %s"), ui_lang_name(n.l));
        // (no font with its letters: in the language of now, with its English name)
        const bool letters = std::strcmp(ui_lang_name(n.l), i18n::lang_name(n.l)) == 0;
        ImGui::BeginDisabled(n.l == now);
        if (ImGui::Button((std::string(letters ? n.own : change) + "###news_lang" + std::to_string(n.l)).c_str(), ImVec2(w, 0.f))) to = n.l;
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", change);
    }
    if (g.lang_before >= 0 && g.lang_before != now) {
        ImGui::SameLine();
        i18n::set_language(i18n::lang_from_int(g.lang_before)); // (in the words of the one who wants back)
        const std::string back = i18n::tr_lit("Volver al anterior");
        i18n::set_language(i18n::lang_from_int(now));
        if (primary_button((back + "###news_lang_back").c_str(), ImVec2(w, 0.f))) to = g.lang_before;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ui_lang_name(g.lang_before));
    }
    if (to < 0) return;
    if (to == g.lang_before) g.lang_before = -1;
    else if (g.lang_before < 0) g.lang_before = now; // (trying several: back to the one of the beginning)
    i18n::set_language(i18n::lang_from_int(to));
    settings_changed(*args.panel);
}

inline void draw_window(const MapEditorImGuiArgs& args) {
    const auto all = cards();
    const int n = static_cast<int>(all.size());
    g.page = (std::clamp)(g.page, 0, n - 1);
    const Card& c = all[static_cast<std::size_t>(g.page)];
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiStyle& sty = ImGui::GetStyle();
    const float fs = ImGui::GetFontSize();
    // the picture gives way on a low screen or with large letters
    const float ph = (std::max)(120.f, (std::min)({360.f, vp->Size.y - fs * 24.f, (vp->Size.x - 80.f) * 9.f / 16.f}));
    const float iw = ph * 16.f / 9.f, cw = (std::max)(iw, (std::min)(fs * 38.f, vp->Size.x - 80.f)), win_w = cw + sty.WindowPadding.x * 2.f;
    if (g.focus) ImGui::SetNextWindowFocus(), g.focus = false;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(win_w, 0.f), ImVec2(win_w, vp->Size.y));
    char title[128];
    std::snprintf(title, sizeof title, i18n::tr_lit("Novedades de Feditor %s"), omsi::updater::kNewsVersion);
    Try start = Try::None;
    if (asks::begin((std::string(title) + "###feditor_news").c_str(), &g.open)) {
        // over the other windows, whatever opens while it is up
        if (ImGui::GetCurrentContext()->OpenPopupStack.Size == 0) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        const ImVec2 at = ImGui::GetCursorPos();
        ImGui::SetCursorPosX(at.x + (cw - iw) * 0.5f);
        draw_picture(c.picture, ImVec2(iw, ph));
        ImGui::Spacing();
        if (ImFont* f = ui_font_title()) ImGui::PushFont(f);
        ImGui::TextUnformatted(c.title);
        if (ui_font_title()) ImGui::PopFont();
        ImGui::TextWrapped("%s", c.text);
        ImGui::Spacing();
        if (c.what == Try::Languages) language_buttons(args);
        else if (c.what != Try::None && primary_button(g.tried >> static_cast<int>(c.what) & 1 ? i18n::tr_lit("Probar de nuevo") : i18n::tr_lit("Probar##news"), ImVec2(fs * 11.f, 0.f)))
            start = c.what;
        // the foot stays where it is from card to card
        ImGui::SetCursorPosY((std::max)(ImGui::GetCursorPosY(), at.y + ph + fs * 7.f + ImGui::GetFrameHeight() * 2.f));
        ImGui::Separator();
        ImGui::Spacing();
        const ImVec2 foot = ImGui::GetCursorPos();
        const float bw = fs * 8.f, bh = ImGui::GetFrameHeight(), dot = fs;
        const int was = g.page;
        ImGui::BeginDisabled(was == 0);
        if (ImGui::Button(i18n::tr_lit("Anterior##news"), ImVec2(bw, 0.f))) --g.page;
        ImGui::EndDisabled();
        // between the two buttons: the dots around this card, those that fit, and which one of how many it is
        char count[32];
        std::snprintf(count, sizeof count, "%d / %d", was + 1, n);
        const float count_w = ImGui::CalcTextSize("88 / 88").x, room = cw - bw * 2.f - fs * 2.f - count_w - fs;
        const int fit = (std::clamp)(static_cast<int>(room / dot), 0, (std::min)(n, 11));
        const int first = (std::clamp)(was - fit / 2, 0, n - fit);
        const float x0 = foot.x + (cw - dot * static_cast<float>(fit) - fs - count_w) * 0.5f;
        const ImVec2 row = ImGui::GetWindowPos(); // (the wheel over the foot goes through them)
        const float row_y = row.y + foot.y - ImGui::GetScrollY();
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.f && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                                                          ImGui::IsMouseHoveringRect(ImVec2(row.x, row_y), ImVec2(row.x + win_w, row_y + bh)))
            g.page = (std::clamp)(was + (wheel < 0.f ? 1 : -1), 0, n - 1);
        for (int i = first; i < first + fit; ++i) {
            ImGui::PushID(i);
            ImGui::SetCursorPos(ImVec2(x0 + dot * static_cast<float>(i - first), foot.y));
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##dot", ImVec2(dot, bh))) g.page = i;
            const bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip("%s", all[static_cast<std::size_t>(i)].title);
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + dot * 0.5f, p.y + bh * 0.5f), i == was || hov ? 5.f : 4.f,
                                                        ImGui::GetColorU32(theme::rgb(i == was ? theme::accent : hov ? theme::muted : theme::disabled)), 16);
            ImGui::PopID();
        }
        ImGui::SetCursorPos(ImVec2(x0 + dot * static_cast<float>(fit) + fs, foot.y + (bh - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::TextUnformatted(count);
        ImGui::SetCursorPos(ImVec2(foot.x + cw - bw, foot.y));
        if (was + 1 < n) {
            if (primary_button(i18n::tr_lit("Siguiente##news"), ImVec2(bw, 0.f))) ++g.page;
        } else if (primary_button(i18n::tr_lit("Listo##news"), ImVec2(bw, 0.f))) g.open = false;
    }
    ImGui::End();
    if (start != Try::None) start_guide(args, start);
}

// Ayuda > Novedades
inline void open_by_hand() {
    stop_guide();
    g.open = g.focus = g.by_hand = g.shown = true;
    g.page = 0;
    omsi::updater::news_seen();
}

// The person's country, to put the handiest way to donate first: the time zone of Windows, then its region and its language.
// Nothing is asked to the internet. FEDITOR_TEST_COUNTRY=TR tries another.
inline std::string donor_country() {
    if (const char* e = std::getenv("FEDITOR_TEST_COUNTRY"); e && *e) return e;
    DYNAMIC_TIME_ZONE_INFORMATION z{};
    if (GetDynamicTimeZoneInformation(&z) != TIME_ZONE_ID_INVALID) { // (many have Windows set to another country)
        const std::wstring k = z.TimeZoneKeyName;
        if (k == L"Argentina Standard Time") return "AR";
        if (k == L"Turkey Standard Time") return "TR";
        if (k == L"Venezuela Standard Time") return "VE";
    }
    wchar_t w[8]{};
    if (GetGeoInfoW(GetUserGeoID(GEOCLASS_NATION), GEO_ISO2, w, 8, 0) != 3 && GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SISO3166CTRYNAME, w, 8) != 3) return {};
    return {static_cast<char>(w[0]), static_cast<char>(w[1])};
}

struct Way {
    const char* name;
    const wchar_t* url;
};
// The first is the big button; all of them, and the USDT address, are in the README too ("Otras formas").
inline std::vector<Way> donate_ways() {
    const Way cafecito{"Cafecito", L"https://cafecito.app/feditor"}, kofi{"Ko-fi", L"https://ko-fi.com/feditor"},
        paypal{"PayPal", L"https://www.paypal.com/paypalme/FeditorOMSI"}, binance{"Binance", L"https://app.binance.com/uni-qr/Um8uXgfH"},
        usdt{"USDT (BEP20)", L"https://github.com/FelixAyram/Feditor-OMSI-2#support-feditor"};
    const std::string cc = donor_country();
    const auto in = [&](std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; }); };
    if (in({"AR"})) return {cafecito, kofi, paypal};              // (in pesos)
    if (in({"TR", "VE", "PK", "BD"})) return {binance, kofi, paypal}; // (PayPal does not work there, or hardly)
    if (in({"RU", "BY"})) return {usdt, kofi, paypal};
    return {kofi, paypal, binance};
}

// Before asks::draw(): its questions wait until this is over.
inline void draw(const MapEditorImGuiArgs& args) {
    if (!args.panel || !args.editor_ui_settings || args.beamng_mode) return;
    static const bool s_test = [] {
        const char* e = std::getenv("FEDITOR_TEST_NEWS");
        return e && *e && *e != '0';
    }();
    static const bool s_automated = [] {
        for (const char* k : {"OMSI_UI_SCRIPT", "OMSI_PERF_DRIVE", "OMSI_SHOT_CAM", "OMSI_BENCH_FLY", "OMSI_TEST_SPAWN_BUS"})
            if (const char* e = std::getenv(k); e && *e) return true;
        return false;
    }();
    AskFrame& f = g_ask_frame;
    const bool update_up = f.notice, testing = g_speed_test.request || g_speed_test.running || g_speed_test.finished;
    const bool pending = !g.shown && (s_test || (!s_automated && omsi::updater::news_pending()));
    if (pending || g.open || g.guide != Try::None) f.notice = true;
    // each time it is opened, once: that it is free, to tell others, and how to support it
    static const bool s_support_test = std::getenv("FEDITOR_TEST_SUPPORT") != nullptr;
    static bool s_support_open = false, s_support_shown = false;
    // after the first map made, updated or extended with this version: the same window, about that map (FEDITOR_TEST_MAP_THANKS=1 shows it)
    static bool s_about_map = false, s_thanks_test = std::getenv("FEDITOR_TEST_MAP_THANKS") != nullptr;
    if (s_support_open) f.notice = true;
    if (f.driving && g.guide != Try::Lesson) return; // (it comes back afterwards)

    static double s_since = 0.0; // nothing has been loading since
    if (!f.ready || f.map.empty()) s_since = ImGui::GetTime();
    if (pending && !g.open && g.guide == Try::None && !update_up && !testing && ImGui::GetTime() - s_since > 1.5 && !asks::something_open()) {
        g.shown = g.open = g.focus = true;
        g.by_hand = false;
        g.page = 0;
        if (!s_test) omsi::updater::news_seen();
    }
    // the first time in the editor: the tour is offered once, after everything else that asks for something
    auto& gfx = args.panel->imgui_state().gfx;
    static const bool s_tour_test = std::getenv("FEDITOR_TEST_TOUR") != nullptr;
    if (!gfx.tutorial_seen && (!s_automated || s_tour_test) && !pending && !g.open && !g.tour_open && g.guide == Try::None && !update_up && !testing &&
        ImGui::GetTime() - s_since > 3.0 && !asks::something_open()) {
        gfx.tutorial_seen = true;
        settings_changed(*args.panel);
        g.tour_open = true;
    }
    if (g_support_again && !g.open && !g.tour_open && g.guide == Try::None && !update_up && !testing && !asks::something_open()) {
        g_support_again = false;
        s_support_shown = s_support_open = true;
    }
    if ((s_thanks_test || (g_map_thanks && !s_automated)) && !s_support_open && !pending && !g.open && !g.tour_open && g.guide == Try::None && !update_up && !testing &&
        ImGui::GetTime() - s_since > 3.0 && !asks::something_open()) { // (with the map on the screen, and instead of the one of the start)
        if (s_thanks_test || omsi::updater::map_thanks_pending()) {
            s_support_shown = s_support_open = s_about_map = true;
            if (!s_thanks_test) omsi::updater::map_thanks_seen();
        }
        g_map_thanks = s_thanks_test = false;
    }
    if (!s_support_shown && (s_support_test || !s_automated) && !pending && !g.open && !g.tour_open &&
        g.guide == Try::None && !update_up && !testing && ImGui::GetTime() - s_since > 3.0 && !asks::something_open()) {
        s_support_shown = s_support_open = true;
    }
    if (s_support_open && !testing) {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize();
        if (s_about_map) // (in the corner: the map just made stays in view)
            ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - fs, vp->WorkPos.y + vp->WorkSize.y - fs * 3.f), ImGuiCond_Appearing, ImVec2(1.f, 1.f));
        else ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(fs * 32.f, 0.f), ImGuiCond_Always);
        if (ImGui::Begin((std::string(s_about_map ? i18n::tr_lit("¡Tu mapa está listo!") : i18n::tr_lit("Feditor es gratis, y lo hacemos entre todos")) + "###feditor_support").c_str(), &s_support_open,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize)) {
            if (s_about_map) {
                ImGui::TextWrapped("%s", i18n::tr_lit("¿Te gustó cómo quedó? Feditor es gratis para todos y lo hace una sola persona, con ayuda de una IA que paga todos los meses."));
                ImGui::Spacing();
                ImGui::TextWrapped("%s", i18n::tr_lit("Si podés, un cafecito ayuda a que siga mejorando. Y si no, mostrá tu mapa y contá con qué lo hiciste: eso también ayuda un montón."));
            } else {
                ImGui::TextWrapped("%s", i18n::tr_lit("¡Gracias por usar Feditor! Es gratis, sin publicidad y completo para todos, y va a seguir así."));
                ImGui::Spacing();
                ImGui::TextWrapped("%s", i18n::tr_lit("Si te sirve, recomendalo: contale a un amigo, a tu grupo de OMSI o en tus videos. Es lo que más lo ayuda a crecer."));
                ImGui::Spacing();
                ImGui::TextWrapped("%s", i18n::tr_lit("Y si podés, una donación, aunque sea chiquita, se agradece muchísimo: paga el tiempo para corregir errores y sumar lo que nos piden. Si ahora no podés, no pasa nada: seguí y disfrutalo."));
            }
            ImGui::Spacing();
            ImGui::SeparatorText(i18n::tr_lit("Donar"));
            const float third = (ImGui::GetContentRegionAvail().x - 2.f * ImGui::GetStyle().ItemSpacing.x) / 3.f;
            const auto link = [&](const char* name, const wchar_t* url) {
                if (ImGui::Button(name, ImVec2(third, fs * 2.f))) {
                    ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
                    s_support_open = false;
                }
            };
            static const std::vector<Way> s_ways = donate_ways();
            if (primary_button(s_ways[0].name, ImVec2(-1.f, fs * 2.4f))) {
                ShellExecuteW(nullptr, L"open", s_ways[0].url, nullptr, nullptr, SW_SHOWNORMAL);
                s_support_open = false;
            }
            for (std::size_t i = 1; i < s_ways.size(); ++i) {
                link(s_ways[i].name, s_ways[i].url);
                ImGui::SameLine();
            }
            link(i18n::tr_lit("Otras formas"), L"https://github.com/FelixAyram/Feditor-OMSI-2#support-feditor");
            ImGui::Spacing();
            static double s_copied = -10.0;
            const bool copied = ImGui::GetTime() - s_copied < 3.0;
            if (ImGui::Button((std::string(copied ? i18n::tr_lit("¡Enlace copiado!") : i18n::tr_lit("Copiar enlace para recomendarlo")) + "###share").c_str())) {
                ImGui::SetClipboardText("https://felixayram.github.io/Feditor-OMSI-2/");
                s_copied = ImGui::GetTime();
            }
            const char* skip = i18n::tr_lit("Ahora no, seguir");
            const float wide = ImGui::CalcTextSize(skip).x + 2.f * ImGui::GetStyle().FramePadding.x;
            ImGui::SameLine((std::max)(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - wide - ImGui::GetStyle().WindowPadding.x));
            if (ImGui::Button(skip) || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) s_support_open = false;
        }
        ImGui::End();
    }
    if (!s_support_open) s_about_map = false;
    if (g.tour_open || g.guide == Try::Lesson) f.notice = true;
    if (g.tour_open && g.guide == Try::None && !g.open && !testing) draw_tour(args);
    if (g.guide != Try::None) draw_guide(args);
    else if (g.open && !testing && (g.by_hand || !update_up)) draw_window(args);
}

} // namespace news

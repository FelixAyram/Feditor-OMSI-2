<div align="center">

<img src="docs/assets/logo.svg" alt="Logo Feditor" width="96">

# Feditor OMSI 2

**Upravte mapu OMSI 2 a zároveň přes ni projeďte autobus.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · **Čeština** · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Stáhnout pro Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/cs/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Video: jak stáhnout a nainstalovat Feditor" width="640"></a>

**[▶ Video: jak stáhnout a nainstalovat Feditor](https://felixayram.github.io/Feditor-OMSI-2/cs/#video)**

[Webová stránka](https://felixayram.github.io/Feditor-OMSI-2/cs/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Návody](https://felixayram.github.io/Feditor-OMSI-2/cs/#guides) · [Nahlásit chybu](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Podpora](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Okno Feditor: město OMSI 2 v 3D zobrazení s editačními panely kolem něj" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Pomozte nám zlepšovat Feditor pro všechny ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor je zdarma s otevřeným zdrojovým kódem a tak to i zůstane. Pokud vám to ušetří hodiny, káva vám pomůže udržet práci v chodu. [Další způsoby, jak pomoci](#support-feditor)

<a id="top-supporters"></a>

### Největší podporovatelé

Děkuji, že Feditor funguje:

| | Podporovatel | Částka | Projekt / web |
|:---:|:---|---:|:---:|
| 🥇 | **Felixova matka** ❤️<br><sub>na Claude Max haha, Vánoce 2026</sub> | **100 USD** | Žádný |
| 🥈 | **Hristofor**<br><sub>přes Ko-fi</sub> | **5 USD** | Žádný |

</div>

> **Novinka: převod map mezi OMSI 2 a Proton Bus, oběma směry.** Vezměte si svou mapu z OMSI do Proton Bus Simulatoru s ulicemi, autobusovými linkami, zastávkami, lidmi a dopravou, nebo si přeneste mapu z Protonu do OMSI a upravte její terén. [Podívejte se, co je nového.](README.md#new-in-146)

Feditor je bezplatný editor map s otevřeným zdrojovým kódem pro OMSI 2. Otevře mapy tak, jak jsou, a uloží je zpět v původním formátu. I když je editor otevřený, můžete na mapu umístit autobus z vaší instalace a řídit ho: posuňte silnici a o sekundu později po ní přejeďte.

Žádné reklamy, žádné účty, žádná placená edice. Potřebujete Windows 10 nebo 11 a vlastní kopii OMSI 2. Jediné oficiální stažení je na stránce [s vydáními](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**Na této stránce:** [Novinky ve verzi 1.50](#new-in-150) · [Co můžete dělat](#what-you-can-do) · [Instalace](#download-and-install) · [Požadavky](#system-requirements) · [Ovládání](#controls) · [Výkon](#performance-reaching-60-fps) · [Často kladené otázky](#faq) · [Kompilace ze zdrojového kódu](#building-from-source)

---

<a id="new-in-150"></a>

## Novinky ve verzi 1.50

- **Workshop.** Stahuj autobusy a sdílej vygenerované linky přímo ve Feditoru. První autobus je dárek: King Long XMQ6127G na zemní plyn.
- **Feditor pro Android.** Otevírej, upravuj, vytvářej mapy a jezdi po nich v telefonu se soubory OMSI 2, které do něj zkopíruješ.
- **Lepší ulice a křižovatky.** Pruhy na sebe navazují, obrubníky jsou rovnější a zdí napříč pruhy je mnohem méně. Přidej linku do hotové mapy.
- **Živé ulice.** Ptáci, psi, listí a odpadky a mnohem méně lidí vznášejících se ve vzduchu.
- **Hongkong ve 3D.** Skutečné budovy z Open3Dhk ve vygenerovaných mapách, příspěvek od KF8311.

<a id="new-in-149"></a>

## Novinky ve verzi 1.49

- **Tvůj příběh na mapě.** Choď pěšky, ber zakázky v telefonu, objednej auto nebo motorku, zastav taxi nebo jeď autobusem. Kup dům, vejdi, vař, spi a maluj pokoje.
- **Lepší generované ulice.** Každá ulice má jednu změřenou šířku, ostré zatáčky dají místo dlouhým autobusům a Feditor navrhuje zálivy: přijmeš je kliknutím.
- **Připoj vlastní AI (MCP).** Umí vytvořit mapu, dům či detaily, fotit a udělat zkušební jízdu. Výchozí stav je vypnuto a změny čekají na tvůj souhlas.
- **Hraní online spolu (experimentální).** Nová obrazovka relace a zprávy v telefonu. Když nemáš autobus druhého, vidíš jeho tvar.
- **Převést mapy a autobusy.** Mapy a autobusy mezi OMSI 2 a Proton Bus, oběma směry.

<a id="new-in-148"></a>

## Nové ve verzi 1.48

**Celé město na pár kliknutí.** Vyberte si místo nebo autobusovou linku a Feditor vám z otevřených dat vytvoří ulice, budovy, stanice, obchody a dopravu pro OMSI 2 a Proton Bus Simulator.

- **Podzemní dráhy:** nové mapy mají tunely, stanice, schodiště a lidi na nástupišti, kterými projíždějí vlaky.
- **Železniční stanice:** nástupiště se střechami a jmenovkami, budova stanice, železniční přejezdy a podchody.
- **Obchody, rohy a čerpací stanice:** výlohy a markýzy podle typu obchodu, stoly, kiosky a poštovní schránky; čerpací stanice s pumpami, osvětleným přístřeškem a ceníkem, bez značek.
- **Ulice:** široké třídy se už nekreslí jako úzké; semafory, zastávky a pouliční lampy vypadají jako ty používané v jednotlivých zemích a tramvajové sloupy už nestojí uprostřed křižovatky.
- **Terén:** reliéf i mimo Evropu, opěrné zdi, ploty a svahy.
- **Pokračovat později:** pokud se tvorba mapy zkrátí, můžete v ní pokračovat při příštím otevření Feditor. Při rozšiřování mapy můžete tažením vybrat několik oblastí nebo je všechny vybrat tlačítkem.
- **Asistent (menu Nástroje):** napište „umístěte stromy po obou stranách této ulice“ nebo „zaplňte tento městský blok domy“, podívejte se na změnu na mapě a použijte ji. Funguje to bez internetu, v angličtině, španělštině, portugalštině a němčině.
- **Připojte umělou inteligenci (MCP):** váš vlastní program s umělou inteligencí se může dívat na mapu a navrhovat změny. Je vypnutý, dokud ho nezapnete, funguje pouze ve vašem počítači a každá změna čeká na tlačítko „Použít“, pokud nepovolíte jinak. Jedním stisknutím Ctrl+Z ji vrátíte zpět.
- **Modely autobusů převedené mezi hrami Proton Bus a OMSI, oběma směry:** v okně Proton Bus, záložka „Autobusy“. Obrazovky a některá tlačítka jednotlivých autobusů nejsou převedeny. Před publikováním modelu autobusu vytvořeného někým jiným požádejte autora o svolení.
- **Balíček vozidel (volitelný):** nyní 37 vozidel bez značek, včetně popelářských vozů, sanitek, hlídkových vozů, taxíků a odtahovky, plus metro, vlak, trolejbus a autobus-tramvaj. Tlačítko L zapíná světlomety.
- **Déšť a sníh na skle:** kapky a sníh na oknech autobusu, stěrače, které je čistí, okna, která se zamlžují, a kaluže, které odrážejí ulici.
- **Řízení:** autobus se již nezabořuje do děr, které tam nejsou, ani neskáče při načítání mapy a trasy jsou uvedeny podle směru, přičemž varianty trasy jsou uvedeny samostatně.
- **Doprava:** auta už před vámi nemizí, respektují zadní část kloubových autobusů a editor méně zamrzá, když jich je mnoho.
- **Tvůrce spline:** modelujte ulici nebo trať a zároveň se dívejte na výsledek. Pomocí kamery WASD můžete provádět akce zpět a znovu. Textury objektu lze změnit a zobrazit před uložením.
- **Znaky v jiných abecedách:** texty, které neodpovídají jazyku systému Windows, se ukládají vcelku.
- **Vulkan na více kartách:** Feditor sama vyhledá verzi, kterou vaše karta akceptuje, a zapamatuje si ji.

Po nainstalování balíčku vozidel Feditor zkopíruje svá vozidla do složek vašeho OMSI 2. Nenahrazuje nic z vašeho. Mapy vytvořené v dřívějších verzích je nutné aktualizovat nebo znovu vygenerovat, aby se změny projevily.

Novinky o všech dřívějších verzích jsou v [anglickém souboru README](README.md#new-in-147).

<a id="what-you-can-do"></a>

## Co můžete dělat

<a id="drive-a-bus-inside-the-editor"></a>

### Řiďte autobus uvnitř editoru

Vyberte si libovolný autobus z vaší instalace OMSI 2, umístěte ho na mapu a řiďte ho – včetně motoru, převodovky, zvuků, fyziky a skriptů. Editor se nikdy nezavře: vyberte spline, přesuňte objekt nebo změňte denní dobu, zatímco autobus jede.

- **Kamery OMSI v kabině řidiče** z vlastního ovládání autobusu `.bus` (klávesa F1: sedadlo řidiče; klávesa F2: sedadlo spolujezdce; klávesa F3: výhled ven; klávesa F4: volný pohled na mapu), otáčení hlavy myší, přesný zoom jako u OMSI.
- **Funkční zrcadla**, vykreslená jako openOMSI.
- **Ve dne i v noci**: světlomety, vnitřní osvětlení a palubní deska se rozsvítí jako ve hře.
- Zastav, stiskni **F7**, vystup a jdi; pohybuj autobusem jako s jakýmkoli jiným objektem; znovu **F7** se dovnitř dostaneš zpět.
- **Automatický řidič**: nechte umělou inteligenci řídit váš autobus po celé trase – zastávky, semafory a tak dále.

![Pohled z místa řidiče autobusu v provozu s levým zrcátkem ukazujícím ulici za ním](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Noční pohled z místa řidiče autobusu">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="Autobus v noci vedle osvětlené čerpací stanice">
</p>

<a id="watch-the-traffic-flow"></a>

### Sledujte tok dopravy

Auta s umělou inteligencí a jízdní řády Autobusy s umělou inteligencí řídí mapu s otevřeným editorem: okamžitě vidíte, zda funguje křižovatka, jízdní pruh nebo semafor. Kliknutím na auto s umělou inteligencí ho prohlédnete nebo odstraníte, kliknutím na zaparkované auto vyberte jeho parkoviště, sledujte nebo převezměte jakýkoli autobus s jízdním řádem z **Tools → AI buses (timetable)** Mezi nimi jezdí motorky, kola a elektrické koloběžky a auta předjíždějí a parkují podél obrubníku.

<a id="edit-roads-objects-and-paths"></a>

### Úprava silnic, objektů a cest

- **Spline (`.sli`)**: přesouvání, otáčení, řetězení a úpravy silnic pomocí vychytávek; sklon, klopení a zkosení na každém konci; viz pruhy pro auta a chodce nakreslené nahoře.
- **Objekty (`.sco`)**: vyberte libovolný objekt pro zobrazení jeho sítí, textur a úrovní detailů (LOD); přesouvejte, otáčejte, kopírujte, nahrazujte všechny kopie najednou, umisťujte prefaby.
- **Editor cest**: upravte cesty objektu vytvořené umělou inteligencí na místě pomocí živého drátového modelu; *AA* automaticky vyplní mezery mezi pruhy.
- **Šipky trasy** (**Nástroje → Šipky trasy**): umístěte šipky hry podél trasy, změňte je nebo je odstraňte.
- Dlaždice, terén, vstupní body, koleje a jízdní řády, stanice, signály, parkoviště; vrácení zpět (**Ctrl+Z**) a uložení (**Ctrl+S**) v původních formátech OMSI 2.

![Úprava spline silnice: gizmo, šipky jízdních pruhů a geometrie spline v bočním panelu](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Budova vybraná v editoru">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="Panel s kolejemi a jízdním řádem">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Úprava autobusu v reálném čase (Nástroje → Upravit autobus)

S autobusem na mapě otevřete **Autobus** a upravujte ji za chodu:

- **Kamery**: všechny kamery řidiče, spolujezdce a kamery v zrcátku – poloha, otáčení, zorné pole, stáčení, náklon. Vyberte si jednu a budete se přes ni dívat, jak ji měníte.
- **Kolizní skříň** a **zavěšení**: velikost a střed, hmotnost, těžiště, každá náprava (pružiny, tlumiče, velikost kol, poháněná náprava). Skříň, kamery a kola jsou nakresleny na autobuse ve 3D.
- **Gizmos**: klikněte na kameru nebo světlo ve 3D (nebo v seznamu) a přetáhněte šipky X/Y/Z pro jeho přesun.
- **Přidejte** kamery řidiče, spolujezdce a zrcátka a **duplicitní** světla (kopie se umístí na druhou stranu).
- **Světla**: všechna světla modelu, označená ve 3D a přepínatelná pro jejich testování; přesunutá a nová světla jsou zapsána do `model.cfg` (pomocí `.bak`) a autobus je vrácen na své místo, aby se zobrazila.
- **Přelakovat**: přepněte vzhled autobusu ze seznamu; ten se vrátí na své místo s novým nátěrem.
- Když odejdete, zeptá se, zda se má aktualizovat `.bus`: `.bak` nejprve se vytvoří a, soubor si zachová kódování a konce řádků a přepíší se pouze změněná čísla.

![Režim úprav autobusu na mapě: kolizní box, nápravy, kamery a všechna světla modelu vyznačená ve 3D](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Režim úprav sběrnice: seznam kamer, kolizní okno a odpružení">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Pohled přes kameru řidiče při úpravě">
</p>

<a id="bus-picker-with-live-preview"></a>

### Výběr autobusu s živým náhledem

Procházejte všechny své autobusy pomocí 3D náhledu vytvořeného openOMSI, překreslení seskupená jako ve hře, kloubové autobusy s oběma polovinami.

![Výběr autobusu s 3D náhledem a seznamem pro překreslení](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Společně vytvářejte mapy (kooperativní režim)

Stejnou mapu upravuje několik lidí **současně**, každý na svém vlastním počítači, přes LAN nebo internet (automatický tunel Cloudflare, žádné přesměrování portů). Boční panel → **Relace** → **Vytvořit místnost** → **Pozvat** → zkopírujte kód; přátelé ho vložte **Vstoupit pomocí kódu**.

<a id="spline-creator-build-your-own-roads"></a>

### Tvůrce spline (stavte si vlastní silnice)

Samostatný nástroj (**Nástroje → Tvorba spline**) pro vytvoření nových `.sli` silničních spline od nuly nebo z existující: nakreslete průřez ve 2D, prohlédněte si silnici ve 3D při jejím vytváření, přiřaďte textury, jízdní pruhy a cesty a použijte výškové vodítka (obrubník, chodník) tak, aby profil odpovídal OMSI. Zůstane plynulý díky stovkám profilů a těžkým 4K texturám (načítají se na pozadí) a má tmavé, světlé a kávové motivy.

![Tvůrce spline: 2D průřez, 3D náhled a seznam profilů](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3D jako reference

Stáhněte si 3D budovy, stromy a terén skutečného místa (jako z Google Earth) a zobrazte je zarovnané s dlaždicí, abyste mohli při mapování sledovat skutečné ulice a budovy. Neprůhlednost a výška jsou nastavitelné, odstraňují se jedním kliknutím; do mapy se nic nezapisuje.

![3D budovy Google nad Berlínem-Spandau, zarovnané s křivkami mapy](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Prohlížeč map a slučování map

Editor se otevře přímo v **prohlížeči map**: každá nainstalovaná mapa s jejím obrázkem, počtem dlaždic a informací o tom, zda používá WorldCoordinates. Odtud si můžete vytvořit novou mapu z šablony OMSI nebo **sloučit dvě mapy do jedné nové** (**Mapy → Sloučit mapy…**): přetáhněte a otočte druhou mapu přes náhled dlaždic s jejími silnicemi a kolejemi, podívejte se na vzdálenost a překrývající se dlaždice, vyberte dlaždice mostu (automaticky nebo kliknutím) a porovnejte jejich výšky. Objekty, křivky, terén, vstupní body, linie, trasy, výlety a zastávky se sloučí; původní mapy zůstanou nedotčeny.

![Prohlížeč map: všechny nainstalované mapy a navíc funkce Vytvořit mapu a Sloučit mapy](docs/assets/screens/map-browser.jpg)

![Sloučení map: druhá mapa přetažena a otočena vedle první, dlaždice mostu a ovládací prvky výšky](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### A další

- **Režim chůze** (**F7**): procházka po mapě. **Ctrl+F7** upravuje mapu pěšky s křížkem.
- **Při pohybu přichytit s Ctrl+Alt** (G): objekt nebo spline se přichytí k nejbližšímu 3D vrcholu, hraně nebo ploše.
- **Zarovnejte s níže uvedenou spline** a **přizpůsobte povrchu níže** pro spline položené přes mosty nebo jiné silnice.
- **Letecký** snímek a Google 3D i pro klasické mapy: editor se poprvé ptá, kde se mapa nachází.
- **Balicí program mapy**: zazipuje mapu se vším, co používá, volitelně s vynecháním základní hry a Steam DLC.
- **Tvůrce spline** s 3D náhledem, `.o3d` editor sítí, SLI → `.sco` pečení.
- **DirectX 12, Vulkan nebo OpenGL** a **režim notebooku** pro počítače s 2 jádry / 4 GB RAM.
- **Mokré vozovky**: při dešti asfalt, dlažba a chodníky tmavnou a odrážejí oblohu, slunce a pouliční lampy, a když přestane pršet, pomalu schnou.
- **Street View** v editoru.
- Obloha, počasí, roční období, mlha a kaskádovité stíny; **automatická aktualizace**.

![Nabídka Nástroje](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Proč Feditor

| | Feditor OMSI 2 | Původní editor OMSI 2 |
|---|---|---|
| Cena | **Uvolnit** | Dodává se s hrou |
| Řízení autobusu během editace | **Ano**, simulace openOMSI, kamery na sedadle řidiče, zrcátka | Ne (pouze ve hře) |
| Provoz s umělou inteligencí během úprav | **Ano**: auta, zaparkovaná auta, autobusy dle jízdního řádu | Žádný |
| Grafika | DirectX 12, Vulkan nebo OpenGL; kaskádové stíny, MSAA, SMAA, mlha, obloha a denní doba | DirectX 9 |
| Notebooky nižší třídy | **Režim notebooku**: Cíl 60 fps na 2jádrovém / 4GB PC | — |
| Výkon | Vícevláknové streamování, cíl 60 fps s několika dlaždicemi v záběru | Jedno vlákno |
| Kooperativní editace | **Ano** (LAN nebo internet) | Žádný |
| Procházka mapou / úprava pěšky | Ano | Žádný |
| Zabalení mapy s jejími závislostmi | Ano, bez základní hry / DLC obsahu | Žádný |
| Otevřený zdrojový kód | Ano (AGPL-3.0) | Žádný |

<a id="download-and-install"></a>

## Stáhnout a nainstalovat

1. Získejte `Feditor-<version>.zip` z **[verzí](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** (ne z „zdrojového kódu“).
2. Rozbalte jej do složky, kam můžete zapisovat, např. `C:\Games\Feditor` (vyhněte se `Program Files`.
3. Běh **`omsi_f4_viewer.exe`**.

Nic dalšího není třeba instalovat: zip archiv obsahuje běhové prostředí Visual C++, shadery, fonty, nástroj pro tvorbu spline a balicí program map s vlastním Pythonem. Vaše instalace OMSI 2 se nedotkne, dokud neuložíte mapu.

Pokud se v nástroji Windows SmartScreen zobrazí zpráva „Windows chránil váš počítač“, klikněte na **Další informace → Spustit přesto** (k tomu dochází u každého nového programu, který není podepsán placeným certifikátem).

<a id="first-start"></a>

### První start

1. Vyberte si **složku OMSI 2** (tu s `Omsi.exe`). Bude zapamatována.
2. Vyberte si **mapu** a **vstupní bod**.
3. Vyberte **možnost Upravit** nebo **Pouze zobrazit**. Uložte stisknutím **kláves Ctrl+S**.

Tip: Před úpravou mapy, na které máte zájem, zkopírujte její složku do souboru `OMSI 2\maps`.

<a id="system-requirements"></a>

## Systémové požadavky

> [!IMPORTANT]
> **Feditor běží na skromných počítačích.** Byla navržena a simulována pro notebook s dvoujádrovým procesorem, 4 GB RAM a integrovanou grafikou (AMD A6-9220C / Radeon R5). Na takových počítačích se sama zapne do **režimu notebooku.**

| | **Minimální** (režim notebooku) | **Doporučeno** | **Ideální** (velké mapy, řízení, kooperativní režim) |
|---|---|---|---|
| **OS** | Windows 10 64bitová verze | Windows 10 / 11 64bitová verze | Windows 11 64bitová verze |
| **Procesor** | 2 jádra, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 jádra (Ryzen 3 / Core i3 8. generace) | 6+ jader (Ryzen 5 / Core i5) |
| **BERAN** | 4 GB | 8 GB | 16 GB |
| **Grafický procesor** | Integrovaný ovladač třídy DirectX 11 nebo OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 nebo lepší |
| **VRAM** | Sdílené | 1 GB | 4 GB |
| **Disk** | 350 MB zdarma + váš OMSI 2 | SSD disk | SSD disk |
| **Obrazovka** | 1366×768 | 1920×1080 | 1920×1080 nebo více |
| **Očekávaný výkon** | ~60 fps s dohledem 300 m, bez stínů | 60 fps se stíny, záběr 1–2 km | 60+ fps se vším zapnutým |

- **Nainstalovaný OMSI 2** (Steam nebo jiná edice) je vždy vyžadován: žádné soubory OMSI 2 nejsou součástí balení.
- **Grafické backendy** — Feditor si jeden vybere sám a v případě neúspěchu zkusí další: **DirectX 12** (libovolná grafická karta třídy DirectX 11: NVIDIA GTX 400+, AMD HD 7000 / RX, Intel HD 4400+) → **Vulkan** (ovladače vkd3d-proton, Vulkan 1.1 nebo novější) → **OpenGL 3.3+** → **WARP** (softwarový, grafická karta není potřeba). Pro vynucení jednoho použijte **Grafika** seznam ve spouštěči nebo tuto možnost: `--gfx d3d12|vulkan|opengl|warp`.
- **Režim notebooku** se zapne s ≤ 2 jádry nebo ≤ 4,5 GB RAM (nebo `FEDITOR_PERF=laptop`): žádné stíny, textury 256 px, poloměr pohledu až 300 m, 3D vykreslení v rozlišení 75 % s ostrým uživatelským rozhraním. Změňte cokoli a nastavení zůstane takové, jaké jste si nastavili. Minimální specifikace pocházejí ze simulace (Vega 11 omezena na 2 jádra), nikoli ze skutečného A6: viz [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- Internet je potřeba pouze pro kooperativní hru přes internet, Google 3D a kontrolu aktualizací.

<a id="controls"></a>

## Ovládací prvky

| Akce | Klávesa / myš |
|---|---|
| Otočte fotoaparát | Prostřední tlačítko (stiskněte kolečko) + tažení |
| Přiblížení | Pravé tlačítko + tažení nahoru / dolů |
| Jděte k bodu | Klikněte pravým tlačítkem myši na zem |
| Vybrat | Kliknutí levým tlačítkem myši |
| Přesunout uzel / objekt | **G** nebo šipky Gizmo |
| Vrátit zpět / uložit | **Ctrl+Z** / **Ctrl+S** |
| Výhledy z autobusu | **F1** Pohled řidiče · **F2** Pohled cestujícího · **F3** Vnější pohled · **F4** Pohled na mapu · **Mezerník** Standardní fotoaparát |
| Skrýt cesty během jízdy | **Shift+F3** |
| Režim chůze | **F7** |
| Upravte pěšky | **Ctrl+F7** |
| Telefon v příběhovém režimu | **Ctrl+T** |
| Všechny zkratky | **Nástroje → Zkratky…** |

<a id="performance-reaching-60-fps"></a>

## Výkon: dosahuje 60 fps

Vyberte nižší kvalitu **Nastavení → Grafika**: změní to všechno najednou ([tabulka](README.md#one-settings-window)). Pro jemné doladění v **Nastavení → Vzdálenost a načítání** zmenšete **poloměr dlaždice** (1–2 pro úpravy, 3–4 pro řízení) a zvyšte **minimální velikost na obrazovce**;**Nastavení → Grafika** Snižte **měřítko renderování** a **vzdálenost stínů** a použijte **limit textur 256 px** na kartách s malou grafickou pamětí. Pomáhá také méně aut s umělou inteligencí (**Nastavení → Provoz a autobus**).

<a id="auto-update"></a>

## Automatická aktualizace

Při spuštění Feditor zkontroluje GitHub, zda není k dispozici nová verze, a pokud je nějaká k dispozici, před spuštěním se zeptá na její instalaci (i bez připojení k internetu nebo pokud instalace selže, program se stejně otevře): stáhne se, nahradí soubory a restartuje se. Vaše nastavení a mapy zůstanou nedotčeny. Chcete-li kontrolu zakázat, nastavte `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### Počítadlo uživatelů

Od verze 1.41 se při prvním spuštění Feditor s připojením k internetu stáhne malý textový soubor z tohoto repozitáře, jednou za každého uživatele Windows. GitHub ukazuje, kolikrát byl soubor stažen, což mi říká, kolik lidí jej používá. Nevytváří se žádný identifikátor a neodesílá se nic o vás, vašem počítači ani vašich mapách; GitHub vidí vaši IP adresu, stejně jako při kontrole aktualizací. Abyste se vyhnuli počítání, nastavte proměnnou prostředí `FEDITOR_NO_COUNT=1` před prvním otevřením.

<a id="faq"></a>

## Často kladené otázky

**Je to zdarma?** Ano – zdarma, bez reklam, bez účtu, open source (AGPL-3.0). Neexistuje žádná placená edice.

**Potřebuji OMSI 2?** Ano, Feditor načte vaši instalaci OMSI 2. Neobsahuje ani nestahuje obsah OMSI.

**Fungují upravené mapy v OMSI 2 stále?** Ano, Feditor ukládá původní formáty (`.map`, `.sli`, `.sco`, `global.cfg`…).

**Nahrazuje editor OMSI 2?** Doplňuje ho: můžete použít oba na stejné mapě.

**Poběží to na mém starém notebooku?** Pravděpodobně: viz [Systémové požadavky](#system-requirements). Režim notebooku se na počítačích s 2 jádry / 4 GB zapne sám.

**Linux / Mac?** Oficiálně ne (pouze Windows). Na Linuxu to může běžet s Proton/Wine + VKD3D, bez záruky.

**Moje grafická karta nemá DirectX 12.** Karty s podporou DirectX 11 fungují. Pokud DirectX 12 selže, Feditor se restartuje s Vulkanem, poté OpenGL a nakonec WARP. Vynutíte to pomocí `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX` nebo `gfx_backend.txt` vedle exe souboru.

**Má to virus?** Ne. Celý zdrojový kód je zde a zip je z něj sestaven. Některé antivirové programy nedůvěřují novým nepodepsaným programům; zip si můžete zkontrolovat na [VirusTotal](https://www.virustotal.com/).

<a id="common-problems"></a>

## Běžné problémy

| Problém | Opravit |
|---|---|
| Nestartuje / nezavírá se hned | Rozbalte **vše** (nespouštějte to zevnitř zip archivu) do složky, kam můžete zapisovat. Zaškrtněte `logfile.log` a `crash_report.txt` vedle exe souboru. |
| Pokaždé se ptá na složku OMSI 2. | Složka editoru musí být zapisovatelná (ne do `Program Files`). |
| Šedé objekty | Jejich textura se stále načítá: počkejte několik sekund. |
| Nízké snímky za sekundu | Viz [Výkon](#performance-reaching-60-fps) a aktualizujte ovladače grafické karty. |
| Přítel se nemůže připojit | Použití **Online (internet)** Pokud nejste ve stejné síti, musí oba povolit přístup k síti. |

Našli jste chybu? Otevřete [problém](https://github.com/FelixAyram/Feditor-OMSI-2/issues) s `logfile.log` a pokud nějaká existuje, `crash_report.txt`.

<a id="building-from-source"></a>

## Kompilace ze zdrojového kódu

Potřebujete Visual Studio 2022 (nebo Build Tools) s balíčkem „Desktop Development with C++“, [CMake](https://cmake.org/) 3.24+, [vcpkg](https://github.com/microsoft/vcpkg) (x64-windows) s těmito balíčky: `glfw3` a . Pro kompilaci openOMSI `imgui[glfw-binding,dx12-binding,win32-binding]` také potřebujete [Rust](https://rustup.rs/)`pip install pyinstaller pygame moderngl Pillow`. Pro zip verzi: Python 3 s balíčkem.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` aplikuje změny Feditor na openOMSI (`patches/openOMSI-feditor.patch`, viz [patches/README.md](patches/README.md)); DLL sestavená bez nich řídí provoz AI jinak. Program skončí v `build\Release\omsi_f4_viewer.exe`. Pro vydání spuštěné `build_tools.ps1` pak `package_release.ps1` (sestavení `dist\Feditor-<version>.zip`).

<a id="the-story-behind-feditor"></a>

## Příběh Feditor

Jsem **Felix** z **Argentiny**.

OMSI mě provází velkou část mého života. V těžkých chvílích mi umožňovalo vyčistit si hlavu a nadechnout se, když jsem musel nasednout do kabiny řidiče, jet v noci po trase s deštěm na čelním skle a zastavovat na každé zastávce. Nikdy to pro mě nebyla „jen hra“: bylo to místo, kam jsem se chtěl vracet.

A když jsem řídil, vždycky jsem chtěl totéž: **stavět si vlastní mapy**. Ulice mého města, čáry, které znám nazpaměť. Ale tvorba map pro OMSI je těžká – oficiální editor je starý, pomalý a nemůžete otestovat to, co vytvoříte, aniž byste ho zavřeli a otevřeli hru. Spousta lidí se skvělými nápady to vzdá ještě před dokončením své první ulice.

**Feditor je můj způsob, jak vrátit to, co mi OMSI dalo**: nástroj, který usnadňuje, zrychluje a zpříjemňuje tvorbu map pro kohokoli – od někoho, kdo poprvé otevírá editor, až po zkušené tvůrce map, kteří nám už tolik dali. Pokud to pomůže ještě jednomu člověku dokončit mapu, o které snil, stálo to za to.

<a id="thanks-and-inspiration"></a>

## Díky a inspirace

- **[nEditor](https://neditor.eu/en)** od **mmiki26** — moderní editor map pro OMSI 2 a **moje největší inspirace**. Naprosto obdivuji práci, která za ním stojí: ukázal, že mapování v OMSI může opět působit moderně. Pokud hledáte editory map pro OMSI 2, podívejte se také na nEditor. Feditor je nezávislý projekt, který s ním nijak nesouvisí.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt a Rüdiger Hülsmann) — za vytvoření OMSI a za to, že ho po tolik let udržovali otevřeného pro modifikace.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — bezplatný a otevřený simulátor pro autobusy a mapy OMSI 2.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — jednoduchý, otevřený editor map pro openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — editor založený na openMapperu s mnoha nápady pro ulice Buenos Aires.
- **Komunita Blenderu a jeho nástrojů**, která umožnila tisícům lidí vytvářet obsah: **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, import/export `.o3d`, `.sco` a `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), **O3D Model Exporter** od **MichauSto** a **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- **Každý tvůrce map, modder, překreslovač a tester** komunity OMSI (OMSI WebDisk, strefa-omsi, Steam Workshop, španělsky mluvící komunita a mnoho dalších): vy jste důvodem, proč OMSI stále žije.

<a id="support-feditor"></a>

## Podpora Feditor

Feditor je zdarma a zdarma i zůstane. Pokud vám ušetří hodiny práce a chcete mi pomoci s jejím dalším vylepšováním:

- **Cafecito (Argentina, v pesos):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (z jakékoli jiné země):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/Feditor](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [otevřete v aplikaci Binance](https://app.binance.com/uni-qr/Um8uXgfH) nebo naskenujte první kód
- **USDT, pouze v síti BNB Smart Chain (BEP20):** `0xad7f264961124e760a873b073956458adb279020` (druhý kód). Mince odeslané přes jinou síť mohou být ztraceny.

<img src="docs/assets/donate-binance.png" width="160" alt="QR kód Binance"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="QR kód adresy USDT BEP20">

Darování je dobrovolné a nic neodemyká: všichni dostanou stejného editora. Děkujeme!

<a id="contact-and-suggestions"></a>

## Kontakt a návrhy

Nápady, návrhy, funkce, která vám chybí, nebo jen pozdrav – čtu všechno:

- **Discord:** [připojte se k serveru Feditor](https://discord.gg/9TWQfXzUXG) — oznámení, pomoc, návrhy a vaše mapy
- **OMSI WebDisk:** [Stránka Feditor](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **E-mail:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (také v editoru:**Nápověda → Návrhy a kontakt**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Chyby:** otevřít [problém](https://github.com/FelixAyram/Feditor-OMSI-2/issues) s `logfile.log` přílohou.

Pokud je pro vás Feditor užitečná, hvězdička na GitHubu pomůže najít ji dalším členům komunity OMSI.

Vozy v provozu jsou založeny na modelech od [Daniela Zhabotinského](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), upravených pro Feditor; kompletní seznam je v `assets/own_cars/creditos.txt`.

<a id="license"></a>

## Licence

**Jméno, logo a uvedení zdroje** jsou vyhrazeny autorovi a autor vás žádá, abyste se s ním před opětovným použitím kódu nebo jeho logiky spojili: viz `NOTICE.md` a `AGENTS.md`.

Feditor je **svobodný software** pod licencí **GNU Affero General Public License v3.0** (viz `LICENSE`). Používá openOMSI (AGPL-3.0) jako submodul; komponenty třetích stran a jejich licence jsou uvedeny v `NOTICE.md`.

OMSI a OMSI 2 jsou ochranné známky společnosti MR Software / Aerosoft. Feditor je nezávislý komunitní projekt, který není s nimi spojen ani jimi není schválen.

<div align="center">

Vyrobeno v Argentině **Felixem Ayramem** ([@FelixAyram](https://github.com/FelixAyram))

[Webové stránky](https://felixayram.github.io/Feditor-OMSI-2/) · [Stahování](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Problémy](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

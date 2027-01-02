<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor-Logo" width="96">

# Feditor OMSI 2

**Bearbeiten Sie eine OMSI 2-Karte und fahren Sie gleichzeitig mit einem Bus darauf.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · **Deutsch** · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Download für Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/de/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Video: Feditor herunterladen und installieren" width="640"></a>

**[▶ Video: Feditor herunterladen und installieren](https://felixayram.github.io/Feditor-OMSI-2/de/#video)**

[Webseite](https://felixayram.github.io/Feditor-OMSI-2/de/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Anleitungen](https://felixayram.github.io/Feditor-OMSI-2/de/#guides) · [Fehler melden](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Support](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Das Feditor-Fenster: eine OMSI-2-Stadt in der 3D-Ansicht mit den umgebenden Bearbeitungsfeldern" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Hilf mit, Feditor für alle noch besser zu machen ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor ist kostenlos und Open Source – und das bleibt auch so. Wenn es Ihnen Stunden spart, können Sie sich mit einer Tasse Kaffee die Arbeit erleichtern. [Weitere Möglichkeiten zur Unterstützung](#support-feditor)

<a id="top-supporters"></a>

### Top-Unterstützer

Vielen Dank, dass Sie Feditor am Laufen halten:

| | Unterstützer | Betrag | Projekt / Web |
|:---:|:---|---:|:---:|
| 🥇 | **Felix' Mutter** ❤️<br><sub>für Claude Max haha, Weihnachten 2026</sub> | **100 USD** | Keine |
| 🥈 | **Hristofor**<br><sub>über Ko-fi</sub> | **5 USD** | Keine |

</div>

> **Neu: Karten können jetzt in beide Richtungen zwischen OMSI 2 und Proton Bus konvertiert werden.** Importieren Sie Ihre OMSI-Karte mit Straßen, Buslinien, Haltestellen, Personen und Verkehr in den Proton Bus Simulator oder importieren Sie eine Proton-Karte nach OMSI und bearbeiten Sie das Terrain. [Entdecken Sie die Neuerungen.](README.md#new-in-146)

Feditor ist ein kostenloser Open-Source-Karteneditor für OMSI 2. Er öffnet Ihre Karten unverändert und speichert sie in den Originalformaten. Während der Editor geöffnet ist, können Sie beispielsweise einen Bus aus Ihrer Installation auf der Karte platzieren und fahren oder eine Straße verschieben und eine Sekunde später darüberfahren.

Keine Werbung, keine Konten, keine kostenpflichtige Version. Sie benötigen Windows 10 oder 11 und eine eigene Kopie von OMSI 2. Der einzige offizielle Download befindet sich auf der Seite [„Releases“](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**Auf dieser Seite:** [Neu in Version 1.50](#new-in-150) · [Funktionen](#what-you-can-do) · [Installation](#download-and-install) · [Systemvoraussetzungen](#system-requirements) · [Steuerung](#controls) · [Leistung](#performance-reaching-60-fps) · [FAQ](#faq) · [Aus Quellcode kompilieren](#building-from-source)

---

<a id="new-in-150"></a>

## Neu in Version 1.50

- **Workshop.** Lade Busse herunter und teile deine erzeugten Linien, direkt in Feditor. Der erste Bus ist ein Geschenk: der King Long XMQ6127G mit Erdgas.
- **Feditor für Android.** Öffne, bearbeite, erstelle und befahre Karten auf dem Handy, mit den OMSI-2-Dateien, die du daraufkopierst.
- **Bessere Straßen und Kreuzungen.** Fahrspuren schließen an, Bordsteine verlaufen gleichmäßiger und viel weniger Mauern stehen quer auf der Fahrbahn. Füge einer fertigen Karte eine Linie hinzu.
- **Lebendige Straßen.** Vögel, Hunde, Laub und Abfall, und viel weniger schwebende Menschen.
- **Hongkong in 3D.** Die echten Gebäude von Open3Dhk in erzeugten Karten, ein Beitrag von KF8311.

<a id="new-in-149"></a>

## Neu in Version 1.49

- **Deine Geschichte auf der Karte.** Laufe, nimm Aufträge am Handy an, bestelle ein Auto oder Motorrad, halte ein Taxi an oder nimm den Bus. Kaufe ein Haus, geh hinein, koche, schlafe und streiche die Zimmer.
- **Bessere erzeugte Straßen.** Jede Straße behält eine gemessene Breite, enge Kurven lassen langen Bussen Platz, und Feditor schlägt Haltebuchten vor: ein Klick genügt.
- **Eigene KI verbinden (MCP).** Sie kann eine Karte, ein Haus oder Details erstellen, Bilder machen und Probefahrten durchführen. Standardmäßig aus, Änderungen warten auf deine Zustimmung.
- **Gemeinsam online spielen (experimentell).** Neuer Sitzungsbildschirm und Handynachrichten. Fehlt dir der Bus des anderen, siehst du seine Form.
- **Karten und Busse umwandeln.** Karten und Busse zwischen OMSI 2 und Proton Bus, in beide Richtungen.

<a id="new-in-148"></a>

## Neu in 1.48

**Eine ganze Stadt mit wenigen Klicks.** Wählen Sie einen Ort oder eine Buslinie aus, und Feditor erstellt daraus Straßen, Gebäude, Bahnhöfe, Geschäfte und Verkehrsmittel aus offenen Daten – für OMSI 2 und den Proton Bus Simulator.

- **U-Bahnen:** Die neuen Pläne zeigen Tunnel, Bahnhöfe, Treppen und Menschen auf dem Bahnsteig, durch die Züge fahren.
- **Bahnhöfe:** Bahnsteige mit Dächern und Namensschildern, ein Bahnhofsgebäude, Bahnübergänge und Fußgängerunterführungen.
- **Läden, Ecken und Tankstellen:** Schaufenster und Markisen nach Ladenart, Tische, Kioske und Briefkästen; Tankstellen mit Zapfsäulen, beleuchtetem Vordach und Preistafel, ohne Markennamen.
- **Straßen:** Breite Alleen werden nicht mehr verengt; Ampeln, Haltestellen und Straßenlaternen sehen aus wie die in den jeweiligen Ländern üblichen, und Straßenbahnmasten stehen nicht mehr mitten auf Kreuzungen.
- **Gelände:** Relief auch außerhalb Europas, Stützmauern, Zäune und Hänge.
- **Später fortfahren:** Falls die Kartenerstellung unterbrochen wird, können Sie beim nächsten Öffnen von Feditor fortfahren. Um eine Karte zu erweitern, ziehen Sie mehrere Bereiche per Drag & Drop oder wählen Sie alle Bereiche mit einer Schaltfläche aus.
- **Assistent (Menü „Werkzeuge“):** Geben Sie „Bäume auf beiden Seiten dieser Straße pflanzen“ oder „Diesen Häuserblock bebauen“ ein, sehen Sie die Änderung auf der Karte und wenden Sie sie an. Funktioniert offline, in Englisch, Spanisch, Portugiesisch und Deutsch.
- **Verbinden Sie eine KI (MCP):** Ein von Ihnen erstelltes KI-Programm kann die Karte analysieren und Änderungen vorschlagen. Es ist standardmäßig deaktiviert, bis Sie es aktivieren, funktioniert nur auf Ihrem PC und jede Änderung muss per „Anwenden“ bestätigt werden, sofern Sie dies nicht anders festlegen. Mit Strg+Z können Sie die Änderungen rückgängig machen.
- **Busmodelle wurden zwischen den Spielen Proton Bus und OMSI konvertiert, und zwar in beide Richtungen:** im Proton-Bus-Fenster unter dem Reiter „Busse“. Die Bildschirme und einige Schaltflächen der einzelnen Busse wurden nicht konvertiert. Bitte fragen Sie den Urheber um Erlaubnis, bevor Sie ein von jemand anderem erstelltes Busmodell veröffentlichen.
- **Fahrzeugpaket (optional):** Jetzt 37 markenfreie Fahrzeuge, darunter Müllwagen, Krankenwagen, Streifenwagen, Taxis und ein Abschleppwagen sowie eine U-Bahn, ein Zug, ein Oberleitungsbus und eine Straßenbahn. Mit der Taste „L“ werden die Scheinwerfer eingeschaltet.
- **Regen und Schnee auf dem Glas:** Tropfen und Schnee auf den Busfenstern, Scheibenwischer, die sie freimachen, Fenster, die beschlagen, und Pfützen, die die Straße spiegeln.
- **Fahrverhalten:** Der Bus sinkt nicht mehr in nicht vorhandene Löcher ein und springt auch nicht mehr beim Laden der Karte. Die Routen werden nach Richtung aufgelistet, wobei die Routenvarianten separat aufgeführt werden.
- **Verkehr:** Autos verschwinden nicht mehr einfach vor einem, sie nehmen Rücksicht auf das Heck von Gelenkbussen, und der Editor friert weniger ein, wenn viele Autos unterwegs sind.
- **Spline-Ersteller:** Erstellen Sie ein Straßen- oder Streckenmodell und betrachten Sie das Ergebnis direkt mit der WASD-Kamera, der Rückgängig- und der Wiederherstellungsfunktion. Texturen von Objekten können vor dem Speichern geändert und angezeigt werden.
- **Zeichen in anderen Alphabeten:** Texte, die nicht der Windows-Sprache entsprechen, werden vollständig gespeichert.
- **Vulkan auf mehr Grafikkarten:** Feditor findet selbstständig die von Ihrer Grafikkarte akzeptierte Version heraus und merkt sie sich.

Nach der Installation des Fahrzeugpakets kopiert Feditor die Fahrzeuge in die Ordner Ihres OMSI 2. Es werden keine Ihrer vorhandenen Dateien überschrieben. Karten, die mit älteren Versionen erstellt wurden, müssen aktualisiert oder neu generiert werden, damit die Änderungen angezeigt werden.

Die Neuigkeiten zu allen früheren Versionen finden Sie in der [englischen README-Datei](README.md#new-in-147).

<a id="what-you-can-do"></a>

## Was Sie tun können

<a id="drive-a-bus-inside-the-editor"></a>

### Fahre einen Bus in den Editor

Wähle einen beliebigen Bus aus deiner OMSI 2-Installation, platziere ihn auf der Karte und fahre ihn – Motor, Getriebe, Sounds, Physik und Skripte sind inklusive. Der Editor bleibt immer aktiv: Wähle eine Spline aus, verschiebe ein Objekt oder ändere die Tageszeit, während der Bus fährt.

- **OMSI-Kameras im Fahrerhaus** vom Bus aus `.bus` (Taste F1: Fahrersitz; Taste F2: Beifahrersitz; Taste F3: Außenansicht; Taste F4: freie Kartenansicht), Kopfdrehung mit der Maus, präziser Zoom wie bei OMSI.
- **Funktionierende Spiegel**, gerendert wie openOMSI.
- **Tag und Nacht**: Scheinwerfer, Innenbeleuchtung und Armaturenbrett leuchten wie im Spiel.
- Anhalten, **F7** drücken , aussteigen und gehen; den Bus wie jedes andere Objekt bewegen; erneut **F7** drücken, um wieder einzusteigen.
- **Automatischer Fahrer**: Lassen Sie die KI Ihren Bus auf seiner Fahrt steuern – Haltestellen, Ampeln und alles andere inklusive.

![Blick vom Busfahrersitz im Verkehr, wobei der linke Außenspiegel die Straße hinter dem Bus zeigt.](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Nachtansicht vom Busfahrersitz">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="Der Bus nachts neben einer beleuchteten Tankstelle">
</p>

<a id="watch-the-traffic-flow"></a>

### Beobachten Sie den Verkehrsfluss

KI-Fahrzeuge und KI-Busse nach Fahrplan steuern die Karte, während der Editor geöffnet ist: Sie sehen sofort, ob eine Kreuzung, eine Fahrspur oder eine Ampelregelung funktioniert. Klicken Sie auf ein KI-Fahrzeug, um es zu untersuchen oder zu entfernen, klicken Sie auf ein geparktes Auto, um dessen Parkplatz auszuwählen, und folgen Sie einem beliebigen Bus nach Fahrplan oder übernehmen Sie ihn.**Tools → AI buses (timetable)** Motorräder, Fahrräder und Elektroroller fahren zwischen ihnen hindurch, und Autos überholen und parken am Straßenrand.

<a id="edit-roads-objects-and-paths"></a>

### Straßen, Objekte und Wege bearbeiten

- **Splines (`.sli`)**: Straßen mit Hilfsmitteln verschieben, drehen, verketten und neu anordnen; Neigung, Überhöhung und Schrägstellung an jedem Ende; siehe die oben eingezeichneten Fahrspuren für Autos und Fußgänger.
- **Objekte (`.sco`)**: Wählen Sie ein beliebiges Objekt aus, um dessen Meshes, Texturen und LODs anzuzeigen; verschieben, drehen, kopieren, alle Kopien gleichzeitig ersetzen, vorgefertigte Objekte platzieren.
- **Pfad-Editor**: Bearbeiten Sie die KI-Pfade eines Objekts direkt vor Ort mit einem Live-Drahtgittermodell; *AA* füllt automatisch die Lücken zwischen den Spuren.
- **Routenpfeile** (**Werkzeuge → Routenpfeile**): Platziere die Pfeile des Spiels entlang einer Route, ändere sie oder entferne sie.
- Kacheln, Gelände, Eingänge, Gleise und Fahrpläne, Bahnhöfe, Signale, Parkplätze; Rückgängig (**Strg+Z**) und Speichern (**Strg+S**) im ursprünglichen OMSI 2-Format.

![Bearbeiten einer Straßenlinie: Gizmo, Fahrstreifenpfeile und die Geometrie der Linie im Seitenbereich](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Ein im Herausgeber ausgewähltes Gebäude">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="Die Gleis- und Fahrplantafel">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Einen Bus live bearbeiten (Werkzeuge → Bus bearbeiten)

Wenn sich ein Bus auf der Karte befindet, öffnen Sie die **Bus** Drücken Sie die Tabulatortaste und passen Sie die Einstellungen während der Laufzeit an:

- **Kameras**: Jede Fahrer-, Beifahrer- und Rückspiegelkamera – Position, Schwenkbereich, Sichtfeld, Gier- und Neigungswinkel. Wählen Sie eine Kamera aus und ändern Sie die Einstellungen durch deren Ansicht.
- **Kollisionsbox** und **Aufhängung**: Größe und Mittelpunkt, Masse, Schwerpunkt, jede Achse (Federn, Dämpfer, Radgröße, Antriebsachse). Die Box, die Kameras und die Räder sind in 3D auf dem Bus dargestellt.
- **Gizmos**: Klicken Sie in 3D (oder in der Liste) auf eine Kamera oder ein Licht und ziehen Sie die entsprechenden X/Y/Z-Pfeile, um es zu bewegen.
- **Fügen Sie** Fahrer-, Beifahrer- und Spiegelkameras sowie **Duplikatleuchten** hinzu (die Kopie wird auf die andere Seite übertragen).
- **Beleuchtung**: Alle Lichter des Modells sind in 3D markiert und zum Testen schaltbar; verschobene und neue Lichter werden `model.cfg` mit einem `.bak`) geschrieben und der Bus wird wieder an seinen ursprünglichen Standort zurückgestellt, um sie anzuzeigen.
- **Neulackierung**: Die Lackierung des Busses wird aus der Liste gewechselt; er wird dann mit der neuen Lackierung wieder eingesetzt.
- Beim Verlassen des Fensters werden Sie gefragt, ob Sie die Datei aktualisieren möchten `.bus`: `.bak` Zuerst wird eine Änderung vorgenommen, die Datei behält ihre Kodierung und Zeilenumbrüche bei, und nur die geänderten Zahlen werden neu geschrieben.

![Bus-Bearbeitungsmodus auf der Karte: Kollisionsbox, Achsen, Kameras und alle Lichter des Modells in 3D markiert.](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Bus-Bearbeitungsmodus: Kameraliste, Kollisionsbox und Aufhängung">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Beim Bearbeiten durch die Fahrerkamera schauen">
</p>

<a id="bus-picker-with-live-preview"></a>

### Busauswahl mit Live-Vorschau

Durchsuchen Sie alle Ihre Busse mit einer 3D-Vorschau, die von openOMSI erstellt wurde, Repaints sind wie im Spiel gruppiert, Gelenkbusse mit beiden Hälften.

![Busauswahl mit 3D-Vorschau und Liste der Neulackierungen](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Gemeinsam Karten erstellen (Koop)

Mehrere Personen bearbeiten **gleichzeitig dieselbe Karte**, jede an ihrem eigenen PC, über LAN oder Internet (automatischer Cloudflare-Tunnel, keine Portweiterleitung). Seitenleiste → **Sitzung** → **Raum erstellen** → **Einladen** → Kopiere den Code; Freunde fügen ihn ein **Mit Code beitreten** Die

<a id="spline-creator-build-your-own-roads"></a>

### Spline-Ersteller (baue deine eigenen Straßen)

Ein separates Werkzeug (**Werkzeuge → Spline-Creator** Um neue `.sli` Straßenprofile von Grund auf oder basierend auf einem bestehenden zu erstellen, zeichnen Sie den Querschnitt in 2D, betrachten Sie die Straße während des Aufbaus in 3D, weisen Sie Texturen, Fahrspuren und Wege zu und verwenden Sie die Höhenführungslinien (Bordstein, Fahrbahn), damit das Profil mit OMSI übereinstimmt. Die Anwendung bleibt auch bei Hunderten von Profilen und hochauflösenden 4K-Texturen (die im Hintergrund geladen werden) flüssig und bietet dunkle, helle und braune Farbschemata.

![Spline-Ersteller: 2D-Querschnitt, 3D-Vorschau und Profilliste](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3D als Referenz

Laden Sie die 3D-Gebäude, Bäume und das Gelände des realen Ortes herunter (ähnlich wie bei Google Earth) und richten Sie sie an der Kachel aus, um beim Kartieren reale Straßen und Gebäude nachzuzeichnen. Deckkraft und Höhe sind anpassbar, die Daten lassen sich mit einem Klick entfernen; es werden keine Daten in die Karte geschrieben.

![Google 3D-Gebäude über Berlin-Spandau, ausgerichtet an den Splines der Karte](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Kartenbrowser und Zusammenführung von Karten

Der Editor öffnet sich direkt im **Kartenbrowser**: Dort werden alle installierten Karten mit Bild, Kachelanzahl und der Information angezeigt, ob sie Weltkoordinaten verwenden. Von dort aus können Sie eine neue Karte anhand der OMSI-Vorlage erstellen oder **zwei Karten zu einer neuen zusammenführen** (**Karten → Karten zusammenführen…** Ziehen und drehen Sie die zweite Karte über eine Kachelvorschau mit Straßen und Schienen, um die Entfernung und die überlappenden Kacheln zu sehen. Wählen Sie die Brückenkacheln (automatisch oder per Klick) aus und gleichen Sie die Höhen an. Objekte, Splines, Gelände, Einstiegspunkte, Linien, Touren, Fahrten und Haltestellen werden zusammengeführt; die Originalkarten bleiben unverändert.

![Der Kartenbrowser: alle installierten Karten sowie die Funktionen „Karte erstellen“ und „Karten zusammenführen“.](docs/assets/screens/map-browser.jpg)

![Karten zusammenführen: Die zweite Karte wird neben die erste gezogen und gedreht, Brückenkacheln und Höhenregler werden verbunden.](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### Und mehr

- **Gehmodus** (**F7**): Karte erkunden. **Strg+F7:** Bearbeitungen zu Fuß mit Fadenkreuz.
- **Einrasten mit Strg+Alt** beim Bewegen (G): Das Objekt oder die Spline rastet am nächstgelegenen 3D-Scheitelpunkt, der Kante oder Fläche ein.
- **Richten Sie die Kurve an der darunterliegenden Spline aus** und **passen Sie sie an die darunterliegende Oberfläche an**, wenn die Splines über Brücken oder anderen Straßen verlaufen.
- **Auch für klassische Karten: Luftbild** und Google 3D. Der Redakteur fragt beim ersten Aufruf, wo sich die Karte befindet.
- **Map Packer**: Komprimiert eine Karte mit allem, was dazu gehört, optional mit Auslassung des Basisspiels und der Steam-DLCs.
- **Spline-Ersteller** mit 3D-Vorschau, `.o3d` Mesh-Editor, SLI → `.sco` Bake.
- **DirectX 12, Vulkan oder OpenGL** sowie ein **Laptop-Modus** für 2-Kern-/4-GB-PCs.
- **Nasse Straßen**: Bei Regen werden Asphalt, Kopfsteinpflaster und Gehwege dunkler und spiegeln den Himmel, die Sonne und die Straßenlaternen wider; sie trocknen langsam, wenn der Regen aufhört.
- **Street View** direkt im Editor.
- Himmel, Wetter, Jahreszeiten, Nebel und Kaskadenschatten; **automatische Aktualisierung**.

![Das Menü „Tools“](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Warum Feditor?

| | Feditor OMSI 2 | Original OMSI 2 Editor |
|---|---|---|
| Preis | **Kostenlos** | Es ist im Spiel enthalten. |
| Einen Bus fahren und gleichzeitig bearbeiten | **Ja**, openOMSI-Simulation, Fahrersitzkameras, Spiegel | Nein (nur im Spiel). |
| KI-Verkehr während der Bearbeitung | **Ja**: Autos, geparkte Autos, Busse nach Fahrplan | Nein |
| Grafiken | DirectX 12, Vulkan oder OpenGL; kaskadierte Schatten, MSAA, SMAA, Nebel, Himmel und Tageszeit | DirectX 9 |
| Billige Laptops | **Laptop-Modus**: Zielwert 60 fps auf einem PC mit 2 Kernen / 4 GB RAM. | — |
| Leistung | Multithread-Streaming, 60 fps Zielvorgabe mit mehreren Kacheln im Sichtfeld | Einzelner Thread |
| Kooperatives Bearbeiten | **Ja** (LAN oder Internet) | Nein |
| Karte zu Fuß erkunden / bearbeiten | Ja | Nein |
| Packen Sie eine Karte mit ihren Abhängigkeiten | Ja, ohne Basisspiel-/DLC-Inhalte | Nein |
| Open Source | Ja (AGPL-3.0) | Nein |

<a id="download-and-install"></a>

## Herunterladen und installieren

1. `Feditor-<version>.zip` Aus **[den Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** (nicht "Quellcode") herunterladen.
2. Entpacken Sie die Datei in einen Ordner, in den Sie schreiben können, z. B. `C:\Games\Feditor` (vermeiden `Program Files`).
3. Laufen **`omsi_f4_viewer.exe`**.

Es ist keine weitere Installation erforderlich: Die ZIP-Datei enthält die Visual C++-Laufzeitumgebung, Shader, Schriftarten, den Spline-Creator und den Map-Packer mit jeweils eigener Python-Bibliothek. Ihre OMSI 2-Installation bleibt unverändert, bis Sie eine Karte speichern.

Wenn Windows SmartScreen die Meldung "Windows hat Ihren PC geschützt" anzeigt, klicken Sie auf **Weitere Informationen → Trotzdem ausführen** (dies geschieht bei jedem neuen Programm, das nicht mit einem kostenpflichtigen Zertifikat signiert ist).

<a id="first-start"></a>

### Erster Start

1. Wählen Sie Ihren **OMSI 2-Ordner** (den mit `Omsi.exe`). Er wird gespeichert.
2. Wähle eine **Karte** und einen **Einstiegspunkt**.
3. Wählen Sie **„Bearbeiten“** oder **„Nur anzeigen“**. Speichern Sie mit **Strg+S**.

Tipp: Bevor Sie eine Karte bearbeiten, die Ihnen wichtig ist, kopieren Sie deren Ordner nach `OMSI 2\maps`.

<a id="system-requirements"></a>

## Systemvoraussetzungen

> [!IMPORTANT]
> **Feditor läuft auch auf leistungsschwächeren PCs.** Es wurde für einen Laptop mit Dual-Core-Prozessor, 4 GB RAM und integrierter Grafikkarte (AMD A6-9220C / Radeon R5) entwickelt und simuliert. Auf solchen PCs schaltet es automatisch in **den Laptop-Modus.**

| | **Minimum** (Laptop-Modus) | **Empfohlen** | **Ideal** (große Karten, Autofahren, Koop-Modus) |
|---|---|---|---|
| **OS** | Windows 10 64-Bit | Windows 10 / 11 64-Bit | Windows 11 64-Bit |
| **CPU** | 2 Kerne, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 Kerne (Ryzen 3 / Core i3 8. Generation) | 6 oder mehr Kerne (Ryzen 5 / Core i5) |
| **RAM** | 4 GB | 8 GB | 16 GB |
| **GPU** | Integriert mit DirectX 11-Treiber oder OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 oder besser |
| **VRAM** | Geteilt | 1 GB | 4 GB |
| **Disk** | 350 MB frei + Ihr OMSI 2 | SSD | SSD |
| **Bildschirm** | 1366×768 | 1920×1080 | 1920×1080 oder mehr |
| **Erwartete Leistung** | ~60 Bilder pro Sekunde bei einer Sichtweite von 300 m, keine Schatten | 60 Bilder pro Sekunde mit Schatten, Sichtweite 1–2 km | Über 60 fps mit allen Einstellungen |

- **OMSI 2** muss installiert sein (Steam oder eine andere Edition): Es sind keine OMSI 2-Dateien enthalten.
- **Grafik-Backends** – Feditor wählt automatisch eines aus und versucht bei einem Fehler das nächste: **DirectX 12** (beliebige DirectX-11-kompatible GPU: NVIDIA GTX 400+, AMD HD 7000/RX, Intel HD 4400+) → **Vulkan** (vkd3d-proton, Vulkan-Treiber 1.1 oder neuer) → **OpenGL 3.3+** → **WARP** (Software, keine GPU erforderlich). Um ein bestimmtes Backend zu erzwingen, verwenden Sie die entsprechende Option.**Grafik** Liste im Launcher oder diese Option: `--gfx d3d12|vulkan|opengl|warp`.
- **Der Laptop-Modus** wird bei ≤ 2 Kernen oder ≤ 4,5 GB RAM aktiviert `FEDITOR_PERF=laptop`: keine Schatten, 256-px-Texturen, Sichtradius bis zu 300 m, 3D-Darstellung mit 75 % Auflösung und scharfer Benutzeroberfläche. Alle nachfolgenden Änderungen bleiben erhalten. Die Mindestanforderungen basieren auf einer Simulation (Vega 11 auf 2 Kerne beschränkt), nicht auf einem realen A6: siehe [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- Internet wird nur für den Koop-Modus über das Internet, Google 3D und die Update-Prüfung benötigt.

<a id="controls"></a>

## Steuerelemente

| Aktion | Tastatur / Maus |
|---|---|
| Drehen Sie die Kamera | Mittlere Taste (Rad drücken) + ziehen |
| Zoom | Rechte Maustaste + nach oben/unten ziehen |
| Gehe zu einem Punkt | Rechtsklick auf den Boden |
| Auswählen | Linksklick |
| Verschieben Sie einen Knoten/ein Objekt | **G** oder die Gizmo-Pfeile |
| Rückgängig / Speichern | **Strg+Z** / **Strg+S** |
| Busansichten | **F1** Fahreransicht · **F2** Ansicht des Passagiers · **F3** Außenansicht · **F4** Kartenansicht · **Leertaste** Standardkamera |
| Die Wege während der Fahrt ausblenden | **Umschalt+F3** |
| Gehmodus | **F7** |
| Bearbeiten zu Fuß | **Strg+F7** |
| Telefon im Story-Modus | **Strg+T** |
| Alle Tastenkombinationen | **Werkzeuge → Tastenkürzel…** |

<a id="performance-reaching-60-fps"></a>

## Leistung: Erreichen von 60 Bildern pro Sekunde

Wählen Sie eine niedrigere Qualität in **Einstellungen → Grafik** Es verändert alles auf einmal ([Tabelle](README.md#one-settings-window)). Zur Feinabstimmung, in **Einstellungen → Entfernung und Laden** Verringern Sie den **Kachelradius** (1–2 zum Bearbeiten, 3–4 zum Fahren) und erhöhen Sie die **minimale Bildschirmgröße**; in **Einstellungen → Grafik** Verringern Sie die **Renderauflösung** und die **Schattendistanz** und verwenden Sie bei Grafikkarten mit wenig Videospeicher das **Texturlimit von 256 Pixeln . Weniger KI-Fahrzeuge helfen ebenfalls (****Einstellungen → Verkehr und Bus**).

<a id="auto-update"></a>

## Automatische Aktualisierung

Beim Start prüft Feditor auf GitHub, ob eine neue Version verfügbar ist. Falls ja, werden Sie aufgefordert, diese vor dem Start zu installieren (bei keiner Internetverbindung oder falls die Installation fehlschlägt, öffnet sich das Programm trotzdem): Feditor lädt die Dateien herunter, ersetzt sie und startet neu. Ihre Einstellungen und Karten bleiben erhalten. Um die Prüfung zu deaktivieren `FEDITOR_NO_UPDATE_CHECK=1`, setzen Sie …

<a id="user-counter"></a>

### Benutzerzähler

Seit Version 1.41 lädt Feditor beim ersten Öffnen mit Internetverbindung eine kleine Textdatei aus diesem Repository herunter – einmal pro Windows-Nutzer. GitHub zeigt die Anzahl der Downloads an und gibt so Aufschluss über die Nutzerzahl. Es wird keine Kennung erstellt und es werden keine Informationen über Sie, Ihren PC oder Ihre Karten übermittelt. GitHub sieht lediglich Ihre IP-Adresse, wie auch bei der Suche nach Updates. Um nicht in die Zählung aufgenommen zu werden, setzen Sie die entsprechende Umgebungsvariable `FEDITOR_NO_COUNT=1` vor dem ersten Öffnen.

<a id="faq"></a>

## FAQ

**Ist es kostenlos?** Ja – kostenlos, werbefrei, kein Konto erforderlich, Open Source (AGPL-3.0). Es gibt keine kostenpflichtige Version.

**Benötige ich OMSI 2?** Ja, Feditor erkennt Ihre OMSI-2-Installation. Es enthält oder lädt jedoch keine OMSI-Inhalte herunter.

**Funktionieren bearbeitete Karten noch in OMSI 2?** Ja, Feditor speichert die Originalformate (`.map`, `.sli`, `.sco`, `global.cfg`…).

**Ersetzt es den OMSI 2-Editor?** Es ergänzt ihn: Man kann beide auf derselben Karte verwenden.

**Läuft es auf meinem alten Laptop?** Wahrscheinlich: Siehe [Systemvoraussetzungen](#system-requirements). Der Laptop-Modus schaltet sich bei PCs mit 2 Kernen und 4 GB RAM automatisch ein.

**Linux/Mac?** Offiziell nicht (nur Windows). Unter Linux läuft es möglicherweise mit Proton/Wine + VKD3D, aber ohne Gewähr.

**Meine Grafikkarte unterstützt kein DirectX 12.**`omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp` Grafikkarten der DirectX-11-Klasse funktionieren. Falls DirectX 12 nicht funktioniert, startet Feditor mit Vulkan, dann mit OpenGL und schließlich mit WARP neu. Sie können eine der beiden Optionen mit den Befehlen `, `FEDITOR_GFX`` oder einem `` `gfx_backend.txt` neben der .exe-Datei erzwingen.

**Enthält es einen Virus?** Nein. Der gesamte Quellcode ist hier enthalten und wurde daraus erstellt. Manche Antivirenprogramme misstrauen neuen, unsignierten Programmen; Sie können die ZIP-Datei auf [VirusTotal](https://www.virustotal.com/) überprüfen.

<a id="common-problems"></a>

## Häufige Probleme

| Problem | Korrigieren |
|---|---|
| Startet nicht / schließt sich sofort | Entpacken Sie **alle Dateien** (führen Sie das Programm nicht direkt aus der ZIP-Datei aus) in einen Ordner, in den Sie schreiben können. Überprüfen Sie `logfile.log` das Kontrollkästchen `crash_report.txt` neben der EXE-Datei. |
| Fragt jedes Mal nach dem OMSI 2-Ordner | Der Ordner des Editors muss beschreibbar sein (nicht in `Program Files`). |
| Graue Objekte | Die Textur wird noch geladen: Bitte warten Sie einige Sekunden. |
| Niedrige Bildrate | Siehe [Leistungseinstellungen](#performance-reaching-60-fps) und aktualisieren Sie Ihre GPU-Treiber. |
| Ein Freund kann nicht teilnehmen | Verwenden **Online (internet)** Wenn Sie sich nicht im selben Netzwerk befinden, müssen beide den Netzwerkzugriff erlauben. |

Einen Fehler gefunden? Melden Sie [ihn](https://github.com/FelixAyram/Feditor-OMSI-2/issues) bei [ `logfile.log` Name des Anbieters] und, falls vorhanden, bei [Name des Anbieters `crash_report.txt`].

<a id="building-from-source"></a>

## Kompilieren aus dem Quellcode

Sie benötigen Visual Studio 2022 (oder Build Tools) mit der Option „Desktopentwicklung mit C++“, [CMake](https://cmake.org/) 3.24+, [vcpkg](https://github.com/microsoft/vcpkg) (x64-Windows) mit den folgenden Paketen: [ Paketname 1] `glfw3` und [Paketname 2] `imgui[glfw-binding,dx12-binding,win32-binding]`. Außerdem benötigen Sie [Rust](https://rustup.rs/) zum Kompilieren von openOMSI. Für eine Release-ZIP-Datei: Python 3 mit [Paketname 3] `pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` Wendet die Änderungen von Feditor auf openOMSI an (`patches/openOMSI-feditor.patch` siehe [patches/README.md](patches/README.md)); die ohne diese Änderungen erstellte DLL steuert den KI-Datenverkehr anders. Das Programm landet in `build\Release\omsi_f4_viewer.exe`. Für eine Release-Version führen Sie aus `build_tools.ps1`, dann `package_release.ps1` (erstellt `dist\Feditor-<version>.zip`).

<a id="the-story-behind-feditor"></a>

## Die Geschichte hinter Feditor

Ich bin **Felix**, aus **Argentinien**.

OMSI hat mich einen Großteil meines Lebens begleitet. In schwierigen Momenten, wenn ich mich ins Fahrerhaus setzte, nachts im Regen fuhr und an jedem Halt anhielt, half mir das, den Kopf freizubekommen und durchzuatmen. Es war für mich nie „nur ein Spiel“, sondern ein Ort, zu dem ich immer wieder zurückkehren konnte.

Und während ich Auto fuhr, hatte ich immer denselben Wunsch: **meine eigenen Karten zu erstellen**. Die Straßen meiner Stadt, die Linien, die ich auswendig kenne. Aber Karten für OMSI zu erstellen ist schwierig – der offizielle Editor ist veraltet, langsam, und man kann seine Kreationen nicht testen, ohne ihn zu schließen und das Spiel neu zu starten. Viele geben mit tollen Ideen auf, bevor sie auch nur die erste Straße fertiggestellt haben.

**Feditor ist mein Beitrag zu dem, was OMSI mir gegeben hat**: ein Werkzeug, das das Erstellen von Karten einfacher, schneller und unterhaltsamer macht – für jeden, vom Anfänger bis zum erfahrenen Kartenersteller, der uns schon so viel gegeben hat. Wenn es auch nur einer weiteren Person hilft, ihre Traumkarte zu verwirklichen, hat es sich gelohnt.

<a id="thanks-and-inspiration"></a>

## Danke und Inspiration

- **[nEditor](https://neditor.eu/en)** von **mmiki26** – ein moderner Karteneditor für OMSI 2 und **meine größte Inspiration**. Ich bewundere die Arbeit dahinter sehr: nEditor hat bewiesen, dass OMSI-Mapping wieder modern sein kann. Wenn ihr nach Karteneditoren für OMSI 2 sucht, solltet ihr euch nEditor unbedingt ansehen. Feditor ist ein unabhängiges Projekt und steht in keiner Verbindung zu nEditor.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt und Rüdiger Hülsmann) – für die Entwicklung von OMSI und dafür, dass sie es so viele Jahre lang für Modifikationen offen gehalten haben.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** – der freie und offene Simulator für OMSI 2 Busse und Karten.
- **[openMapper](https://github.com/turbo-devv/openMapper)** – ein einfacher, offener Karteneditor für openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** – ein auf openMapper basierender Editor mit vielen Ideen für die Straßen von Buenos Aires.
- **Die Blender- und Tools-Community**, die es Tausenden von Menschen ermöglichte, Inhalte zu erstellen: **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, Import/Export von `.o3d`, `.sco` und `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), der **O3D Model Exporter** von **MichauSto** und **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- **Alle Kartenersteller, Modder, Repainter und Tester** der OMSI-Community (OMSI WebDisk, strefa-omsi, Steam Workshop, die spanischsprachige Community und viele mehr): Ihr seid der Grund, warum OMSI noch lebt.

<a id="support-feditor"></a>

## Feditor unterstützen

Feditor ist und bleibt kostenlos. Wenn es Ihnen stundenlange Arbeit erspart und Sie mich bei der Weiterentwicklung unterstützen möchten:

- **Cafecito (Argentinien, in Pesos):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (aus anderen Ländern):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/Feditor OMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [In der Binance-App öffnen](https://app.binance.com/uni-qr/Um8uXgfH) oder den ersten Code scannen
- **USDT, nur im BNB Smart Chain (BEP20) Netzwerk:** `0xad7f264961124e760a873b073956458adb279020` (zweiter Code). Über andere Netzwerke gesendete Coins können verloren gehen.

<img src="docs/assets/donate-binance.png" width="160" alt="Binance QR-Code"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 Adress-QR-Code">

Spenden sind freiwillig und schalten keine Vorteile frei: Jeder erhält denselben Editor. Vielen Dank!

<a id="contact-and-suggestions"></a>

## Kontakt und Vorschläge

Ideen, Vorschläge, eine Funktion, die Ihnen fehlt, oder einfach nur ein Gruß – ich lese alles:

- **Discord:** [Tritt dem Feditor-Server bei](https://discord.gg/9TWQfXzUXG) – Ankündigungen, Hilfe, Vorschläge und deine Karten
- **OMSI WebDisk:** [Feditor-Seite](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **E-Mail:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (auch im Herausgeber:**Hilfe → Vorschläge und Kontakt**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Fehler:** Bitte erstellen Sie ein [Ticket](https://github.com/FelixAyram/Feditor-OMSI-2/issues) mit `logfile.log` Anhang.

Wenn Ihnen Feditor nützlich ist, hilft ein Stern auf GitHub dabei, dass mehr Mitglieder der OMSI-Community es finden.

Die Fahrzeuge im Verkehrsmodell basieren auf Modellen von [Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), die für Feditor modifiziert wurden; die vollständige Liste befindet sich in `assets/own_cars/creditos.txt`.

<a id="license"></a>

## Lizenz

**Name, Logo und Urhebervermerk** sind dem Autor vorbehalten. Der Autor bittet Sie, sich vor der Wiederverwendung des Codes oder seiner Logik mit ihm in Verbindung zu setzen: siehe `NOTICE.md` und `AGENTS.md`.

Feditor ist **freie Software** unter der **GNU Affero General Public License v3.0** (siehe [Link einfügen `LICENSE`]). Es verwendet openOMSI (AGPL-3.0) als Submodul; Komponenten von Drittanbietern und deren Lizenzen sind in [Link einfügen] aufgeführt `NOTICE.md`.

OMSI und OMSI 2 sind Marken von MR Software / Aerosoft. Feditor ist ein unabhängiges Community-Projekt und steht in keiner Verbindung zu diesen Unternehmen und wird von ihnen auch nicht unterstützt.

<div align="center">

Hergestellt in Argentinien von **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))

[Website](https://felixayram.github.io/Feditor-OMSI-2/) · [Downloads](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Probleme](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

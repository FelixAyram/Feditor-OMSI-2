<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor logo" width="96">

# Feditor OMSI 2

**Edit an OMSI 2 map and drive a bus through it, at the same time.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

**English** · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Download for Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/en/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Video: how to download and install Feditor" width="640"></a>

**[▶ Video: how to download and install Feditor](https://felixayram.github.io/Feditor-OMSI-2/en/#video)**

[Website](https://felixayram.github.io/Feditor-OMSI-2/en/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Guides](https://felixayram.github.io/Feditor-OMSI-2/en/#guides) · [Report a bug](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Support](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="The Feditor window: an OMSI 2 city in the 3D view with the editing panels around it" width="100%">

</div>

<div align="center">

### Help keep Feditor getting better, for everyone ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor is free and open source, and it stays that way. If it saves you hours, a coffee keeps the work going. [Other ways to help](#support-feditor)

**Monthly goal: 100 USD for Feditor's AI.** Feditor was my dream, and it's free for everyone, always. I make it on my own with the help of an AI that costs me 100 USD a month. If 20 people give 5, the month is covered. If you can't, show your map and say what you made it with: that helps just as much ❤️

<a id="top-supporters"></a>

### Top Supporters

Thank you for keeping Feditor going:

| | Supporter | Amount | Project / web |
|:---:|:---|---:|:---:|
| 🥇 | **Felix's mum** ❤️<br><sub>for Claude Max haha, Christmas 2026</sub> | **100 USD** | None |
| 🥈 | **Hristofor**<br><sub>on Ko-fi</sub> | **5 USD** | None |

</div>

> **New: convert maps between OMSI 2 and Proton Bus, both ways.** Take your OMSI map to Proton Bus Simulator with its streets, lines, stops, people and traffic, or bring a Proton map to OMSI and edit its terrain. [See what is new](#new-in-146)

Feditor is a free, open-source map editor for OMSI 2. It opens your maps as they are and saves them back in the
original formats. While the editor is open you can spawn a bus from your installation and drive it:
move a road and drive over it a second later.

No ads, no accounts, no paid edition. You need Windows 10 or 11 and your own copy of OMSI 2. The only official download
is the [Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases) page.

**On this page:** [New in 1.50](#new-in-150) · [What you can do](#what-you-can-do) · [Install](#download-and-install) ·
[Requirements](#system-requirements) · [Controls](#controls) · [Performance](#performance-reaching-60-fps) · [FAQ](#faq) ·
[Build](#building-from-source)

---

## New in 1.50

**Workshop, Feditor for Android and better streets.** Download buses and share your lines from inside Feditor, and take your maps to your phone.

- **Workshop:** in the top bar. Download buses with one click and share the lines you generate so that others can make them on their PC. The first bus is a gift from me: the natural gas **King Long XMQ6127G**, with lines 65, 151, 109 and 64 of Buenos Aires. It was made with the help of AI.
- **Feditor for Android:** open, edit, create and drive maps on your phone. It is a separate file, `Feditor-1.50-android.apk`, for Android 5 and later. It brings no OMSI 2 files: copy yours to `Download/Feditor`.
- **Streets and junctions:** lanes join much better: in three test maps, breaks between stretches went from 1113 down to 60. Kerbs have fewer zigzags and far fewer walls stand across the street. Terminals and streets are kept clear of buildings.
- **Add a line to a map you already made,** without touching what it had. It may skip stops where the map has no pole, or leave a street unjoined at the edge. You can also delete several tiles at once and select every line.
- **Streets with life:** birds, dogs, leaves and litter, and more natural treetops.
- **Hong Kong in 3D:** the real buildings of the Hong Kong Government (Open3Dhk, https://3d.map.gov.hk/) in generated maps. Contributed by **KF8311**. The data has to be downloaded separately.
- **Export maps to ETS2 and BeamNG (experimental):** for personal use. ETS2 needs SCS's Conversion Tools.
- **More lines in the list:** X93 in Scarborough, 24 of Transpora and several in Istanbul, with a notice when the route is not official.

**Fixes:** far fewer people floating, version 3 `.o3d` objects that were not shown (thanks, Sebbie Johal), cliffs where the height of the ground was missing, far hills cut against the sky, and the tram branches in Blackpool.

**Good to know:** the distance is now one tile and 500 metres for everybody; raise it in Settings → Distance and loading. Maps already made have to be generated again to show the new streets. The first start after updating may take some 20 seconds.

## New in 1.49

**Your story on the map.** The Drive button now leaves you on foot, with a phone: you ask for jobs, cars, rides and buses, and go back home.

- **Story mode:** choose where to appear and who you are. Driver jobs, errands, a garage, fuel, hunger and sleep, with your progress saved.
- **Rides:** ask for a car or a motorbike on the phone, hail a taxi in the street, or see which line leaves you close, where it stops and how far you have to walk.
- **Homes you can enter:** buy outright or in instalments, open the door, cook, sleep and paint the rooms. You can also sell the home or let it.
- **Bus bays:** Feditor looks at the photo of each stop and suggests where there is one. Accept it or mark another with a click, and the street widens there.
- **Generated streets:** each street keeps one measured width, tight bends let a 12-metre bus through and terminals have two lanes. There are lorries at depots and ambulances at hospitals.
- **Connect an AI (MCP):** now 45 tools. Your AI can make a map, a house from its measurements or details for an object, take pictures and run a test drive. It is off by default, only works inside your PC, and changes wait for your "Apply".
- **Play online (experimental):** new session screen, phone messages and smoother movement. If you lack the other person's bus, you see its shape. Up to 8 people. Between two homes over the internet it has not been tested yet.
- **Traffic:** cars slow down before water and the tow truck takes broken-down ones away.
- **European timetables:** besides GTFS, routes and timetables in NeTEx format can be imported.
- **Convert between Proton Bus and OMSI 2:** maps and buses, both ways, from "Convert maps and buses", on the screen where you create or choose a map. Proton buses converted with 1.48 have to be converted again.

Maps made with earlier versions have to be updated or generated again to show the new streets.

## New in 1.48

**A whole city in a few clicks.** Choose a place or a bus line and Feditor builds its streets, buildings, stations, shops and transport from open data, for OMSI 2 and for Proton Bus Simulator.

| ![Adrogué station, Buenos Aires, generated](docs/assets/screens/148-adrogue-estacion.jpg) | ![Adrogué level crossing, generated](docs/assets/screens/148-adrogue-paso-a-nivel.jpg) |
|---|---|
| ![The Blackpool seafront with its tramway, generated](docs/assets/screens/148-blackpool-costa.jpg) | ![A Buenos Aires avenue with its traffic lights, generated](docs/assets/screens/148-patricios-semaforos.jpg) |

- **Underground railways:** new maps have their tunnels, stations, stairs and people on the platform, with trains running through.
- **Railway stations:** platforms with roofs and name boards, a station building, level crossings and pedestrian subways.
- **Shops, corners and filling stations:** shop windows and awnings by trade, tables, kiosks and letterboxes; filling stations with pumps, a lit canopy and a price board, without brands.
- **Streets:** wide avenues are no longer drawn narrow; traffic lights, stops and street lamps follow the country, and tram poles no longer stand in the middle of a junction.
- **Ground:** relief outside Europe too, retaining walls, fences and slopes.
- **Carry on later:** if making a map is cut short, you can go on with it the next time you open Feditor. When you extend a map, drag to tick several areas, or tick them all with a button.
- **Assistant (Tools menu):** write "put trees on both sides of this street" or "fill this block with houses", see the change on the map and apply it. It works without internet, in English, Spanish, Portuguese and German.
- **Connect an AI (MCP):** an AI program of your own can look at the map and propose changes. It is off until you switch it on, only works inside your PC, and every change waits for your "Apply" unless you allow otherwise. One Ctrl+Z takes it back.
- **Buses between Proton Bus and OMSI, both ways:** in the Proton Bus window, "Buses" tab. The screens and some buttons of each bus do not pass. Ask the author before you share somebody else's bus.
- **Vehicle pack (optional):** now 37 unbranded vehicles, with refuse lorries, ambulances, patrol cars, taxis and a tow truck, plus an underground train, a train, a trolleybus and a bus-tram. The L key turns the headlights on.
- **Rain and snow on the glass:** drops and snow on the bus windows, wipers that clear them, panes that mist over, and puddles that reflect the street.
- **Driving:** the bus no longer sinks into holes that are not there nor jumps while the map loads, and routes are listed by direction, with the branches apart.
- **Traffic:** cars no longer vanish in front of you, they respect the tail of articulated buses, and the editor halts less when there are many.
- **Spline creator:** model a street or a track while you look at the result, with a WASD camera, undo and redo. Textures of an object can be changed and seen before saving.
- **Signs in other alphabets:** texts that do not fit the language of Windows are saved whole.
- **Vulkan on more cards:** Feditor finds by itself the version your card accepts and remembers it.

With the vehicle pack installed, Feditor copies its vehicles into the folders of your OMSI 2. It does not replace anything of yours. Maps made with earlier versions have to be updated or generated again to show the changes.

## New in 1.47

- **Drive:** a button at the top to play instead of edit. Choose on foot, by car, with a job or on a line, and Escape opens the pause menu.
- **New phone:** a home screen, apps, light and dark modes and its own soft sounds (Ctrl+T).
- **Vehicle pack (optional):** a separate download from the Traffic button. 30 unbranded cars with an interior, a driver and doors that open when they park, and you can drive them too. They replace the map's traffic cars, or mix with them.
- **People:** when hit they fall with a loose body and get up afterwards. People, cars and trains move more smoothly.
- **Rain on the streets:** water runs to the kerb, forms puddles and, if you turn it on, floods the street. Wheels push it aside and deep water slows the bus.
- **Left-hand traffic:** on maps of the UK, Hong Kong and others, people wait and board on their own side. Existing maps are fixed when you update them.
- **Stations and terminals:** new maps have railway platforms, the inner roads of bus terminals and tram stops, and tracks cross on their bridges.
- **Junctions and lanes:** avenues with side streets keep their curve, bus lanes also appear in the middle of the road, and traffic lights with no room on the corner are placed nearby.
- **Places of their own:** large railway terminals have a front, towers and a glass hall; small stations, bus stations and the red stops of Asturias have their own model, and Blackpool its tower, its arch and its lights.
- **Buildings with missing walls:** models with their faces inside out, like some of Hong Kong, are whole in the editor. In OMSI the walls will still be missing: the log says which ones they are.
- **Editor:** turning an object attached to another from the panel now works, there are buttons to tick all lines or none, and "Drive" on every map in the list, other people's too.
- **Buildings:** houses are no longer made up over stations, building sites and tracks, and a building with a car park ramp no longer disappears.
- **Tunnels and heights:** tunnels under a hill have their roof, and heights are used even when Windows does not let them be saved to disk.
- **Letters of other countries:** street and stop names no longer come out as "???". Maps that already have them have to be generated again. Emoji are not shown yet, Hindi comes out as separate letters, and Arabic and Hebrew read backwards in some windows.
- **OpenGL:** it no longer closes when you open a map.
- **Drive trains:** paste the link of an OpenStreetMap rail route in the line step, with the station it leaves from and the one it goes to, and Feditor makes the map with its tracks, stations, timetable and way back. The installed `.zug` files are in the bus list under "Trains": they follow the rails and stop at the stations. The signals are only scenery for now, and stretches in tunnels are laid at ground level.
- **Railways that look like railways:** generated maps with tracks now have real switches (long sleepers, blades, frog, motor and lantern), overhead wires on their masts where OpenStreetMap says the line has them, telegraph poles where it does not, signals, and crosses with barriers where a street crosses.
- **Trains on their rails:** the wheels knock over every joint, louder and faster with weight and speed, each coach sways on its own springs, and tight bends taken fast squeal and spark. The minimap shows the train's way.
- **Traffic with character:** some drivers are patient, others hurry and use the horn more. They see a vehicle in their way sooner, steer round it, and back up if there is no other way out or you toot twice. Some motorbikes and bicycles run red lights.
- **People on foot:** they step back or hurry at a horn, run instead of walking fast, sometimes wave you on at the kerb, and thank the driver who lets them cross.
- **Story mode (menu Historia, off until you switch it on):** work as a driver with a car, a motorbike, a bicycle, a van or a bus. Everything is done on a phone (**Ctrl+T**):
  - **Orders:** see the rides, food and parcels wanted nearby, accept one and follow the navigator. Each kind of work has its own stars, experience and steps, up to Black, which pay more and go further.
  - **Bus lines:** see the lines that want a driver, with the route's length, the pay and the condition of the bus. Get to the first stop on your own or by ordering a ride; the bus waits for you there. Work for the company for a daily wage that goes up when you drive well, or use your own bus.
  - **Vehicles:** start with a worn-out rented one and buy your own from those installed in OMSI. They use fuel or battery and wear out: weak engine, slow brakes, noisy gearbox, a soft tyre, dirt. Service stations fill, inflate, wash and repair.
  - **Homes:** pick a first home and buy better ones around the map. Sleep, eat, charge and keep two vehicles in the garage. Hunger, energy and sleep matter.
  - **Kindness:** let people cross and help them, and you get more tips and more bus jobs.
  - **Saving:** the game saves itself with backup copies, and you can keep several games by name
- **Passengers who talk to you:** they ask whether you go to their stop, which line it is, whether they may get off at the front, or for the ramp. Answer with the buttons or Ctrl+1 to Ctrl+4. There are wheelchairs, prams, babies in arms, blind and heavier people, and the seats go first to those who need them.
- **They feel your driving:** they hold on, sway, complain and may fall when you brake or turn hard. Riders and pedestrians who are hit fall and get up again, and the driver who hit them gets out to look.
- **Long-distance coaches:** in "Draw your own line", two points in a row may be hundreds of kilometres apart. The road between them comes from the public OSRM servers, with OpenStreetMap data. Such a trip does not fit in one map: it is made in stages.
- **Bridges and tunnels:** in new maps, motorways and raised streets climb their ramps on pillars, and tunnels and underpasses run below ground with their mouth and roof. Streets of different levels no longer cross each other.
- **Buildings all over the world:** where neither OpenStreetMap nor the other sources have houses, or their height is missing, the GlobalBuildingAtlas of the Technical University of Munich is used (CC BY-NC 4.0: non-commercial use).
- **Objects from your photos:** in Tools, "Create an object from your photos" makes a building or a sign with the measurements and photos you choose, ready to place. Use your own or freely usable photos.
- **Crossings:** dirt streets and alleys no longer get made-up zebras, stop lines or yellow ramps, and two crossings close together no longer melt into one patch of asphalt.
- **Trees:** gardens and tree-lined streets have their trees even where the map does not mark them one by one. The aerial photo reader now recognises dark crowns, and gardens and fields get grass and earth instead of concrete.
- **Steering wheel:** once it is set up, you drive with it from the start. A separate shifter, pedals or handbrake no longer moves the mouse.
- **Where the bus starts:** in new maps it starts at the stop, not a few metres past it.
- **Loading:** the object search waits until the map has loaded, so they do not fight over the disk.
- **If the graphics card resets:** Feditor keeps what you were doing and opens again by itself instead of freezing.

Maps made with earlier versions have to be updated or generated again to show the changes to streets and buildings.

## New in 1.46

- **Measured heights and buildings:** where the country publishes its surveys, new maps use its own ground heights (Mapterhorn; most of Europe, the United States, Japan and others) and the real outline and height of each building: Hong Kong, the Netherlands, France, Estonia, New York, Japan's PLATEAU cities and, in Germany, North Rhine-Westphalia, Bavaria, Rhineland-Palatinate, Berlin and Brandenburg. Everywhere else it goes on as before, with the world's 30 m heights. For any other city in awesome-citygml, leave its file in the folder that "Your own CityGML buildings" opens. Buenos Aires (every volume of the city, 168 MB downloaded once) and São Paulo use each building's measured height too.
- **Real building textures:** Japan's PLATEAU publishes many of its buildings photographed from the air. Feditor tells you when the area has them, downloads them and places those buildings with their own shape and fronts. For other cities that publish them, leave the CityGML file with its images in the same folder. It can be turned off.
- **Merging maps:** the message that the maps are too far apart to join the ground no longer appears: maps at any distance can be joined, and an object lost kilometres away no longer gets in the way.
- **When it opens:** a short message reminds you that Feditor is free, that recommending it helps, and how to donate if you can. One click and you carry on.
- **Lines of other years:** look for a line as it was in another year, even if it no longer runs. From 2012 on it comes from OpenStreetMap's history; before that, as in 2007, only what somebody kept in OpenHistoricalMap or an old timetable file. The streets are today's and the timetable is made up. Lucca and Viareggio in 2005 are included, with their real stops and timetables (thanks, Luciano).
- **Generated maps:** steadier heights on hills, terraces and flyovers, driving side to choose, and the streets of an installed spline pack instead of Feditor's drawing.
- **Object list:** "Save and use" also works when the name is left blank.
- **Proton Bus:** the window no longer freezes when you pick a folder, and you can paste a path to search. It has its own card next to new map, merge and bus line, and finds the map mods Proton already has. Ground paint (cobbles, asphalt) goes along too. Objects whose files are protected by their author are not copied: plain ones of the same size made by Feditor (houses, lamps, signs, shelters) stand in for them, and Feditor's crossing generator makes the crossings. Each line can have AI buses as often as its timetable says, and the departures go into the route's picture and `horarios.txt`. The maps built into Proton itself cannot be converted, and Proton has no way to set one AI bus model per line.
- **Bringing in Proton maps:** houses and streets come the right way out, the terrain takes the shape of the map's own ground and replaces it, and the car and bus paths sit on the street with rounded curves. Car paths written straight in the map's files come along too.
- **Minimap:** it also shows the lanes over crossing objects.
- **Life in the streets:** more people walking and waiting, with numbers you choose. They walk to a stop, get into a parked car, get out of one and walk on, or wait at the kerb for a car about to double-park. Two toots send a double-parked car to another place.
- **Traffic:** bicycles, scooters and motorbikes keep to the side and make way for the horn, with a smaller collision. Distant traffic can update less often to save processor time. Its lights no longer come off the cars, and it slows down properly to turn a corner.
- **Your bus:** it can be repaired after a crash, crashes at speed bounce less, and an optional precise collision follows its real shape, mirrors included. Show collisions also draws the ground of the streets (`.sli`), in blue. Liveries look sharper. Tyre pressure is easier to change.
- **Your trip:** choose it step by step: line, day, route and departure time. A "Stop requested" sign shows when somebody in your bus wants to get off, and the trip ends by itself at the last stop once everybody is off.
- **Driving:** the wheel has its own mode (K) and its own force feedback settings, apart from the mouse. The mouse stays in the window while you drive. Everything pauses when you switch to another program.
- **Streets and objects:** streets with a height profile narrower than the road now hold the bus, and the bus no longer hits the invisible part of objects. Streets that showed up black are drawn with their colours. Crossings placed at a tilt no longer lift or sink the cars and the bus.
- **Crossings:** AI cars go through when there really is room, and when two block each other in a crossing one backs up and lets the other pass. They no longer drive over the pavement into a car park, nor turn round in the middle of a road that goes on.
- **Tyre sound:** each tyre sounds by speed, surface, pressure, temperature, load and knocks, and the relief of the surface's material is heard. You can turn it down or off.
- **Traffic button:** next to Buses in the top bar, with the settings for cars and people.
- **Left-hand traffic:** on maps of the United Kingdom and others, people wait on the pavement side of the stop, not in the road, and no longer float at the height of the bus stop flag.

## New in 1.45

- **Export to Proton Bus:** take a map to Proton Bus Simulator with its lines, stops, boarding passengers, minimap and thumbnail.
- **Import from Proton Bus:** bring in a Proton map and drive it in Feditor and openOMSI. The map still belongs to its author: publishing it needs their permission.
- **Support the project:** after an hour of use, Feditor shows once how to contribute. It is still free.

## New in 1.44

- **Merging maps:** the summary now comes in English when the editor is not in Spanish. Two maps with the same name no longer show a red box or get mixed up in the list.
- **New streets:** a street placed with N no longer ends up buried when the ground rises or falls away from where you started.
- **Real terrain:** when you download the heights, the view follows the ground instead of staying far above or below it.
- **Texture search:** results always come in the same order, with the winter and other season copies last.
- **Cut-off windows:** the buttons of four property windows are now fully visible.
- **Translations:** several texts that stayed in Spanish are now in English: choosing and editing buses, online editing and object information.
- **Camera controls:** they were explained wrongly in the guide. Press the wheel and drag to turn the camera; drag with the right button to come closer or move away.

## New in 1.43

- **Decoration and backgrounds:** new maps bring suspension, cable-stayed, arch and iron bridges, platforms, steeples, monuments, towers, cranes and wind turbines where OpenStreetMap has them, some bigger trees, and a landscape that goes on past the map's edge. You choose how much: nothing, normal or a lot. When you add tiles to an existing map, what lies past its edge is not extended. The biggest rivers (those OpenStreetMap splits in more than 160 parts) are still missing.
- **Trains and trams:** when you create a map you can choose one of the trains and one of the trams you have installed in OMSI 2 (or none), and they run all day on the map's tracks. They pass the stations without stopping, and only run where the track is at ground level: the route ends at bridges and tunnels. Feditor brings no trains of its own. In the editor, trains now also run on maps that already had them in their timetables.
- **English houses:** outside London, maps of the United Kingdom use new fronts from the north of England and the Midlands (red brick, stone, render), made from freely licensed photographs; the authors are in `assets/looks/england/AUTORES.txt`.
- **National Express:** several lines with the same number and company are now listed separately, each with its destination. The long-distance coaches are there too (Rhylie).
- **Street lamps:** they no longer stand on another street's asphalt where two run side by side or join.
- **Red box:** the error that came up when seeing objects in 3D in the lists is fixed (Rhylie).

## New in 1.42

- **Update a map in place:** a map you already generated is made again with the new improvements, in the same folder. Objects and streets you added, moved or deleted, the terrain and your own tiles stay; the timetables are written again. Crossings that did not change are not worked out again, and you can go back to the previous version.
- **Free disk space:** in the Maps menu, a window shows what Feditor left that nothing uses any more, with its size, and deletes it if you want.
- **Send error logs:** in Help, and by itself after an unexpected close, a button prepares the file, takes out your Windows user name, e-mail addresses and keys, copies it and opens Discord, GitHub or Gmail for you to paste it. Nothing is sent on its own.
- **Incomplete maps:** if a file of the map could not be written, Feditor says so as an error, with the reason and the free space, instead of "Map finished".
- **Milan (ATM):** the official file has its routes with wrongly converted coordinates; Feditor puts them right, so its lines can now be generated.
- **Backup for when OpenStreetMap does not answer:** Feditor already moved from one server to another; now you can also keep the streets of the whole region on your PC (it tells you the size first, one download) and, if no server answers, the map is made from that file. You will find it under the generation progress. OpenStreetMap data, files by Geofabrik.
- **Updates are required:** from this version on, when there is a newer one Feditor asks to install it before going on. With no internet, or if the installation fails, it opens all the same.
- **Your changes come back:** if the editor closes unexpectedly, it offers the map with the changes you had not saved when you open it again.
- **Object lists:** when you create a map you can choose which street lamps, trees, houses, shelters, signs, benches and bins it is built with. Make a list by hand or from a map you already have, ticking which ones and seeing them in 3D (Rhylie's idea).
- **The city's depots:** a button finds those in OpenStreetMap; pick one and the lines leave from there and return. Depots on a dead-end street now work too (Luciano).
- **Download the streets again:** if you fixed something in OpenStreetMap, the map no longer uses the old copy.
- **Promenades:** they get their real width, with the bike path beside them (Luciano).
- **Blackpool:** the tower, the arches of lights over the Promenade and the tram rails set in the paving (Liam).
- **Find lines by name:** in cities whose lines have no number, a word of the route is enough.

## New in 1.41

- **Italian bus stops:** a yellow line round the stop and BUS painted at both ends.
- **Speed humps and raised crossings:** where OpenStreetMap has one, it now really rises from the road. The ramps of raised crossings carry yellow bars (the United Kingdom keeps its own style).
- **Campsites:** mobile homes with a veranda, caravans and tents, in rows.
- Generate the map again to see it. All three ideas came from Luciano, on Discord.
- **User counter:** Feditor downloads a tiny file from GitHub once, so I know how many people use it. It sends nothing about you and can be turned off ([details](https://github.com/FelixAyram/Feditor-OMSI-2/blob/main/README.md#user-counter)).
- **Donations:** Feditor stays free. If you want to help, the ways are in [Support Feditor](https://github.com/FelixAyram/Feditor-OMSI-2/blob/main/README.md#support-feditor).

## New in 1.40

- **Narrow streets:** in areas like Recoleta, one-way streets mapped with a single lane no longer come out 3 metres wide. Generate the map again to see it.
- **Houses over the street:** a building whose outline goes right across the carriageway is left out.
- **Kerb ramps:** grey plates with relief, yellow wings and a tactile strip, level with the road. Used by the sidewalk-to-sidewalk crossing and at the corners of new maps.
- **Markings, signs, railings and islands:** type a text (SLOW, 20, anything) or pick an arrow, a triangle or a hatched area, and it is painted over whatever is below. There are also speed limit, keep-left and destination signs, islands with bollards and railings.
- **The speed limit of each street:** the generator uses the real limit from OpenStreetMap, with a sign where it changes (also painted in the UK). Traffic keeps to it and the minimap shows it, in mph where that applies.
- **Speed humps and drainage dips:** the sidewalk-to-sidewalk tool also draws long or short humps, rubber bumps, studs and dips for water.
- **Crossing from sidewalk to sidewalk:** click two sidewalks and the crossing follows whatever is below: different streets, junctions or objects. The kerb looks lowered at both ends, and no street file is changed. Width, slope, tactile paving and type can be adjusted.
- **More British details:** speed cushions, raised crossings, guard rails at corners with lights, signs, painted “SLOW” and speed limits, and keep-left bollards on islands.
- **Dropped kerbs at corners:** new junctions have lowered kerbs and tactile paving where people cross.
- **Traffic from another map:** pick a map you have installed, London for example, and your line uses its cars and the buses of its depots. It can also be changed in a map that is already made.
- **British style:** maps in the UK paint their junctions, zebras and stops the way they are there: a double broken line and a triangle where you give way, zigzags and amber globes at zebra crossings, and the yellow "BUS STOP" box. You can also pick it by hand in the line generator and in the crossing creator.
- **Whole lines:** a line that turns round in the middle of a street is no longer cut off there.
- **Depot by hand:** in the preview, the "Bus depot" button lets you mark the street it is in. More clicks draw the way it takes to where the line begins. The way back is worked out for you.
- **Lines without a way back:** when the agency publishes the way back as a route without a number, as with line A in La Spezia, it is now found. Circular lines show where they go instead of the terminal they left.
- **After parking**, the driver gets out and walks to the pavement, sometimes with a passenger. Until now people only got out of double-parked cars.
- **Parked cars:** somebody comes from the pavement, walks round the car, gets in and drives off. In a tight spot it shuffles forwards and back.
- **Double-parked cars** sometimes wait for somebody on the pavement, who gets in as a passenger.
- It happens near the camera, with people and traffic on. You do not see the doors open, because OMSI's cars are made of a single piece.

## New in 1.39

- **Depot:** on new line maps, a duty starts at a depot, runs empty to the terminal and goes back when it ends. It uses the depot OpenStreetMap has; if there is none, it picks a quiet street nearby. It is a stop with its sign and an entry point, with no building of its own yet.
- **Cars face to face:** when two cannot pass, one pulls into a free gap or backs up until the other has gone by. In front of your bus, they are the ones who move. Motorbikes do it too, and bicycles may use the pavement.
- **Cars that park:** those behind pass at once if there is room, without queuing.
- **Double parking:** somebody gets out and walks to the pavement. You do not see the door open, because OMSI's cars are made of a single piece.
- **Pedestrians:** some stroll, some hurry and a few run. They run if the light changes while they cross.
- **Passengers:** no more missing parts or people drawn inside out.

## New in 1.38

You can now drive a whole line without leaving Feditor.

![People boarding a bus with the line and the destination on its sign](docs/assets/screens/gente-subiendo.jpg)

- **Pick a line, tour and trip** of the map in "Choose a line…". The bus goes to the first stop and the clock is set for you. If you change buses on the way, the trip goes on.
- **Signs:** your bus and the buses of the traffic show their line and destination. When the `.hof` lacks that destination, the one of your bus is completed in memory, without touching your files.
- **Navigator:** your route, where to turn and in how many metres, your speed and the limit of the street, the current and next stop, and whether you are on time. It stays when you hide the interface, and points the way if you leave the route.
- **People:** they wait at the stops, board if the bus goes their way, sit down and get off at their stop. Others walk along the pavements of the map.
- **Traffic:** cars use the gap if you are over their lane. Honk twice and the one in front of you backs up a few metres; with your indicator on, the one beside you moves on or back.
- **Wheels, joysticks and gamepads** for driving and for editing, with force feedback, in Settings > Controllers ([see the page](docs/assets/screens/controles.jpg)).
- **Twin tyres:** the rear wheels are detected better, the tyre is drawn more smoothly against a kerb and the bus climbs kerbs slowly, without a run-up.
- **Driving:** P pauses everything, Escape brings the interface back, the mouse cross no longer looks doubled and the top menu stays up when you accelerate in full screen.
- **3D trees** that came out without a trunk now have one.
- **Discord:** if you like, your profile shows that you are using Feditor. It does not say which map or files you open.

| The navigator on line 115 | They look for a seat and sit down | Cars use the gap |
|---|---|---|
| ![The navigator shows the route and the next stop](docs/assets/screens/navegador.jpg) | ![One passenger walks down the aisle and another is already seated](docs/assets/screens/pasajeros.jpg) | ![A car passes beside a bus that is over its lane](docs/assets/screens/hueco.jpg) |

Force feedback was tested with a simulated wheel, not a real one. If yours behaves oddly, tell us which one it is. The sign of the Berlin MAN is hard to read by day because of the reflection on its glass.

## New in 1.37

![Playa Bristol beach, generated, with sand, tents and parasols](docs/assets/screens/playa-bristol.jpg)

- **Beaches:** sand that darkens beside the water, beach tents, parasols, wooden walkways and lifeguard huts. A wall no longer appears along the shore where there is a beach.
- **Woods:** a floor of leaves, bushes, fallen trunks and many more trees, first beside the streets.
- **Squares:** more grass and more trees, even when the aerial photo was taken in winter.
- **Saving large maps without losing anything:** in maps that do not fit in memory whole, going away, coming back and saving could drop objects less than 1 m from the edge of a tile. Streets you moved or deleted could also be doubled or come back, and the poles of a street moved to another tile could be lost.
- **Traffic brush:** painting the same rule again no longer leaves an empty undo step.
- **Extending an old map** keeps its paint; the new textures are added at the end.
- **News window:** its dots no longer cover the Previous button, it says which page you are on and it always shows in front. After an update, Feditor opens over the other windows.
- **Textures of the game:** when you choose them for streets, Feditor no longer picks sheets of potholes or painted lines.

| A home-made bus in a generated street | The tyre really squashes (click for the video) |
|---|---|
| ![A bus of line 126 in a generated street](docs/assets/screens/bus-126.jpg) | [![The tyre against a kerb at 120 and 60 psi](docs/assets/video/goma-3d.jpg)](docs/assets/video/goma-3d.mp4) |

Beaches, squares and woods need the map to be generated again. The video is a reconstruction made with the physics of Feditor. This version was not checked inside OMSI 2.

## New in 1.36

![Feditor starts with the pictures of your maps](docs/assets/screens/explorador-mapas.jpg)

| Crossing in Innsbruck | Make your own line |
|---|---|
| ![A generated crossing in Innsbruck with its islands](docs/assets/screens/cruce-innsbruck.jpg) | ![The window to make your own line over the aerial photo](docs/assets/screens/arma-tu-linea.jpg) |

- **More FPS:** FSR 1 and FSR 3.1 enlarge a smaller image, Hold FPS lowers the scale by itself to keep 30 or 60, and there is an FPS limit. With FSR 1 at 67 %, X10 Berlin while driving a bus went from 107 to 147 fps on average, and from 69 to 82 in the slowest 1 %.
- **DLSS, experimental:** for NVIDIA RTX cards. Its licence does not let us include it: Settings says which NVIDIA files to add. We have not tried it on an RTX card.
- **Choose the resolution:** a window, full screen without borders or a resolution of its own, on the monitor you want.
- **Laptops and old PCs:** Simple shading and OMSI fixed reflections take load off the graphics card.
- **Always starts with your maps:** the old start window is gone. In the map explorer you also change the OMSI 2 folder, open a map to look only and choose the graphics.
- **Make your own line:** not published? Click its route and its stops on the map, and Feditor does the rest.
- **Whole lines:** when a company publishes a line in stretches, all of them come in. The preview has a stop search.
- **Smoother streets:** fewer humps and impossible slopes, far fewer lanes that end halfway, streets that go under the railway, and islands and lanes closer to the real ones at crossings.
- **Several objects at once:** + Add lets you tick several together, also from the ones another of your maps uses.
- **Undo and redo, checked:** we tried creating, moving, deleting, pasting, replacing, painting and sculpting with hundreds of steps and fixed what failed.
- **Saving keeps every street:** after saving, some streets and objects could be missing when the map was opened again.
- **Saving objects keeps accents:** saving the paths of a .sco left letters such as ß, ü or ñ unreadable for OMSI. If you edited paths with an earlier version, the .bak copy next to the file has the original.
- **Lighter rain** and no streaks with FSR 3.1.

Measured with a Core i3-12100F, a Radeon RX 570 and 1600×900, without VSync. The simulator's 1004 automatic tests all pass. This version was not checked inside OMSI 2. The changes to streets and crossings need the map to be generated again.

## New in 1.35

![The new motorbikes, bicycles and electric scooters](docs/assets/screens/dos-ruedas.jpg)

| Overtaking | Line search by country |
|---|---|
| ![A car overtaking a slower vehicle on a two-way street](docs/assets/screens/adelantamiento.jpg) | ![The line search with a country chosen and the lines found](docs/assets/screens/buscador-lineas.jpg) |
| **Articulated bus in the preview** | **Route arrows** |
| ![An articulated bus with both halves in the bus preview](docs/assets/screens/vista-previa-articulado.jpg) | ![A route arrow past a crossing, with the line and its destination](docs/assets/screens/flecha-de-ruta.jpg) |

- **Fewer stutters:** the map, the parked cars and the timetables are prepared on the side and come in little by little. Hamburg Linie 20 with 46 cars ran at a steady 60 fps. Its longest frame took 32 ms; in 1.34 it was about 300 ms.
- **Adding a bus no longer freezes the editor:** looking for its destination file (.hof) could hold it for up to 47 seconds. Now that runs on the side, and the signs fill in afterwards.
- **Traffic on maps that stayed empty:** when a map does not say which cars it uses, Feditor takes its default group. In our test there were 23 cars after 3 seconds.
- **Changing maps without a crash:** the editor could close when the timetables changed while their buses were running.
- **Saving no longer loses streets at tile borders:** streets and objects lying right on the border of a tile could be lost or repeated when saving. Each one is now saved once, in its own tile. What an earlier version already lost does not come back by itself: if something is missing near a border, look for it in a copy of your map.
- **Opening a map does not move its streets:** when loading, a street that did not quite meet the end of the one before was shifted to touch it, and stayed so if you saved.
- **Undo leaves the rest of the map alone:** Ctrl+Z could remove what had loaded after that step. Once saved, those tiles were empty.
- **Steady driver's view (F1):** the dashboard jumped by up to 19 pixels from one frame to the next. Now it is 2 or 3.
- **Line search by country:** first the country, then a number, a company or a neighbourhood in one box. Once a country has been read, the search works without internet.
- **Cars drive and park like people:** they overtake slow vehicles when they can see far enough, and slow down in tight spots. They park forwards when there is room and reverse into tight spaces.
- **Room for your bus:** if a car is in the way when you turn, it moves forward, aside or back. Two short beeps of the horn hurry it up.
- **New motorbikes, bicycles and electric scooters:** nine models, with different clothes, faces and helmets, and working lights. They put a foot down at the lights.
- **Tyres and suspension of a real bus:** the tyre squashes with its pressure, and dips throw the bus about less. Wires across the street used to lift it by up to 1.7 m; now by 4 cm at most.
- **Route arrows in the editor:** Tools > Route arrows places the game's arrows for a whole route or one by one, and changes or removes them.
- **Articulated buses, whole:** the bus preview shows both halves, turns more smoothly and says how far loading has got.
- **Better house fronts:** Italian floors are no longer stretched, tall buildings repeat less, and the wavy walls of Palermo are gone.

Measured with a Core i3-12100F, a Radeon RX 570 and a 60 Hz screen, driving a bus for 90 seconds on each map. X10 Berlin with 187 cars averaged 59 fps, with one pause of 0.3 seconds. The simulator's 990 automatic tests all pass. This version was not checked inside OMSI 2.

Good to know: the new house fronts need the map to be generated again. While a texture loads, its object looks grey for a moment. Small joints and speed humps are felt a little more than before. With OpenGL the driver's view may still shake a little.

Results depend on the PC, the map and the settings.

## New in 1.34

![A generated Buenos Aires avenue with its busway and houses on both sides](docs/assets/screens/zona-buenos-aires.jpg)

| Buenos Aires, line 34 | Viareggio | La Spezia |
|---|---|---|
| ![A crossing of the generated Buenos Aires map](docs/assets/screens/zona-cruce.jpg) | ![A canal bridge and a crossing of the generated Viareggio map](docs/assets/screens/zona-viareggio.jpg) | ![A street of the generated La Spezia map](docs/assets/screens/zona-la-spezia.jpg) |

| Real area | Livelier traffic |
|---|---|
| ![The real-area tool with a rectangle marked on the map and the list of what is there](docs/assets/screens/zona-herramienta.jpg) | ![Cars turning at a crossing and a motorbike beside them](docs/assets/screens/trafico-vivo.jpg) |
| **Second view** | **Route arrows** |
| ![A second 3D view from above, over the main one](docs/assets/screens/segunda-vista.jpg) | ![A route arrow past a crossing in La Spezia, with the line and its destination](docs/assets/screens/flecha-de-ruta.jpg) |

- **Crossings after their photo:** each one is read from the aerial photo and OpenStreetMap, and gets the kerbs, zebras and islands that match best. Sidewalks slope into the ground instead of ending in a wall. Before this version's last corrections, our automatic check found serious flaws in 1 of 550 crossings in Buenos Aires (line 34), 1 of 1071 in Viareggio and 0 of 919 in La Spezia.
- **Houses where they really stand:** outlines and heights come from OpenStreetMap, Overture and Google Open Buildings, and all over the world from the GlobalBuildingAtlas (TU Munich, CC BY-NC 4.0), with fences, garages and driveways. Fronts, roofs and streets follow the city: Buenos Aires (with Palermo, Colegiales, Flores, the 9 de Julio area and San Francisco Solano), London, Paris, Ireland, Poland, Germany, the Netherlands, Italy, Spain and the United States, from freely licensed photos. Streets can also use the textures you already have in OMSI.
- **Real area:** under Terrain > Real area, mark a place and Feditor fills it with what is there: water with the ground sunk under it, piers, trees, squares, railway lines, arrows and zebras.
- **Bus lines from GTFS only:** routes, stops and timetables come from the operators' own data.
- **Route arrows as in Grundorf:** the game's own arrow objects hang past each turn of a line, with its destination, and also where it goes straight on or must not enter. OMSI 2 shows them when route arrows are on.
- **Crossings by hand, faster:** bring a street up to another and the crossing is made, or click in the middle of a street to open a side street. There are new tools for bays, turning lanes, medians, forks, humps and level crossings.
- **Traffic with more life:** cars look for a space, park and leave, and some double-park. Motorbikes and bicycles filter between lanes. Ambulances and police cars ask to get past. You choose the share of each.
- **Sound and shine:** traffic is heard from where it is, and its paint no longer looks like chrome.
- **Wheels with volume:** a bus touches the ground with its whole tyre. Radius, rim, width, pressure and suspension can be set per wheel, with the tyre and the rim marked in 3D.
- **Two monitors:** a second view, or the panels, in a window of their own.
- **No empty map while loading:** the editor appears once its streets and objects are in place. Until then the loading card counts them.

These maps were checked in Feditor, not inside OMSI 2. The new traffic, sound and wheels pass their automatic tests but have had little time on the road. Maps generated before have to be generated again to get the changes.

## New in 1.33

- **Snapping with Ctrl no longer flips:** while you move a road or an object and hold Ctrl, it joins the end under the mouse facing the way it already did. Before, a tiny mouse movement could turn it by 180°.
- **Tab picks the position:** with Ctrl held, Tab turns the road round or goes through the positions a crossing can take. A label beside the mouse reminds you.
- **Lanes line up by themselves:** the road you move uses the matching lane. F9 changes it by hand.
- **Objects land in place:** .sco files with lanes ended up beside the target. Ctrl now also works while placing a new object.

## New in 1.32

- **New real-time reflections:** glass looks dark from outside and shows the trees, houses and sky around it, without bending them. You choose the resolution (up to 1024), the distance and how often they update.
- **Trees with depth:** trees near by are no longer two crossed pictures. They have a round trunk and thousands of leaves all through the crown.
- **Guided tour:** thirteen short lessons that show you on screen where to click. Repeat them any time from Help; the "?" button explains the open tab.
- **Livelier traffic:** on maps with no paths inside the crossings, cars no longer vanish at the corners. The editor joins the lanes.
- **Several buses at once:** the Buses button adds buses, picks the one you drive, moves them with the mouse and removes them. They are not saved in the map.
- **Suspension with a stop:** at its limit the bus rises instead of the wheels going through the arches. The travel is adjustable and the wheels can be shown in 3D.
- **Automatic .hof file:** maps made from a line come with destinations and stops for the signs.
- **Driving:** full screen, right-click zoom, and a smoother camera that does not go through the seat.
- **Smoother heights when generating maps:** the height data includes roofs and trees, and streets felt like a roller coaster. They are cleaned now: in our Buenos Aires test the slopes were halved.
- **New language:** Dutch.
- **Fixes:** glass drawn on top of everything, signs that stayed blank, .x objects that looked wrong, white lines on the glass of some buses, road relief that changed with the angle, and lane strips that stayed visible while driving.

Results depend on the PC, the map and the settings.

## New in 1.31

- **Easier line search:** "Map from a bus line" now goes step by step. Type a city and pick from its list, or type only the number (84, for example) and filter by country. Ticking a line takes both directions.
- **More languages:** Italian, Polish, Ukrainian, Czech, Turkish, Hungarian, Romanian, Dutch, Luxembourgish, Japanese and Korean. They are machine translations: tell us if something reads wrong.
- **Automatic graphics setup:** a short test flies over your map and picks the quality for your PC. There is also a Lowest quality for laptops with little video memory.
- **Performance panel:** click the FPS to see average, minimum, 1% low, CPU and GPU.
- **Better performance:** in our test, Grande Porto in Ultra went from about 72 to 90 fps (Ryzen 5 3400G and RX 570, 1600×900). Textures stay sharp up close and use less memory far away.
- **Export the Google Earth 3D** (unofficial) for personal and educational use.
- **Optimised houses (optional, being tested):** the generator can build only the walls seen from the streets.
- **Option to keep no logs**, and a what's new window with buttons to try each thing.
- **Fixes:** textures that turned black when changing quality, and undo and redo when moving objects.

Results depend on the PC, the map and the settings.

## New in 1.30

- **Twice the fps on heavy maps:** in our test, Grande Porto in Ultra with full traffic went from about 35 to 70 fps, and the longest freeze from about 0.7 to 0.1 seconds (Ryzen 5 3400G and RX 570, 1600×900). What stands behind buildings is no longer drawn, and textures and models are prepared in the background.
- **Less memory:** in the same test, video memory fell from 4.9 to 3.0 GB. Ultra now uses MSAA x4 with SMAA instead of x8, because we saw no difference in our screenshots. If you had x8 saved, it becomes x4, and you can choose x8 again in the settings.
- **Traffic and traffic lights:** AI cars no longer tip over when they pass under tram wires, and traffic lights work while the map is still loading.
- **Maps made from a bus line are more accurate:** streets and lanes run on through the joints, blocks between two crossings no longer overlap or leave gaps, and bends at joints are smooth.
- **Timetables name the right lane:** in generated maps some stretches and stops pointed to another tile, and all of them lacked the lane number OMSI 2 uses. If you already have a generated map, open "Enlarge the open map" and press "Repair the timetables": a restore point is saved first.
- **Extending a map brings the real streets:** on maps with only the route's streets, new tiles came out empty. They now come with their streets, crossings, houses and trees.
- **Real-world coordinates as in OMSI 2:** tiles are placed with the same maths the game uses.
- **Loading without stalling:** the first time, a map could sit still while every font was read. They are now read separately.
- **OpenGL:** cars with a separate transparency texture were almost invisible. Fixed.

Results depend on the PC, the map and the settings.

## New in 1.29

- **Roads line up on real-world maps:** on maps that use real-world coordinates, roads could look shifted sideways where two tiles meet, more so the farther you were from the starting point. In Berlin-Spandau the largest gap was 93 cm; now it is 6 cm, and about 1 cm on average. The map files were fine and need no repair. If you moved roads in Feditor to close those gaps, check those spots again.
- **Heavy maps run better:** in our test, Grande Porto in Ultra, with the traffic replaced by articulated buses, went from about 31 to 37 fps, with half as many long freezes (Ryzen 5 3400G and RX 570).
- **Less video memory:** textures are now compressed when they load. In the same test, use fell from 6.5 to 4.8 GB.
- **Entry points stay where you put them:** on real-world maps, moving a start point could save it in the wrong place. Fixed.

Results depend on the PC, the map and the settings.

## New in 1.28

- **Smoother driving on heavy maps:** in our test, the map of lines 84 and 59 together, in Ultra with 400 cars, went from 78 to 94 fps on average, and the longest freeze from 210 to 46 ms (Ryzen 5 3400G and RX 570).
- **Traffic no longer holds up the picture:** it works on the side, and the picture does not wait for it. Articulated buses and parked cars no longer freeze it when they appear.
- **Big maps fill up faster:** maps with very many objects, such as Grande Porto, finish loading them several times faster.
- **Bus mirrors, your way:** in Settings > Graphics you choose shadows, distance, resolution, pictures per second and detail, or switch the mirrors off. Only the mirrors in view are drawn.
- **Traffic lights you can always read:** shadows no longer darken them, they show from far away and they shine by day too.
- **Nicer lamps:** the lights of cars, buses and street lamps look more natural.
- **Routes start where they should:** some routes put the bus in the wrong place when the map did not say where the first stop is. Fixed.
- **Less to draw:** tiny parts far away that nobody can see are left out.

Results depend on the PC, the map and the settings.

## New in 1.27

**An OMSI 2 map from a real bus line, in a few clicks.**

1. **Search the line:** type the city and the number. Each result shows where the line runs from and to, and lines with the same name in other countries no longer get mixed in.
2. **See the route:** the whole line appears full screen over the tile grid, with the streets that will be generated in colour.
3. **Adjust it:** add or leave out streets, extend them to the edge of the tile, change lanes and cycle lanes, decide where there are houses, and pick the bus. Busways, motorways, avenues and cycle paths nearby are added with one click each. You can undo, too.
4. **Generate:** Feditor builds streets, crossings, traffic lights, houses, trees, stops and timetables in the background. In our test a 4-tile area took about 80 seconds (Ryzen 5 3400G); long lines take longer.

![Preview of the route of Buenos Aires line 84](docs/assets/screens/route-preview-en.jpg)

| Search the line | Adjust streets, lanes and houses | Real timetable |
|---|---|---|
| ![Search for line 84 of Buenos Aires with both directions](docs/assets/screens/route-search-en.jpg) | ![A street picked in the preview with its lanes, cycle lane and houses](docs/assets/screens/route-street-en.jpg) | ![Departure times of a weekday, hour by hour](docs/assets/screens/route-timetable-en.jpg) |

- **Real departure times:** where the city publishes its timetable as a GTFS file, the map uses it, with separate weekdays, Saturdays and Sundays. The preview shows it as a table.
- **Create new map** now asks how you want to start: with a bus line, with the streets of a real place, empty at a real place, or empty and fictional.
- **Edit a crossing later:** click a crossing made with Feditor and choose "Edit crossing". You see the list of its streets, can remove them or add others, and the change shows on the map right away.
- **Aerial photos:** servers that no longer answer are gone, the resolution follows what each server really has, and your own keys can be checked with one click.
- **AI traffic:** jams at crossings clear again.

**Good to know:** the timetable is as recent as the published file; the one for Buenos Aires, for example, is from 2019. A few crossings may need touching up. We tested the generated maps in Feditor and openOMSI, not inside OMSI 2 itself.

## New in 1.26

- **Much faster on big maps with traffic:** in our test, the map of lines 84 and 59 together, in Ultra with traffic at its maximum, went from 38 to 125 fps with the camera still and from 34 to 100 flying over the map (Ryzen 5 3400G and RX 570).
- **Fewer stutters:** traffic is worked out on the side and no longer holds up the picture.
- **Shadows and sun shafts** cost far less, with the same picture.
- **Visible paths:** showing thousands of them barely lowers the fps now.
- **Distant traffic lights:** those more than 300 metres from the camera stayed frozen; now they all change, also while the map loads.
- **Cars that did not move off:** at high fps, cars standing at a traffic light could stay put on green. Fixed.
- **Timetable buses:** some started below the ground after a street or crossing was edited. Fixed.
- **Choosing a bus:** the timetable bus window lists every departure of the day by line; one that has not left yet can be put right away where its route begins, or you can go to its hour. The chosen one also appears sooner.
- **Freeze while loading:** the editor could sometimes hang while opening a map. Fixed.

Results depend on the PC, the map and the settings.

## New in 1.25

- **Generated maps run much lighter in openOMSI:** the whole of Buenos Aires line 84 went from 15 to about 73 fps in our test. Crossings and sidewalks use far fewer path pieces.
- **Only the streets of the route:** the map has the streets the bus runs along and the start of those that cross them, not the parallel ones. Turn it off to get them all.
- **Every line that passes:** including those that only cross a street of the route.
- **Several drivable lines in one map:** pick more than one in the Map from a bus line window.
- **Wheels on the ground:** crossings no longer let the bus fall through in openOMSI, and objects sit at terrain height.
- **Routes without gaps:** trips change one lane at a time.
- **Busways and bus lanes** are closed to cars.
- **Closer to the real city:** more lanes where there are more, parked cars, squares, cemeteries, cobbles where OpenStreetMap marks them, trees placed from the aerial photo, and street fronts filled with OMSI 2 buildings.
- **Traffic lights** on the far side, as in the street, and no poles on the asphalt.
- **Painted ground:** the editor follows how many times each texture repeats.

Maps made with earlier versions have to be generated again to get these improvements. They were tested in openOMSI, not inside OMSI 2. Very wide avenues may leave a crossing to touch up.

## New in 1.24

- **One-click crossings:** Tools → One-click crossings (off by default). Point at where streets meet, click, and the crossing is made. Move a street later and the crossing adapts by itself. Ctrl+Z undoes it. This is a first version: for a finer crossing, use the junction creator.
- **Traffic light times:** the junction creator shows a bar for each road and pedestrian crossing. Drag the greens, look at the crossing at any second, and get a warning if two greens clash.
- **Enlarge a generated map:** in the Map from a bus line window, pick neighbouring tiles and they are added with their streets and houses, joined to what is there. Your tiles are not touched. Only for maps generated from this version on.
- **Objects in a row:** Tools → Objects in a row alongside places lamps, trees or cones every so many metres along the selected streets.
- **Easier splines:** .sli thumbnails show the shape and lanes, and holding Ctrl hooks a new street to a lane.
- **Materials show in the editor:** relief, depth, shine and metal from the maps you make with the Materials button. Turn it off in Settings → Graphics.
- **Rain:** wet asphalt reflects the scene, and the reflection no longer flickers.
- **Maps from a bus line:** streets follow their real curve more closely, bridges and tunnels have more headroom, houses sit at street height, and matching crossings and streets are reused instead of repeating files.
- **Performance:** Tracks no longer slows down when you move with a route selected, and after a long jump the streets appear first (13 seconds instead of 34 in the test).

## New in 1.23

### A map from a bus line

**Maps → Map from a bus line.** Pick a city and a line, and Feditor builds the map in the background: roads with their
lanes, crossings, bridges, motorways, traffic lights, houses, trees, stops, routes and timetables. You can start editing
once the first tile is ready.

![An avenue of the generated map passing under a motorway](docs/assets/screens/busline.jpg)

- **Where the routes come from**: the transport companies' own files (GTFS, the format they hand to Google Maps), from the
  worldwide catalogue or a file of yours. The streets and the city come from OpenStreetMap and the aerial photo.
- **Modelling in Make mesh .o3d**: ready-made shapes (cube, plane, circle, sphere and more), snapping, a satellite photo
  underneath, a texture browser and an eyedropper.
- **Materials**: normal map, height, occlusion, roughness, metal and ORM made from the textures of a .sco or .sli.
- **Brushes**: the circle, square and lasso show on the ground.

## New in 1.22

### One settings window

Every option is now under **Settings**, by page: graphics, distance and loading, visual aids, interface, sound, traffic
and bus. One quality button changes all the graphics, distance and loading options at once, and you can adjust each one
afterwards.

![The Settings window on the Graphics page, with the quality presets and the antialiasing options](docs/assets/screens/settings.jpg)

| Preset | Antialiasing | Sun shadows | Objects drawn up to | Tiles around the camera | fps in 1.22* |
|---|---|---|---|---|---:|
| **Very low** | none, 75 % render scale | off | 300 m | 1 | 275 |
| **Low** | FXAA | 300 m | 450 m | 1 | 230 |
| **Medium** | MSAA x2 + SMAA | 500 m | 600 m | 2 | 190 |
| **High** | MSAA x4 + SMAA | 900 m | 900 m | 3 | 152 |
| **Ultra** | MSAA x8 + SMAA | 1500 m | 1500 m | 5 | 82 |

<sub>* Measured with version 1.22: camera turning, Radeon RX 570, 1600×900. One PC and one test: your numbers depend on the
map, the graphics card and the traffic. Since 1.30, Ultra uses MSAA x4 with SMAA.</sub>

- **Smooth edges**: MSAA x2, x4 or x8, FXAA or SMAA, and a refine pass that joins 16 frames when the camera stops.
- **Render scale** from 50 % (more fps) to 200 % (sharper).
- **Picture**: contact shadows, light glow, sharpness, brightness and five styles (OMSI, Natural, Warm, Soft, Vivid).
- **Horizon**: the edge of the loaded map blends into the sky instead of ending in a hard line.

<p>
<img src="docs/assets/screens/city-day.jpg" width="32%" alt="City street in daylight">
<img src="docs/assets/screens/city-sunset.jpg" width="32%" alt="The same city at sunset">
<img src="docs/assets/screens/night-lights.jpg" width="32%" alt="The city at night with lit street lamps">
<img src="docs/assets/screens/buenos-aires-hospital.jpg" width="49%" alt="A hospital and an ambulance under a cloudy sky">
<img src="docs/assets/screens/buenos-aires-street.jpg" width="49%" alt="A tree-lined street with parked cars">
</p>

These last two are Mei's *Buenos Aires* map, seen on foot in the editor.

### Search that keeps up with your typing

When you add an object or a road, the search looks only at `.sco` and `.sli` files and runs in the background, so typing
does not freeze the editor. It finds files by name and folders by name, and puts the folders you use most first.

![The search box with a word typed in it and the matching folders, objects and splines](docs/assets/screens/search.jpg)

### 18 languages and colour-blind filters

The interface is in **Spanish, English, German, French, Portuguese, Russian, Chinese, Italian, Polish, Ukrainian, Czech,
Turkish, Hungarian, Romanian, Dutch, Luxembourgish, Japanese and Korean** (**Settings → Interface**).
The same page has filters for deuteranopia, protanopia and tritanopia with adjustable strength, a greyscale view, and a
text size of up to 140 %.

<p>
<img src="docs/assets/screens/languages.jpg" width="49%" alt="The language list in the Settings window">
<img src="docs/assets/screens/colorblind.jpg" width="49%" alt="The 3D view with a colour-blind filter turned on">
</p>

The editor also starts dark now, with no white windows.

## What you can do

### Drive a bus inside the editor

Pick any bus from your OMSI 2 installation, spawn it on the map and drive it — engine, gearbox, sounds,
physics and scripts included. The
editor never closes: select a spline, move an object or change the time of day while the bus is running.

- **OMSI cab cameras** from the bus's own `.bus` (F1 driver, F2 passenger, F3 outside, F4 free map), head
  turning with the mouse, precision zoom like OMSI.
- **Working mirrors**, rendered like openOMSI.
- **Day and night**: headlights, interior lights and the dashboard light up as in the game.
- Stop, press **F7**, step out and walk; carry the bus like an object; **F7** again to get back in.
- **Drive AI bus**: let the AI drive your bus along its trip — stops, traffic lights and all.

![Cab view in traffic with the left mirror showing the street behind](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Cab view at night">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="The bus at night next to a lit petrol station">
</p>

### Watch the traffic flow

AI cars and timetable AI buses drive the map with the editor open: you see straight away whether a
junction, a lane or a traffic-light program works. Click an AI car to inspect or remove it, click a
parked car to select its car park, follow or take over any timetable bus from **Tools → AI buses
(timetable)**. Motorbikes, bicycles and electric scooters ride among them, and cars overtake and park along the kerb.

### Edit roads, objects and paths

- **Splines (`.sli`)**: move, rotate, chain and refit roads with gizmos; slope, banking and skew per end;
  see the car and pedestrian lanes drawn on top.
- **Objects (`.sco`)**: select any object to see its meshes, textures and LODs; move, rotate, copy,
  replace all copies at once, place prefabs.
- **Paths editor**: edit an object's AI paths in place with a live wireframe; *AA* auto-fills the gaps
  between lanes.
- **Route arrows** (**Tools → Route arrows**): place the game's arrows along a route, change them or remove them.
- Tiles, terrain, entrypoints, tracks and timetables, stations, signals, car parks; undo (**Ctrl+Z**) and
  save (**Ctrl+S**) in the original OMSI 2 formats.

![Editing a road spline: gizmo, lane arrows and the spline's geometry in the side panel](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="A building selected in the editor">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="The tracks and timetable panel">
</p>

### Edit a bus live (Tools → Edit bus)

With a bus on the map, open the **Bus** tab and adjust it while it runs:

- **Cameras**: every driver, passenger and mirror camera — position, pivot, FOV, yaw, pitch. Pick one and
  you look through it as you change it.
- **Bounding box** and **suspension**: size and centre, mass, centre of gravity, each axle (springs,
  dampers, wheel size, driven axle). The box, cameras and wheels are drawn on the bus in 3D.
- **Gizmos**: click a camera or a light in 3D (or in the list) and drag its X/Y/Z arrows to move it.
- **Add** driver, passenger and mirror cameras, and **duplicate** lights (the copy goes to the other side).
- **Lights**: all the lights of the model, marked in 3D and switchable to test them; moved and new lights
  are written to the `model.cfg` (with a `.bak`) and the bus is put back where it stands to show them.
- **Repaint**: switch the bus's skin from the list; it is put back in place with the new paint.
- When you leave, it asks whether to update the `.bus`: a `.bak` is made first, the file keeps its
  encoding and line endings, and only the changed numbers are rewritten.

![Bus edit mode on the map: bounding box, axles, cameras and every light of the model marked in 3D](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Bus edit mode: camera list, bounding box and suspension">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Looking through a driver camera while editing it">
</p>

### Bus picker with live preview

Browse all your buses with a 3D preview built by openOMSI, repaints grouped as in the game, articulated
buses with both halves.

![Bus picker with a 3D preview and the repaint list](docs/assets/screens/bus-picker.jpg)

### Build maps together (co-op)

Several people edit **the same map at the same time**, each on their own PC, over LAN or the internet
(automatic Cloudflare tunnel, no port forwarding). Side panel → **Session** → **Create room** →
**Invite** → copy the code; friends paste it in **Join with a code**.

### Spline creator (build your own roads)

A separate tool (**Tools → Spline creator**) to make new `.sli` road splines from scratch or from an existing
one: draw the cross-section in 2D, see the road in 3D as you build it, assign textures, lanes and paths, and
use the height guides (kerb, pavement) so the profile matches OMSI. It stays smooth with hundreds of profiles
and heavy 4K textures (they load in the background), and has dark, light and coffee themes.

![Spline creator: 2D cross-section, 3D preview and profile list](docs/assets/screens/spline-creator.jpg)

### Google 3D as a reference

Download the 3D buildings, trees and terrain of the real place (like Google Earth) and show them aligned with
the tile, so you can trace real streets and buildings while you map. Opacity and height adjustable, removed
with one click; nothing is written to the map.

![Google 3D buildings over Berlin-Spandau, aligned with the map's splines](docs/assets/screens/google-3d.jpg)

### Map browser and merging maps

The editor opens straight into the **map browser**: every installed map with its picture, tile count and
whether it uses WorldCoordinates. From there you create a new map from OMSI's template or **merge two maps
into a new one** (**Maps → Merge maps…**): drag and rotate the second map over a tile preview with its roads
and rails, see the distance and the overlapping tiles, pick the bridge tiles (automatic or by clicking) and
match the heights. Objects, splines, terrain, entry points, lines, tours, trips and stops are merged; the
original maps are not touched.

![The map browser: every installed map, plus Create map and Merge maps](docs/assets/screens/map-browser.jpg)

![Merge maps: the second map dragged and rotated next to the first, bridge tiles and height controls](docs/assets/screens/merge-maps.jpg)

### And more

- **Walk mode** (**F7**): walk the map. **Ctrl+F7** edits on foot with a crosshair.
- **Snap with Ctrl+Alt** while moving (G): the object or spline snaps to the nearest 3D vertex, edge or face.
- **Align to the spline below** and **Fit to the surface below** for splines laid over bridges or other roads.
- **Aerial** photo and Google 3D for classic maps too: the editor asks where the map is the first time.
- **Map packer**: zip a map with everything it uses, optionally leaving out the base game and Steam DLC.
- **Spline creator** with 3D preview, `.o3d` mesh editor, SLI → `.sco` bake.
- **DirectX 12, Vulkan or OpenGL**, and a **laptop mode** for 2-core / 4 GB PCs.
- **Wet roads**: with rain on, asphalt, cobbles and pavements get darker and mirror the sky, the sun and the street
  lamps, and they dry slowly when it stops.
- **Street View** inside the editor.
- Sky, weather, seasons, fog and cascaded shadows; **auto-update**.

![The Tools menu](docs/assets/screens/tools-menu.jpg)

## Why Feditor

| | Feditor OMSI 2 | Original OMSI 2 editor |
|---|---|---|
| Price | **Free** | Included with the game |
| Drive a bus while editing | **Yes**, openOMSI simulation, cab cameras, mirrors | No (only in the game) |
| AI traffic while editing | **Yes**: cars, parked cars, timetable buses | No |
| Graphics | DirectX 12, Vulkan or OpenGL; cascaded shadows, MSAA, SMAA, fog, sky and time of day | DirectX 9 |
| Low-end laptops | **Laptop mode**: 60 fps target on a 2-core / 4 GB PC | — |
| Performance | Multithreaded streaming, 60 fps target with several tiles in view | Single thread |
| Co-op editing | **Yes** (LAN or internet) | No |
| Walk the map / edit on foot | Yes | No |
| Pack a map with its dependencies | Yes, without base game / DLC content | No |
| Open source | Yes (AGPL-3.0) | No |

## Download and install

1. Get `Feditor-<version>.zip` from **[Releases](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**
   (not "Source code").
2. Unzip it into a folder you can write to, e.g. `C:\Games\Feditor` (avoid `Program Files`).
3. Run **`omsi_f4_viewer.exe`**.

Nothing else to install: the zip ships the Visual C++ runtime, shaders, fonts, the spline creator and
the map packer with their own Python. Your OMSI 2 installation is not touched until you save a map.

If Windows SmartScreen says "Windows protected your PC", click **More info → Run anyway** (it happens with
any new program that isn't signed with a paid certificate).

### First start

1. Pick your **OMSI 2 folder** (the one with `Omsi.exe`). It is remembered.
2. Pick a **map** and an **entrypoint**.
3. Choose **edit** or **view only**. Save with **Ctrl+S**.

Tip: before editing a map you care about, copy its folder in `OMSI 2\maps`.

## System requirements

> [!IMPORTANT]
> **Feditor runs on modest PCs.** It was designed and simulated for a 2-core laptop with 4 GB of RAM and
> integrated graphics (AMD A6-9220C / Radeon R5). On PCs like that it turns on **laptop mode** by itself.

| | **Minimum** (laptop mode) | **Recommended** | **Ideal** (big maps, driving, co-op) |
|---|---|---|---|
| **OS** | Windows 10 64-bit | Windows 10 / 11 64-bit | Windows 11 64-bit |
| **CPU** | 2 cores, 1.6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 cores (Ryzen 3 / Core i3 8th gen) | 6+ cores (Ryzen 5 / Core i5) |
| **RAM** | 4 GB | 8 GB | 16 GB |
| **GPU** | Integrated with DirectX 11-class driver or OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 or better |
| **VRAM** | Shared | 1 GB | 4 GB |
| **Disk** | 350 MB free + your OMSI 2 | SSD | SSD |
| **Screen** | 1366×768 | 1920×1080 | 1920×1080 or more |
| **Expected** | ~60 fps with a 300 m view, no shadows | 60 fps with shadows, 1–2 km view | 60+ fps with everything on |

- **OMSI 2 installed** (Steam or another edition) is always required: no OMSI 2 files are included.
- **Graphics backends** — Feditor picks one by itself and falls back if it fails:
  **DirectX 12** (any DirectX 11-class GPU: NVIDIA GTX 400+, AMD HD 7000 / RX, Intel HD 4400+) →
  **Vulkan** (vkd3d-proton, Vulkan 1.1 drivers or newer) → **OpenGL 3.3+** → **WARP** (software, no GPU needed).
  Force one with `--gfx d3d12|vulkan|opengl|warp` or the **Graphics** combo in the launcher.
- **Laptop mode** turns on with ≤ 2 cores or ≤ 4.5 GB of RAM (or `FEDITOR_PERF=laptop`): no shadows,
  256 px textures, view radius up to 300 m, the 3D drawn at 75 % resolution with a sharp UI. Change anything
  afterwards and it stays as you set it. The minimum-spec numbers come from a simulation (Vega 11 limited to
  2 cores), not from a real A6: see [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- Internet is only needed for co-op over the internet, Google 3D and the update check.

## Controls

| Action | Key / mouse |
|---|---|
| Rotate the camera | Middle button (press the wheel) + drag |
| Zoom | Right button + drag up / down |
| Go to a point | Right click on the ground |
| Select | Left click |
| Move a node / object | **G** or the gizmo arrows |
| Undo / save | **Ctrl+Z** / **Ctrl+S** |
| Bus views | **F1** driver · **F2** passenger · **F3** outside · **F4** map · **Space** standard camera |
| Hide the paths while driving | **Shift+F3** |
| Walk mode | **F7** |
| Edit on foot | **Ctrl+F7** |
| Story mode's phone | **Ctrl+T** |
| All shortcuts | **Tools → Shortcuts…** |

## Performance: reaching 60 fps

Pick a lower quality in **Settings → Graphics**: it changes everything at once ([table](#one-settings-window)). To fine-tune,
in **Settings → Distance and loading** lower the **tile radius** (1–2 to edit, 3–4 to drive) and raise the **minimum
on-screen size**; in **Settings → Graphics** lower the **render scale** and the **shadow distance**, and use the **256 px
texture limit** on cards with little video memory. Fewer AI cars also help (**Settings → Traffic and bus**).

## Auto-update

On start Feditor checks GitHub for a new version and, when there is one, asks to install it before going on (with no internet, or if the installation fails, it opens all the same): it downloads, replaces its
files and restarts. Your settings and maps are not touched. To disable the check set
`FEDITOR_NO_UPDATE_CHECK=1`.

### User counter

Since 1.41, the first time you open Feditor with an internet connection it downloads a tiny text file from this repository, once per Windows user. GitHub shows how many times it was downloaded, which tells me how many people use it. No identifier is created and nothing about you, your PC or your maps is sent; GitHub sees your IP address, as it does when checking for updates. To stay out of the count, set the environment variable `FEDITOR_NO_COUNT=1` before opening it for the first time.

## FAQ

**Is it free?** Yes — free, no ads, no account, open source (AGPL-3.0). There is no paid edition.

**Do I need OMSI 2?** Yes, Feditor reads your OMSI 2 installation. It doesn't include or download OMSI
content.

**Do edited maps still work in OMSI 2?** Yes, Feditor saves the original formats (`.map`, `.sli`, `.sco`,
`global.cfg`…).

**Does it replace the OMSI 2 editor?** It complements it: you can use both on the same map.

**Will it run on my old laptop?** Probably: see [System requirements](#system-requirements). Laptop mode
turns on by itself on 2-core / 4 GB PCs.

**Linux / Mac?** Not officially (Windows only). On Linux it may run with Proton/Wine + VKD3D, no guarantees.

**My GPU has no DirectX 12.** DirectX 11-class cards work. If DirectX 12 fails, Feditor restarts with
Vulkan, then OpenGL, then WARP. Force one with `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX`, or a
`gfx_backend.txt` next to the exe.

**Does it have a virus?** No. The whole source is here and the zip is built from it. Some antivirus
programs distrust new unsigned programs; you can check the zip on [VirusTotal](https://www.virustotal.com/).

## Common problems

| Problem | Fix |
|---|---|
| Doesn't start / closes right away | Unzip **everything** (don't run it from inside the zip) into a folder you can write to. Check `logfile.log` and `crash_report.txt` next to the exe. |
| Asks for the OMSI 2 folder every time | The editor's folder must be writable (not in `Program Files`). |
| Grey objects | Their texture is still loading: wait a few seconds. |
| Low fps | See [Performance](#performance-reaching-60-fps) and update your GPU drivers. |
| A friend can't join | Use **Online (internet)** if you're not on the same network; both must allow network access. |

Found a bug? Open an [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) with `logfile.log`
and, if there is one, `crash_report.txt`.

## Building from source

You need Visual Studio 2022 (or Build Tools) with "Desktop development with C++", [CMake](https://cmake.org/)
3.24+, [vcpkg](https://github.com/microsoft/vcpkg) with `glfw3` and
`imgui[glfw-binding,dx12-binding,win32-binding]` (x64-windows), and [Rust](https://rustup.rs/) (cargo)
for openOMSI. For a release zip: Python 3 with `pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` applies Feditor's changes to openOMSI (`patches/openOMSI-feditor.patch`, see
[patches/README.md](patches/README.md)); the DLL built without them drives the AI traffic differently.
The program ends up in `build\Release\omsi_f4_viewer.exe`. For a release run `build_tools.ps1`, then
`package_release.ps1` (builds `dist\Feditor-<version>.zip`).

## The story behind Feditor

I'm **Felix**, from **Argentina**.

OMSI has been with me for a big part of my life. In the hard moments, getting into the cab, driving a route
at night with the rain on the windscreen, stopping at every stop, was what let me clear my head and breathe.
It was never "just a game" for me: it was a place to come back to.

And while I drove, I always wanted the same thing: **to build my own maps**. The streets of my city, the
lines I know by heart. But making maps for OMSI is hard — the official editor is old, slow, and you can't
test what you build without closing it and opening the game. A lot of people with great ideas give up
before finishing their first street.

**Feditor is my way of giving back what OMSI gave me**: a tool to make creating maps easier, faster and
more fun, for anyone — from someone opening the editor for the first time to the veteran map makers who
already gave us so much. If it helps one more person finish the map they dreamed of, it was worth it.

## Thanks and inspiration

- **[nEditor](https://neditor.eu/en)** by **mmiki26** — a modern map editor for OMSI 2 and **my biggest
  inspiration**. I totally admire the work behind it: it showed that OMSI mapping could feel modern again.
  If you are looking for OMSI 2 map editors, check out nEditor too. Feditor is an independent project, not
  related to it.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt and Rüdiger Hülsmann) — for creating OMSI
  and keeping it open to modding for so many years.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — the free and open simulator for OMSI 2 buses and maps.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — a simple, open map editor for openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — an editor based on openMapper, with many ideas for the streets of Buenos Aires.
- **The Blender and tools community**, who made it possible for thousands of people to create content:
  **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, import/export of `.o3d`,
  `.sco` and `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)**
  (Road-hog123), the **O3D Model Exporter** by **MichauSto**, and **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)**
  (pietr26).
- **Every map maker, modder, repainter and tester** of the OMSI community (OMSI WebDisk, strefa-omsi, Steam
  Workshop, the Spanish-speaking community and many more): you are the reason OMSI is still alive.

## Support Feditor

Feditor is free and will stay free. If it saves you hours of work and you want to help me keep improving it:

- **Cafecito (Argentina, in pesos):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (from any other country):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/FeditorOMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [open in the Binance app](https://app.binance.com/uni-qr/Um8uXgfH) or scan the first code
- **USDT, only on the BNB Smart Chain (BEP20) network:** `0xad7f264961124e760a873b073956458adb279020` (second code). Coins sent over another network can be lost.

<img src="docs/assets/donate-binance.png" width="160" alt="Binance QR code"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 address QR code">

Donating is optional and unlocks nothing: everyone gets the same editor. Thank you!

## Contact and suggestions

Ideas, suggestions, a feature you are missing, or just to say hi — I read everything:

- **Discord:** [join the Feditor server](https://discord.gg/9TWQfXzUXG) — announcements, help, suggestions and your maps
- **OMSI WebDisk:** [Feditor's page](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **Email:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (also in the editor: **Help → Suggestions and contact**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Bugs:** open an [issue](https://github.com/FelixAyram/Feditor-OMSI-2/issues) with `logfile.log` attached.

If Feditor is useful to you, a star on GitHub helps more of the OMSI community find it.

The traffic's cars are based on models by [Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), modified for Feditor; the full list is in `assets/own_cars/creditos.txt`.

## License

**Name, logo and credit** are reserved to the author, and the author asks you to get in touch before reusing the code or its logic: see `NOTICE.md` and `AGENTS.md`.

Feditor is **free software** under the **GNU Affero General Public License v3.0** (see `LICENSE`). It
uses openOMSI (AGPL-3.0) as a submodule; third-party components and their licenses are listed in
`NOTICE.md`.

OMSI and OMSI 2 are trademarks of MR Software / Aerosoft. Feditor is an independent community project,
not affiliated with or endorsed by them.

<div align="center">

Made in Argentina by **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))

[Website](https://felixayram.github.io/Feditor-OMSI-2/) · [Downloads](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Issues](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

---

**Español:** la guía completa en español está en [README.es.md](README.es.md).

<!-- keywords: OMSI 2 map editor, OMSI editor, OMSI 2 editor, nEditor alternative, nEditor OMSI, drive bus while editing,
OMSI 2 AI traffic, editor de mapas OMSI 2, editor OMSI gratis, OMSI 2 Karteneditor, OMSI Map Editor free, openOMSI,
OMSI bus simulator, OMSI 2 tools, OMSI modding, OMSI 2 mapping, splines sli, sco objects, spline creator,
OMSI 2 low end laptop, OMSI 2 OpenGL, Feditor OMSI 2, Felix Ayram -->

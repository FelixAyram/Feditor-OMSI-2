<div align="center">

<img src="docs/assets/logo.svg" alt="Logo Feditor" width="96">

# Feditor OMSI 2

**Edytuj mapę OMSI 2 i jednocześnie przejedź przez nią autobusem.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · **Polski** · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Pobierz dla systemu Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/pl/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Wideo: jak pobrać i zainstalować Feditor" width="640"></a>

**[▶ Wideo: jak pobrać i zainstalować Feditor](https://felixayram.github.io/Feditor-OMSI-2/pl/#video)**

[Strona internetowa](https://felixayram.github.io/Feditor-OMSI-2/pl/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Poradniki](https://felixayram.github.io/Feditor-OMSI-2/pl/#guides) · [Zgłoś błąd](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Wsparcie](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Okno Feditor: miasto OMSI 2 w widoku 3D z panelami edycji wokół niego" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Pomóż nam udoskonalać Feditor, dla wszystkich ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor jest darmowa i ma otwarte oprogramowanie, i tak pozostanie. Jeśli zaoszczędzisz dzięki temu godziny, kawa pomoże Ci kontynuować pracę. [Inne sposoby, aby pomóc](#support-feditor)

<a id="top-supporters"></a>

### Najwięksi zwolennicy

Dziękujemy za utrzymanie Feditor:

| | Wspierający | Kwota | Projekt / strona |
|:---:|:---|---:|:---:|
| 🥇 | **Mama Felixa** ❤️<br><sub>na Claude Max haha, Boże Narodzenie 2026</sub> | **100 USD** | Brak |
| 🥈 | **Hristofor**<br><sub>przez Ko-fi</sub> | **5 USD** | Brak |

</div>

> **Nowość: Konwertuj mapy między OMSI 2 a Proton Bus, w obie strony.** Przenieś swoją mapę OMSI do Proton Bus Simulator z ulicami, liniami autobusowymi, przystankami, ludźmi i ruchem ulicznym lub przenieś mapę Proton do OMSI i edytuj jej teren. [Zobacz, co nowego](README.md#new-in-146)

Feditor to darmowy, open-source'owy edytor map dla OMSI 2. Otwiera mapy w oryginalnej postaci i zapisuje je w oryginalnych formatach. Gdy edytor jest otwarty, możesz umieścić na mapie autobus z instalacji i nim pojechać: przesuń drogę i przejedź po niej sekundę później.

Bez reklam, bez kont, bez płatnych edycji. Potrzebujesz systemu Windows 10 lub 11 i własnej kopii OMSI 2. Jedynym oficjalnym źródłem pobierania jest strona [z wersjami](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**Na tej stronie:** [Nowości w wersji 1.50](#new-in-150) · [Co możesz zrobić](#what-you-can-do) · [Instalacja](#download-and-install) · [Wymagania](#system-requirements) · [Sterowanie](#controls) · [Wydajność](#performance-reaching-60-fps) · [FAQ](#faq) · [Kompilacja z kodu źródłowego](#building-from-source)

---

<a id="new-in-150"></a>

## Nowości w wersji 1.50

- **Warsztat.** Pobieraj autobusy i udostępniaj wygenerowane linie bez wychodzenia z Feditora. Pierwszy autobus to prezent: King Long XMQ6127G na gaz.
- **Feditor na Androida.** Otwieraj, edytuj i twórz mapy oraz jeźdź po nich na telefonie, z plikami OMSI 2, które na niego skopiujesz.
- **Lepsze ulice i skrzyżowania.** Pasy się łączą, krawężniki są równiejsze, a murów w poprzek pasów jest znacznie mniej. Dodaj linię do gotowej mapy.
- **Żywe ulice.** Ptaki, psy, liście i śmieci oraz znacznie mniej ludzi wiszących w powietrzu.
- **Hongkong w 3D.** Prawdziwe budynki Open3Dhk na generowanych mapach, wkład KF8311.

<a id="new-in-149"></a>

## Nowości w wersji 1.49

- **Twoja historia na mapie.** Chodź pieszo, bierz zlecenia w telefonie, zamów auto lub motocykl, zatrzymaj taksówkę albo wsiądź do autobusu. Kup dom, wejdź, gotuj, śpij i maluj pokoje.
- **Lepsze generowane ulice.** Każda ulica ma jedną zmierzoną szerokość, ostre zakręty dają miejsce długim autobusom, a Feditor podpowiada zatoki: akceptujesz kliknięciem.
- **Podłącz własną AI (MCP).** Może zrobić mapę, dom lub detale, zdjęcia i jazdę próbną. Domyślnie wyłączone, zmiany czekają na twoją zgodę.
- **Wspólna gra online (eksperymentalna).** Nowy ekran sesji i wiadomości w telefonie. Gdy nie masz autobusu drugiej osoby, widzisz jego kształt.
- **Konwertuj mapy i autobusy.** Mapy i autobusy między OMSI 2 a Proton Bus, w obie strony.

<a id="new-in-148"></a>

## Nowość w wersji 1.48

**Całe miasto w kilka kliknięć.** Wybierz miejsce lub linię autobusową, a Feditor zbuduje ulice, budynki, stacje, sklepy i transport na podstawie otwartych danych, dla OMSI 2 i Proton Bus Simulator.

- **Koleje podziemne:** na nowych mapach widać tunele, stacje, schody i ludzi na peronie, przez które przejeżdżają pociągi.
- **Dworce kolejowe:** perony z dachami i tabliczkami z nazwami, budynek dworca, przejazdy kolejowe i przejścia podziemne dla pieszych.
- **Sklepy, zakątki i stacje benzynowe:** witryny sklepowe i markizy według rodzaju sklepu, stoły, kioski i skrzynki pocztowe; stacje benzynowe z dystrybutorami, oświetlonym zadaszeniem i tabliczką cenową, bez nazw marek.
- **Ulice:** szerokie aleje nie są już wąskie; sygnalizacja świetlna, przystanki i latarnie wyglądają tak, jak te używane w danym kraju, a słupy tramwajowe nie stoją już na środku skrzyżowania.
- **Ukształtowanie terenu:** rzeźba terenu występująca również poza Europą, mury oporowe, ogrodzenia i stoki.
- **Kontynuuj później:** jeśli tworzenie mapy zostanie przerwane, możesz kontynuować ją przy następnym otwarciu Feditor. Po rozszerzeniu mapy przeciągnij ją, aby zaznaczyć kilka obszarów, lub zaznacz je wszystkie przyciskiem.
- **Asystent (menu Narzędzia):** wpisz „posadź drzewa po obu stronach tej ulicy” lub „wypełnij ten kwartał miasta domami”, zobacz zmianę na mapie i zastosuj ją. Działa bez internetu, w języku angielskim, hiszpańskim, portugalskim i niemieckim.
- **Podłącz sztuczną inteligencję (MCP):** Twój własny program sztucznej inteligencji może przeglądać mapę i proponować zmiany. Jest wyłączony, dopóki go nie włączysz, działa tylko na Twoim komputerze, a każda zmiana czeka na Twój „Zastosuj”, chyba że zezwolisz na inny tryb. Jedno Ctrl+Z przywraca ją.
- **Modele autobusów konwertowane między grami Proton Bus i OMSI, w obie strony:** w oknie Proton Bus, w zakładce „Autobusy”. Ekrany i niektóre przyciski poszczególnych autobusów nie są konwertowane. Przed publikacją modelu autobusu stworzonego przez kogoś innego, należy poprosić autora o zgodę.
- **Pakiet pojazdów (opcjonalnie):** teraz 37 pojazdów bez konkretnej marki, ze śmieciarkami, karetkami pogotowia, radiowozami, taksówkami i lawetą, a także metrem, pociągiem, trolejbusem i tramwajem autobusowym. Klawisz L włącza światła.
- **Deszcz i śnieg na szybach:** krople i śnieg na szybach autobusu, wycieraczki, które je oczyszczają, zaparowane szyby i kałuże, w których odbija się ulica.
- **Jazda samochodem:** autobus nie zapada się już w dziury, których nie ma, ani nie skacze podczas ładowania mapy, a trasy są wyświetlane według kierunku, a warianty trasy są wymienione osobno.
- **Ruch uliczny:** samochody nie znikają już przed kierowcą, autobusy przegubowe są traktowane z szacunkiem, a edytor rzadziej się zawiesza, gdy jest ich dużo.
- **Kreator krzywych:** modeluj ulicę lub tor, patrząc na wynik za pomocą kamery WASD, cofaj i ponawiaj. Tekstury obiektu można zmienić i obejrzeć przed zapisaniem.
- **Znaki w innych alfabetach:** teksty, które nie pasują do języka systemu Windows, są zapisywane w całości.
- **Vulkan na większej liczbie kart:** Feditor samodzielnie wyszukuje wersję obsługiwaną przez Twoją kartę i ją zapamiętuje.

Po zainstalowaniu pakietu pojazdów Feditor kopiuje jego pojazdy do folderów OMSI 2. Nie zastępuje on żadnych Twoich danych. Mapy utworzone we wcześniejszych wersjach należy zaktualizować lub wygenerować ponownie, aby uwzględnić zmiany.

Informacje o wszystkich wcześniejszych wersjach znajdują się w pliku [README w wersji angielskiej](README.md#new-in-147).

<a id="what-you-can-do"></a>

## Co możesz zrobić

<a id="drive-a-bus-inside-the-editor"></a>

### Prowadź autobus w edytorze

Wybierz dowolny autobus z instalacji OMSI 2, umieść go na mapie i jedź nim – z silnikiem, skrzynią biegów, dźwiękami, fizyką i skryptami włącznie. Edytor nigdy się nie zamyka: wybierz krzywą, przesuń obiekt lub zmień porę dnia, gdy autobus jest w ruchu.

- **Kamery OMSI w kabinie kierowcy** z poziomu autobusu `.bus` (klawisz F1: miejsce kierowcy; klawisz F2: miejsce pasażera; klawisz F3: widok zewnętrzny; klawisz F4: widok swobodny mapy), obracanie głowy za pomocą myszki, precyzyjny zoom jak w OMSI.
- **Działające lustra**, renderowane jak openOMSI.
- **Dzień i noc**: światła przednie, oświetlenie wnętrza i deska rozdzielcza świecą tak jak w grze.
- Zatrzymaj się, naciśnij klawisz **F7**, wysiądź i idź pieszo; poruszaj autobusem jak każdym innym obiektem; naciśnij ponownie **klawisz F7**, aby wrócić do środka.
- **Automatyczny kierowca**: pozwól sztucznej inteligencji prowadzić autobus podczas całej trasy — po przystankach, sygnalizacji świetlnej i wszystkim innym.

![Widok z siedzenia kierowcy autobusu w ruchu ulicznym, z lewym lusterkiem pokazującym ulicę za pojazdem](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Widok nocny z siedzenia kierowcy autobusu">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="Autobus nocą obok oświetlonej stacji benzynowej">
</p>

<a id="watch-the-traffic-flow"></a>

### Obserwuj przepływ ruchu

Samochody AI i rozkłady jazdy autobusów AI sterują mapą z otwartym edytorem: od razu widzisz, czy skrzyżowanie, pas ruchu lub program sygnalizacji świetlnej działa. Kliknij samochód AI, aby go sprawdzić lub usunąć, kliknij zaparkowany samochód, aby wybrać jego parking, śledź lub przejmij dowolny autobus z rozkładem jazdy.**Tools → AI buses (timetable)** Pomiędzy nimi poruszają się motocykle, rowery i hulajnogi elektryczne, a samochody wyprzedzają i parkują wzdłuż krawężnika.

<a id="edit-roads-objects-and-paths"></a>

### Edytuj drogi, obiekty i ścieżki

- **Splajny (`.sli`)**: przesuwaj, obracaj, łącz i przebudowuj drogi za pomocą gadżetów; nachylenie, pochylenia i przechylenie na każdym końcu; zobacz pasy ruchu dla samochodów i pieszych narysowane na górze.
- **Obiekty (`.sco`)**: wybierz dowolny obiekt, aby zobaczyć jego siatki, tekstury i poziomy szczegółowości; przesuń, obróć, skopiuj, zastąp wszystkie kopie naraz, umieść prefabrykaty.
- **Edytor ścieżek**: edytuj ścieżki AI obiektu na miejscu, za pomocą dynamicznego modelu szkieletowego; *AA* automatycznie wypełnia luki między pasami.
- **Strzałki trasy** (**Narzędzia → Strzałki trasy**): rozmieszczaj strzałki gry wzdłuż trasy, zmieniaj je lub usuwaj.
- Kafelki, teren, punkty wejścia, trasy i rozkłady jazdy, stacje, sygnały, parkingi; cofnij (**Ctrl+Z**) i zapisz (**Ctrl+S**) w oryginalnych formatach OMSI 2.

![Edycja krzywej drogi: gadżet, strzałki pasów ruchu i geometria krzywej na panelu bocznym](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Budynek wybrany w edytorze">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="Panel torów i rozkładu jazdy">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Edytuj autobus na żywo (Narzędzia → Edytuj autobus)

Mając autobus na mapie, otwórz **Autobus** kartę i dostosuj ją podczas działania:

- **Kamery**: każda kamera kierowcy, pasażera i lusterka – pozycja, obrót, pole widzenia, odchylenie, pochylenie. Wybierz jedną i patrz przez nią, zmieniając jej położenie.
- **Komora kolizyjna** i **zawieszenie**: rozmiar i środek ciężkości, masa, środek ciężkości, każda oś (sprężyny, amortyzatory, rozmiar kół, oś napędzana). Komora, kamery i koła są narysowane na autobusie w 3D.
- **Gadżety**: kliknij kamerę lub światło w 3D (lub na liście) i przeciągnij strzałki X/Y/Z, aby je przesunąć.
- **Dodaj** kamery kierowcy, pasażera i lusterka, a także **duplikuj** światła (kopia idzie na drugą stronę).
- **Światła**: wszystkie światła modelu, oznaczone w 3D i przełączalne w celu ich przetestowania; przesunięte i nowe światła są zapisywane do `model.cfg` (za pomocą `.bak`), a autobus jest odkładany na swoje miejsce, aby je pokazać.
- **Ponowne malowanie**: zmień skórkę autobusu z listy. Zostanie ona umieszczona z powrotem na miejscu z nową farbą.
- Przy wyjściu pojawia się pytanie, czy zaktualizować `.bus`: najpierw tworzone jest a `.bak`, plik zachowuje kodowanie i zakończenia wierszy, a przepisywane są tylko zmienione liczby.

![Tryb edycji autobusu na mapie: pole kolizji, osie, kamery i każde światło modelu zaznaczone w 3D](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Tryb edycji autobusu: lista kamer, pole kolizji i zawieszenie">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Patrząc przez kamerę kierowcy podczas edycji">
</p>

<a id="bus-picker-with-live-preview"></a>

### Wybór autobusu z podglądem na żywo

Przeglądaj wszystkie swoje autobusy dzięki podglądowi 3D stworzonemu przez openOMSI, nowe malowania pogrupowane jak w grze, przegubowe autobusy z obiema połówkami.

![Wybór autobusu z podglądem 3D i listą pomalowań](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Twórzcie mapy razem (w trybie współpracy)

Kilka osób edytuje **tę samą mapę jednocześnie**, każda na swoim komputerze, przez sieć LAN lub internet (automatyczny tunel Cloudflare, bez przekierowywania portów). Panel boczny → **Sesja** → **Utwórz pokój** → **Zaproś** → skopiuj kod; znajomi wkleją go **Dołącz kodem**.

<a id="spline-creator-build-your-own-roads"></a>

### Kreator krzywych (buduj własne drogi)

Osobne narzędzie (**Narzędzia → Kreator spline'ów**) aby utworzyć nowe `.sli` splajny drogowe od podstaw lub z istniejącej: narysuj przekrój w 2D, zobacz drogę w 3D podczas jej budowy, przypisz tekstury, pasy i ścieżki oraz użyj prowadnic wysokości (krawężnik, nawierzchnia), aby profil był zgodny z OMSI. Pozostaje płynny dzięki setkom profili i ciężkim teksturom 4K (ładują się w tle), a także ma ciemne, jasne i kawowe motywy.

![Kreator splajnów: przekrój 2D, podgląd 3D i lista profili](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3D jako punkt odniesienia

Pobierz trójwymiarowe budynki, drzewa i ukształtowanie terenu z rzeczywistego miejsca (np. z Google Earth) i wyświetl je w układzie z kafelkiem, dzięki czemu możesz śledzić rzeczywiste ulice i budynki podczas mapowania. Krycie i wysokość można regulować jednym kliknięciem; nic nie jest zapisywane na mapie.

![Budynki 3D Google nad dzielnicą Berlin-Spandau, wyrównane z liniami krzywych na mapie](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Przeglądarka map i łączenie map

Edytor otwiera się bezpośrednio w **przeglądarce map**: każda zainstalowana mapa z obrazkiem, liczbą kafelków i informacją, czy korzysta ze współrzędnych świata. Następnie można utworzyć nową mapę z szablonu OMSI lub **połączyć dwie mapy w jedną** (**Mapy → Połącz mapy…**): przeciągnij i obróć drugą mapę nad podglądem kafelka z drogami i torami, zobacz odległość i nakładające się kafelki, wybierz kafelki mostu (automatycznie lub klikając) i dopasuj wysokości. Obiekty, linie krzywe, teren, punkty wejścia, linie, trasy, podróże i przystanki zostaną połączone; oryginalne mapy pozostaną niezmienione.

![Przeglądarka map: każda zainstalowana mapa, a także funkcje Utwórz mapę i Scal mapy](docs/assets/screens/map-browser.jpg)

![Łączenie map: druga mapa przeciągnięta i obrócona obok pierwszej, kafelki mostu i elementy sterujące wysokością](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### I więcej

- **Tryb spaceru** (**F7**): spacer po mapie. **Ctrl+F7** umożliwia edycję pieszo za pomocą celownika.
- **Przyciągaj za pomocą kombinacji klawiszy Ctrl+Alt** podczas przesuwania (G): obiekt lub krzywa jest przyciągana do najbliższego wierzchołka 3D, krawędzi lub ściany.
- **Wyrównaj do poniższej linii krzywej** i **dopasuj do powierzchni poniżej** w przypadku linii krzywych położonych nad mostami lub innymi drogami.
- **Zdjęcia lotnicze** i Google 3D także w przypadku klasycznych map: redaktor za pierwszym razem pyta, gdzie znajduje się mapa.
- **Pakowacz map**: spakuj mapę ze wszystkim, czego używa, opcjonalnie pomijając podstawową grę i dodatek do platformy Steam.
- **Kreator krzywych** z podglądem 3D, `.o3d` edytor siatki, SLI → `.sco` wypiek.
- **DirectX 12, Vulkan lub OpenGL** oraz **tryb laptopa** dla komputerów 2-rdzeniowych/4 GB.
- **Mokre drogi**: gdy pada deszcz, asfalt, bruk i chodniki stają się ciemniejsze i odbijają niebo, słońce i światło latarni ulicznych. Po deszczu drogi powoli wysychają.
- **Widok ulicy** w edytorze.
- Niebo, pogoda, pory roku, mgła i kaskadowe cienie; **automatyczna aktualizacja**.

![Menu Narzędzia](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Dlaczego Feditor

| | Feditor OMSI 2 | Oryginalny edytor OMSI 2 |
|---|---|---|
| Cena | **Bezpłatny** | Jest w zestawie z grą |
| Prowadź autobus i edytuj | **Tak**, symulacja openOMSI, kamery na fotelu kierowcy, lusterka | Nie (tylko w grze) |
| Ruch AI podczas edycji | **Tak**: samochody, zaparkowane samochody, autobusy rozkładowe | Nie |
| Grafika | DirectX 12, Vulkan lub OpenGL; kaskadowe cienie, MSAA, SMAA, mgła, niebo i pora dnia | DirectX 9 |
| Laptopy z niższej półki | **Tryb laptopa**: docelowa liczba 60 kl./s na komputerze 2-rdzeniowym/4 GB | — |
| Wydajność | Wielowątkowe strumieniowanie, cel 60 kl./s z kilkoma kafelkami w widoku | Pojedynczy wątek |
| Edycja kooperacyjna | **Tak** (LAN lub internet) | Nie |
| Przejdź mapę / edytuj pieszo | Tak | Nie |
| Spakuj mapę z jej zależnościami | Tak, bez podstawowej gry/zawartości DLC | Nie |
| Oprogramowanie typu open source | Tak (AGPL-3.0) | Nie |

<a id="download-and-install"></a>

## Pobierz i zainstaluj

1. Pobierz `Feditor-<version>.zip` z **[wydań](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** (nie z „kodu źródłowego”).
2. Rozpakuj plik do folderu, w którym możesz zapisywać, np. `C:\Games\Feditor` (unikaj `Program Files`).
3. Uruchomić **`omsi_f4_viewer.exe`**.

Nic więcej do zainstalowania: plik ZIP zawiera środowisko uruchomieniowe Visual C++, shadery, czcionki, kreator krzywych i program do pakowania map z własnym Pythonem. Instalacja OMSI 2 nie zostanie zmieniona, dopóki nie zapiszesz mapy.

Jeśli filtr Windows SmartScreen wyświetli komunikat „System Windows ochronił Twój komputer”, kliknij **Więcej informacji → Uruchom mimo to** (dzieje się tak w przypadku każdego nowego programu, który nie został podpisany płatnym certyfikatem).

<a id="first-start"></a>

### Pierwsze uruchomienie

1. Wybierz **folder OMSI 2** (ten z `Omsi.exe`). Zostanie zapamiętany.
2. Wybierz **mapę** i punkt **wejścia**.
3. Wybierz **edycję** lub **tylko podgląd**. Zapisz za pomocą **Ctrl+S**.

Wskazówka: przed edycją mapy, która Cię interesuje, skopiuj jej folder do `OMSI 2\maps`.

<a id="system-requirements"></a>

## Wymagania systemowe

> [!IMPORTANT]
> **Feditor działa na komputerach o średniej mocy.** Została zaprojektowana i przetestowana na laptopie z 2-rdzeniowym procesorem, 4 GB pamięci RAM i zintegrowaną kartą graficzną (AMD A6-9220C / Radeon R5). Na takich komputerach automatycznie włącza się **tryb laptopa.**

| | **Minimalny** (tryb laptopa) | **Polecane** | **Idealny** (duże mapy, jazda, tryb współpracy) |
|---|---|---|---|
| **System operacyjny** | Windows 10 64-bit | Windows 10 / 11 64-bit | Windows 11 64-bit |
| **Procesor** | 2 rdzenie, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 rdzenie (Ryzen 3 / Core i3 8. generacji) | 6+ rdzeni (Ryzen 5 / Core i5) |
| **Pamięć RAM** | 4 GB | 8 GB | 16 GB |
| **GPU** | Zintegrowany ze sterownikiem klasy DirectX 11 lub OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 lub lepsza |
| **Pamięć VRAM** | Udostępnione | 1 GB | 4 GB |
| **Dysk** | 350 MB wolnego miejsca + Twój OMSI 2 | SSD | SSD |
| **Ekran** | 1366×768 | 1920×1080 | 1920×1080 lub więcej |
| **Oczekiwana wydajność** | ~60 fps z widokiem 300 m, bez cieni | 60 kl./s z cieniami, widok 1–2 km | 60+ fps przy włączonym wszystkim |

- **Zawsze wymagana jest instalacja OMSI 2** (Steam lub inna edycja): pliki OMSI 2 nie są dołączone.
- **Zaplecze graficzne** — Feditor wybiera jedno samodzielnie i w razie niepowodzenia próbuje kolejnego: **DirectX 12** (dowolny procesor graficzny klasy DirectX 11: NVIDIA GTX 400+, AMD HD 7000/RX, Intel HD 4400+) → **Vulkan** (sterowniki vkd3d-proton, Vulkan 1.1 lub nowsze) → **OpenGL 3.3+** → **WARP** (programowe, GPU nie jest wymagane). Aby wymusić jedno, użyj **Grafika** listę w programie uruchamiającym lub tę opcję: `--gfx d3d12|vulkan|opengl|warp`.
- **Tryb laptopa** włącza się przy ≤ 2 rdzeniach lub ≤ 4,5 GB pamięci RAM (lub `FEDITOR_PERF=laptop`): brak cieni, tekstury 256 px, promień widzenia do 300 m, grafika 3D rysowana w rozdzielczości 75% z ostrym interfejsem użytkownika. Po wprowadzeniu jakichkolwiek zmian ustawienia pozostają niezmienione. Minimalne parametry pochodzą z symulacji (Vega 11 ograniczona do 2 rdzeni), a nie z rzeczywistego procesora A6: patrz [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- Dostęp do Internetu jest potrzebny jedynie do współpracy przez Internet, korzystania z Google 3D i sprawdzania aktualizacji.

<a id="controls"></a>

## Elementy sterujące

| Akcja | Klawisz / mysz |
|---|---|
| Obróć kamerę | Środkowy przycisk (naciśnij kółko) + przeciągnij |
| Powiększenie | Prawy przycisk + przeciągnięcie w górę / w dół |
| Idź do punktu | Kliknij prawym przyciskiem myszy na ziemi |
| Wybierz | Kliknij lewym przyciskiem myszy |
| Przesuń węzeł/obiekt | **G** lub strzałki Gizmo |
| Cofnij / zapisz | **Ctrl+Z** / **Ctrl+S** |
| Widoki autobusów | **F1** Widok kierowcy · **F2** Widok pasażera · **F3** Widok z zewnątrz · **F4** Widok mapy · **Spacja** Standardowy aparat |
| Ukryj ścieżki podczas jazdy | **Shift+F3** |
| Tryb chodzenia | **F7** |
| Edytuj pieszo | **Ctrl+F7** |
| Telefon w trybie fabularnym | **Ctrl+T** |
| Wszystkie skróty | **Narzędzia → Skróty…** |

<a id="performance-reaching-60-fps"></a>

## Wydajność: osiągnięcie 60 fps

Wybierz niższą jakość w **Ustawienia → Grafika**:zmienia wszystko naraz ([tabela](README.md#one-settings-window)). Aby dostroić, w **Ustawienia → Odległość i wczytywanie** zmniejsz **promień kafelka** (1–2 do edycji, 3–4 do jazdy) i zwiększ **minimalny rozmiar na ekranie**;**Ustawienia → Grafika** Zmniejsz **skalę renderowania** i **odległość cienia** oraz użyj **limitu tekstur 256 px** na kartach z małą pamięcią wideo. Mniej samochodów AI również pomaga (**Ustawienia → Ruch i autobus**).

<a id="auto-update"></a>

## Automatyczna aktualizacja

Podczas uruchamiania Feditor sprawdza GitHub pod kątem nowej wersji i, jeśli jest dostępna, prosi o jej zainstalowanie przed kontynuacją (bez internetu lub jeśli instalacja się nie powiedzie, program i tak się uruchamia): pobiera, zastępuje pliki i uruchamia się ponownie. Ustawienia i mapy pozostają nienaruszone. Aby wyłączyć sprawdzanie, ustaw `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### Licznik użytkowników

Od wersji 1.41, przy pierwszym uruchomieniu Feditor z połączeniem internetowym pobiera ona niewielki plik tekstowy z tego repozytorium, raz na użytkownika systemu Windows. GitHub pokazuje, ile razy plik został pobrany, co mówi mi, ile osób z niego korzysta. Nie jest tworzony żaden identyfikator i nie są wysyłane żadne informacje o Tobie, Twoim komputerze ani mapach; GitHub widzi Twój adres IP, tak jak podczas sprawdzania dostępności aktualizacji. Aby uniknąć uwzględnienia w tym zliczaniu, ustaw zmienną środowiskową `FEDITOR_NO_COUNT=1` przed pierwszym uruchomieniem.

<a id="faq"></a>

## FAQ

**Czy jest darmowy?** Tak — darmowy, bez reklam, bez konta, open source (AGPL-3.0). Nie ma wersji płatnej.

**Czy potrzebuję OMSI 2?** Tak, Feditor odczytuje instalację OMSI 2. Nie zawiera ani nie pobiera zawartości OMSI.

**Czy edytowane mapy nadal działają w OMSI 2?** Tak, Feditor zapisuje oryginalne formaty (`.map`, `.sli`, `.sco`, `global.cfg`…).

**Czy zastępuje edytor OMSI 2?** Raczej go uzupełnia: można używać obu na tej samej mapie.

**Czy będzie działać na moim starym laptopie?** Prawdopodobnie: patrz [Wymagania systemowe](#system-requirements). Tryb laptopa włącza się automatycznie w komputerach z 2 rdzeniami i 4 GB pamięci.

**Linux / Mac?** Oficjalnie nie (tylko Windows). Na Linuksie może działać z Proton/Wine + VKD3D, bez gwarancji.

**Mój procesor graficzny nie obsługuje DirectX 12.** Karty klasy DirectX 11 działają. Jeśli DirectX 12 zawiedzie, Feditor uruchomi się ponownie z Vulkanem, następnie OpenGL, a na końcu WARP. Wymuś jeden za pomocą `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX`, lub `gfx_backend.txt` obok pliku exe.

**Czy ma wirusa?** Nie. Cały kod źródłowy znajduje się tutaj, a plik ZIP został z niego zbudowany. Niektóre programy antywirusowe nie ufają nowym, niepodpisanym programom; plik ZIP można sprawdzić na [VirusTotal](https://www.virustotal.com/).

<a id="common-problems"></a>

## Typowe problemy

| Problem | Napraw |
|---|---|
| Nie uruchamia się / zamyka się od razu | Rozpakuj **wszystko** (nie uruchamiaj z archiwum) do folderu, w którym możesz zapisywać. Zaznacz `logfile.log` i `crash_report.txt` obok pliku exe. |
| Za każdym razem prosi o folder OMSI 2 | Folder edytora musi być zapisywalny (nie w `Program Files`). |
| Szare obiekty | Ich tekstura nadal się ładuje: zaczekaj kilka sekund. |
| Niska liczba klatek na sekundę (FPS) | Zobacz [Wydajność](#performance-reaching-60-fps) i zaktualizuj sterowniki GPU. |
| Przyjaciel nie może dołączyć | Użyj **Online (internet)** Jeśli nie jesteś w tej samej sieci, obie strony muszą zezwolić na dostęp do sieci. |

Znalazłeś błąd? Zgłoś [problem](https://github.com/FelixAyram/Feditor-OMSI-2/issues), a `logfile.log` jeśli tak, `crash_report.txt`.

<a id="building-from-source"></a>

## Kompilacja z kodu źródłowego

Potrzebujesz programu Visual Studio 2022 (lub narzędzi do kompilacji) z pakietem „Programowanie pulpitu w C++”, [CMake](https://cmake.org/) 3.24+, [vcpkg](https://github.com/microsoft/vcpkg) (x64-windows) z następującymi pakietami: `glfw3` i `imgui[glfw-binding,dx12-binding,win32-binding]`. Do kompilacji openOMSI potrzebujesz również [Rusta](https://rustup.rs/). Aby uzyskać plik zip z wydaniem: Python 3 z `pip install pyinstaller pygame moderngl Pillow`.

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` Stosuje zmiany Feditor w openOMSI (`patches/openOMSI-feditor.patch` patrz [patches/README.md](patches/README.md)); biblioteka DLL zbudowana bez nich inaczej steruje ruchem AI. Program kończy się w `build\Release\omsi_f4_viewer.exe`. W przypadku uruchomienia wersji `build_tools.ps1`, `package_release.ps1` (kompiluje `dist\Feditor-<version>.zip`).

<a id="the-story-behind-feditor"></a>

## Historia Feditor

Nazywam się **Felix** i pochodzę z **Argentyny**.

OMSI towarzyszy mi od dawna. W trudnych chwilach wsiadanie do kabiny kierowcy, jazda nocą z deszczem za szybą i zatrzymywanie się na każdym przystanku pozwalało mi oczyścić umysł i odetchnąć. To nigdy nie była dla mnie „tylko gra”: to było miejsce, do którego wracałem.

A kiedy jeździłem, zawsze pragnąłem tego samego: **tworzenia własnych map**. Ulic mojego miasta, linii, które znam na pamięć. Ale tworzenie map do OMSI jest trudne — oficjalny edytor jest stary, powolny i nie da się przetestować tego, co się stworzy, bez jego zamknięcia i ponownego uruchomienia gry. Wielu ludzi z świetnymi pomysłami rezygnuje, zanim ukończy swoją pierwszą ulicę.

**Feditor to mój sposób na odwdzięczenie się za to, co dał mi OMSI**: narzędzie, które sprawia, że tworzenie map jest łatwiejsze, szybsze i przyjemniejsze dla każdego — od kogoś, kto otwiera edytor po raz pierwszy, po weteranów tworzenia map, którzy już tak wiele nam dali. Jeśli dzięki temu choć jedna osoba dokończy mapę, o której marzyła, to było warto.

<a id="thanks-and-inspiration"></a>

## Dziękuję i inspiruję

- **[nEditor](https://neditor.eu/en)** autorstwa **mmiki26** — nowoczesny edytor map do OMSI 2 i **moja największa inspiracja**. Jestem pełen podziwu dla pracy, jaka za nim stoi: pokazał, że mapowanie w OMSI może znów nabrać nowoczesnego charakteru. Jeśli szukasz edytorów map do OMSI 2, sprawdź również nEditor. Feditor to niezależny projekt, niezwiązany z nim.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt i Rüdiger Hülsmann) — za stworzenie OMSI i utrzymywanie go otwartym na modyfikacje przez tyle lat.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — darmowy i otwarty symulator autobusów i map OMSI 2.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — prosty, otwarty edytor map dla openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — edytor bazujący na openMapperze, zawierający wiele pomysłów na ulice Buenos Aires.
- **Społeczność użytkowników Blendera i narzędzi**, dzięki której tysiące osób mogło tworzyć treści: **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, import/eksport `.o3d` i `.sco`) `.cfg`, **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), **O3D Model Exporter** autorstwa **MichauSto** i **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- **Każdy twórca map, modder, repainter i tester** społeczności OMSI (OMSI WebDisk, strefa-omsi, Steam Workshop, społeczność hiszpańskojęzyczna i wielu innych): dzięki Wam OMSI wciąż żyje.

<a id="support-feditor"></a>

## Wsparcie dla Feditor

Feditor jest darmowa i pozostanie darmowa. Jeśli zaoszczędzi Ci to wiele godzin pracy i chcesz pomóc mi w jej dalszym ulepszaniu:

- **Cafecito (Argentyna, w pesos):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (z dowolnego innego kraju):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/Feditor](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [otwórz w aplikacji Binance](https://app.binance.com/uni-qr/Um8uXgfH) lub zeskanuj pierwszy kod
- **USDT, tylko w sieci BNB Smart Chain (BEP20):** `0xad7f264961124e760a873b073956458adb279020` (drugi kod). Monety wysłane przez inną sieć mogą zostać utracone.

<img src="docs/assets/donate-binance.png" width="160" alt="Kod QR Binance"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="Kod QR adresu USDT BEP20">

Darowizna jest opcjonalna i niczego nie odblokowuje: każdy otrzymuje tego samego edytora. Dziękujemy!

<a id="contact-and-suggestions"></a>

## Kontakt i sugestie

Pomysły, sugestie, funkcja, której Ci brakuje, albo po prostu chęć przywitania się — czytam wszystko:

- **Discord:** [dołącz do serwera Feditor](https://discord.gg/9TWQfXzUXG) — ogłoszenia, pomoc, sugestie i Twoje mapy
- **OMSI WebDisk:** [strona Feditor](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **E-mail:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (również w edytorze:**Pomoc → Sugestie i kontakt**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Błędy:** otwórz [zgłoszenie](https://github.com/FelixAyram/Feditor-OMSI-2/issues) z `logfile.log` załącznikiem.

Jeśli aplikacja Feditor okazała się dla Ciebie przydatna, gwiazdka na GitHubie pomoże większej liczbie członków społeczności OMSI ją znaleźć.

Samochody w ruchu drogowym oparte są na modelach [Daniela Zhabotinsky'ego](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), zmodyfikowanych dla Feditor; pełna lista znajduje się w `assets/own_cars/creditos.txt`.

<a id="license"></a>

## Licencja

**Nazwa, logo i prawa autorskie** są zastrzeżone dla autora. Autor prosi o kontakt przed ponownym wykorzystaniem kodu lub jego logiki: zobacz `NOTICE.md` i `AGENTS.md`.

Feditor to **wolne oprogramowanie** na **licencji GNU Affero General Public License v3.0** (zobacz `LICENSE`). Wykorzystuje openOMSI (AGPL-3.0) jako podmoduł; lista komponentów firm trzecich i ich licencji znajduje się w `NOTICE.md`.

OMSI i OMSI 2 są znakami towarowymi MR Software / Aerosoft. Feditor to niezależny projekt społecznościowy, niezwiązany z nimi ani przez nie wspierany.

<div align="center">

Wyprodukowano w Argentynie przez **Felixa Ayrama** ([@FelixAyram](https://github.com/FelixAyram))

[Strona internetowa](https://felixayram.github.io/Feditor-OMSI-2/) · [Pliki do pobrania](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Problemy](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

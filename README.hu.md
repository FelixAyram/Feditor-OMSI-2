<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor logó" width="96">

# Feditor OMSI 2

**Szerkeszd meg az OMSI 2 térképet, és vezess át rajta egy buszt egyszerre.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · **Magyar** · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Letöltés Windowsra](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/hu/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Videó: a Feditor letöltése és telepítése" width="640"></a>

**[▶ Videó: a Feditor letöltése és telepítése](https://felixayram.github.io/Feditor-OMSI-2/hu/#video)**

[Weboldal](https://felixayram.github.io/Feditor-OMSI-2/hu/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Útmutatók](https://felixayram.github.io/Feditor-OMSI-2/hu/#guides) · [Hiba jelentése](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Támogatás](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="A Feditor ablak: egy OMSI 2 város 3D nézetben a körülötte lévő szerkesztőpanelekkel" width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Segítsd a Feditort jobbá válni, mindenki számára ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

A Feditor ingyenes és nyílt forráskódú, és ez így is marad. Ha órákat takarít meg vele, egy kávé segít a munkában. [További lehetőségek a segítségnyújtásra](#support-feditor)

<a id="top-supporters"></a>

### Kiemelt támogatók

Köszönöm, hogy működteted a Feditort:

| | Támogató | Összeg | Projekt / web |
|:---:|:---|---:|:---:|
| 🥇 | **Felix anyukája** ❤️<br><sub>Claude Maxra, haha, 2026 karácsonya</sub> | **100 USD** | Nincs |
| 🥈 | **Hristofor**<br><sub>Ko-fi</sub> | **5 USD** | Nincs |

</div>

> **Újdonság: térképek konvertálása az OMSI 2 és a Proton Bus között, mindkét irányban.** Vidd magaddal az OMSI térképedet a Proton Bus Simulatorba az utcáival, buszjárataival, buszmegállóival, embereivel és forgalmával együtt, vagy hozz be egy Proton térképet az OMSI-ba, és szerkesztheted a tereptárgyait. [Nézd meg az újdonságokat!](README.md#new-in-146)

A Feditor egy ingyenes, nyílt forráskódú térképszerkesztő az OMSI 2-höz. A térképeket eredeti állapotukban nyitja meg, és eredeti formátumukban menti el őket. Amíg a szerkesztő meg van nyitva, elhelyezhetsz egy buszt a telepítésedből a térképen, és elvezetheted: elmozdíthatsz egy utat, és egy másodperccel később áthajthatsz rajta.

Nincsenek hirdetések, nincsenek fiókok, nincs fizetős kiadás. Windows 10 vagy 11 rendszerre és az OMSI 2 saját példányára van szükséged. Az egyetlen hivatalos letöltési lehetőség a [Kiadások](https://github.com/FelixAyram/Feditor-OMSI-2/releases) oldal.

**Ezen az oldalon:** [Újdonságok az 1.50-as verzióban](#new-in-150) · [Mit tehetsz](#what-you-can-do) · [Telepítés](#download-and-install) · [Követelmények](#system-requirements) · [Vezérlők](#controls) · [Teljesítmény](#performance-reaching-60-fps) · [GYIK](#faq) · [Fordítás forráskódból](#building-from-source)

---

<a id="new-in-150"></a>

## Újdonságok az 1.50-es verzióban

- **Műhely.** Tölts le buszokat és oszd meg a generált vonalaidat közvetlenül a Feditorból. Az első busz ajándék: a földgázos King Long XMQ6127G.
- **Feditor Androidra.** Nyiss meg, szerkessz és készíts térképeket, és vezess rajtuk a telefonodon, a rámásolt OMSI 2 fájlokkal.
- **Jobb utcák és kereszteződések.** A sávok összeérnek, a szegélyek egyenletesebbek, és és sokkal kevesebb fal áll keresztben a sávokon. Adj vonalat egy kész térképhez.
- **Élő utcák.** Madarak, kutyák, levelek és szemét, és sokkal kevesebb levegőben lebegő ember.
- **Hongkong 3D-ben.** Az Open3Dhk valódi épületei a generált térképeken, KF8311 hozzájárulása.

<a id="new-in-149"></a>

## Újdonságok az 1.49-es verzióban

- **A te történeted a térképen.** Gyalogolj, vállalj munkát a telefonon, hívj autót vagy motort, ints le egy taxit vagy szállj buszra. Vegyél házat, menj be, főzz, aludj és fesd ki a szobákat.
- **Jobb generált utcák.** Minden utca egyetlen mért szélességet tart, az éles kanyarokban elférnek a hosszú buszok, és a Feditor javasolja a buszöblöket: egy kattintással elfogadod.
- **Csatlakoztasd a saját MI-det (MCP).** Készíthet térképet, házat vagy részleteket, fotókat és próbautat. Alapból ki van kapcsolva, a változások a jóváhagyásodra várnak.
- **Közös online játék (kísérleti).** Új munkamenet-képernyő és üzenetek a telefonon. Ha nincs meg a másik busza, az alakját látod.
- **Térképek és buszok átalakítása.** Térképek és buszok az OMSI 2 és a Proton Bus között, mindkét irányba.

<a id="new-in-148"></a>

## Újdonság az 1.48-as verzióban

**Egy egész város néhány kattintással.** Válassz egy helyet vagy egy buszjáratot, és a Feditor nyílt adatokból megépíti az utcákat, épületeket, állomásokat, üzleteket és közlekedést az OMSI 2-höz és a Proton Bus Simulatorhoz.

- **Földalatti vasutak:** az új térképeken láthatók az alagutak, állomások, lépcsők és a peronon tartózkodó emberek, akiken vonatok közlekednek.
- **Vasútállomások:** tetős és névtáblás peronok, állomásépület, vasúti átjárók és gyalogos aluljárók.
- **Üzletek, zugok és benzinkutak:** kirakatok és napellenzők üzlettípusonként, asztalok, kioszkok és postaládák; benzinkutak kúttal, megvilágított előtetővel és ártáblával, márkanevek nélkül.
- **Utcák:** a széles sugárutakat már nem húzzák keskenyre; a közlekedési lámpák, a megállók és az utcai lámpák úgy néznek ki, mint amilyeneket az egyes országokban használnak, és a villamospóznák már nem állnak a kereszteződés közepén.
- **Terep:** Európán kívüli domborzat is, támfalak, kerítések és lejtők.
- **Folytatás később:** ha a térkép készítése megszakad, a Feditor következő megnyitásakor folytathatja. Térkép kibontásakor húzással jelölhet ki több területet, vagy egy gombbal jelölheti ki az összeset.
- **Segéd (Eszközök menü):** írd be, hogy „ültessen fákat az utca mindkét oldalára” vagy „töltse meg ezt a várostömböt házakkal”, nézze meg a változást a térképen, és alkalmazza. Internet nélkül működik, angol, spanyol, portugál és német nyelven.
- **Csatlakoztass egy MI-t (MCP):** egy saját MI programod megtekintheti a térképet és módosításokat javasolhat. Ki van kapcsolva, amíg be nem kapcsolod, csak a számítógépeden belül működik, és minden módosítás az „Alkalmaz” gombra vár, hacsak másképp nem engedélyezed. Egy Ctrl+Z billentyűkombinációval visszaállítható.
- **A Proton Bus és az OMSI játékok között mindkét irányban konvertált buszmodellek** a Proton Bus ablakban, a "Buszok" fülön találhatók. Az egyes buszok képernyői és néhány gombja nincsenek konvertálva. Kérd meg a szerző engedélyét, mielőtt más által készített buszmodellt publikálnál.
- **Járműcsomag (opcionális):** most 37 márkajelzés nélküli jármű, kukásautókkal, mentőautókkal, járőrkocsikkal, taxikkal és egy vontatóval, valamint egy metróval, egy vonattal, egy trolibusszal és egy buszvillamossal. Az L kulcs bekapcsolja a fényszórókat.
- **Eső és hó az üvegen:** cseppek és hó a busz ablakain, ablaktörlők, amik kitisztítják őket, ablakok, amik bepárásodnak, és pocsolyák, amikben visszaverődik az utca színe.
- **Vezetés:** a busz már nem süllyed bele olyan lyukakba, amelyek nincsenek ott, és nem ugrik fel a térkép betöltése közben, az útvonalak pedig irányonként vannak felsorolva, az útvonalváltozatok külön-külön felsorolva.
- **Forgalom:** az autók már nem tűnnek el előled, tiszteletben tartják a csuklós buszok hátsó részét, és a szerkesztő kevésbé fagy le, ha sokan vannak.
- **Spline készítő:** modellezz egy utcát vagy egy pályát, miközben nézed az eredményt WASD kamerával, visszavonhatod és újra elvégezheted a műveleteket. Egy objektum textúrái módosíthatók és megtekinthetők mentés előtt.
- **Más ábécében írt jelek:** a Windows nyelvéhez nem illeszkedő szövegek egészben kerülnek mentésre.
- **Vulkan több kártyán:** A Feditor magától megkeresi a kártyád által elfogadott verziót, és megjegyzi azt.

A járműcsomag telepítése után a Feditor átmásolja a járműveket az OMSI 2 mappáiba. Ez nem helyettesíti a tiédet. A korábbi verziókkal készített térképeket frissíteni vagy újra kell generálni a változások megjelenítéséhez.

Minden korábbi verzió hírei megtalálhatók az [angol README](README.md#new-in-147) fájlban.

<a id="what-you-can-do"></a>

## Mit tehetsz

<a id="drive-a-bus-inside-the-editor"></a>

### Vezess egy buszt a szerkesztőben

Válassz ki egy buszt az OMSI 2 telepítésedből, helyezd el a térképen, és vezesd – a motor, a sebességváltó, a hangok, a fizika és a szkriptek is benne vannak. A szerkesztő soha nem záródik be: válassz ki egy görbét, mozgass át egy objektumot, vagy változtasd meg a napszakot, miközben a busz halad.

- **OMSI kamerák a vezetőfülkében** a busz sajátjából `.bus` (F1 gomb: vezetőülés; F2 gomb: utasülés; F3 gomb: külső nézet; F4 gomb: a térkép szabad nézete), fejforgatás egérrel, precíziós zoom, mint az OMSI-nál.
- **Működő tükrök**, openOMSI-hoz hasonlóan renderelve.
- **Nappal és éjszaka**: a fényszórók, a belső világítás és a műszerfal ugyanúgy világít, mint a játékban.
- Állj meg, nyomd meg **az F7** billentyűt , lépj ki és sétálj; mozgasd a buszt, mint bármely más tárgyat; ismét **az F7 billentyű** megnyomásával szállhatsz vissza.
- **Automatikus sofőr**: hagyd, hogy a mesterséges intelligencia vezesse a buszodat az út során – megállóktól, közlekedési lámpáktól kezdve mindenen át.

![Kilátás a buszvezető üléséből forgalomban, a bal oldali tükör a mögötte lévő utcát mutatja](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Éjszakai kilátás a buszsofőrülésből">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="A busz éjszaka egy kivilágított benzinkút mellett">
</p>

<a id="watch-the-traffic-flow"></a>

### Figyeld a forgalmat

Mesterséges intelligencia által vezérelt autók és menetrend szerinti buszok vezetik a térképet a megnyitott szerkesztővel: azonnal láthatja, hogy egy kereszteződés, egy sáv vagy egy közlekedési lámpa program működik-e. Kattintson egy mesterséges intelligencia által vezérelt autóra az ellenőrzéshez vagy eltávolításhoz, kattintson egy parkoló autóra a parkoló kiválasztásához, kövessen vagy vegyen át egy menetrend szerinti buszt.**Tools → AI buses (timetable)** Motorkerékpárok, kerékpárok és elektromos rollerek száguldanak közöttük, az autók pedig előznek és parkolnak a járdaszegély mentén.

<a id="edit-roads-objects-and-paths"></a>

### Utak, objektumok és útvonalak szerkesztése

- **Spline-ok (`.sli`)**: utak mozgatása, forgatása, láncolása és átalakítása kütyük segítségével; lejtő, dőlés és ferdeség minden végén; lásd a felül rajzolt autó- és gyalogossávokat.
- **Objektumok (`.sco`)**: válasszon ki egy objektumot a hálóinak, textúráinak és elemszámainak megtekintéséhez; mozgassa, forgatsa, másolja, cserélje ki az összes másolatot egyszerre, helyezzen el előgyártmányokat.
- **Útvonalszerkesztő**: egy objektum mesterséges intelligenciával létrehozott útvonalait élő drótvázzal szerkesztheti a helyszínen; *az AA* automatikusan kitölti a sávok közötti réseket.
- **Útvonalnyilak** (**Eszközök → Útvonalnyilak**): helyezd el a játék nyilait egy útvonal mentén, változtasd meg vagy távolítsd el őket.
- Csempék, terep, belépési pontok, vágányok és menetrendek, állomások, jelzőlámpák, parkolók; visszavonás (**Ctrl+Z**) és mentés (**Ctrl+S**) az eredeti OMSI 2 formátumokban.

![Útspline szerkesztése: minialkalmazás, sávnyilak és a spline geometriája az oldalsó panelen](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Egy épület kijelölve a szerkesztőben">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="A vágányok és menetrend panel">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Busz élő szerkesztése (Eszközök → Busz szerkesztése)

Ha egy busz van a térképen, nyisd meg a **Busz** fülre, és futás közben állítsa be:

- **Kamerák**: minden vezető-, utas- és tükörkamera – pozíció, forgáspont, látószög, elfordulás, dőlésszög. Válassz egyet, és nézd át rajta, ahogy változtatod.
- **Ütköződoboz** és **felfüggesztés**: méret és középpont, tömeg, súlypont, minden tengely (rugók, lengéscsillapítók, kerékméret, hajtott tengely). A doboz, a kamerák és a kerekek 3D-ben vannak a buszon ábrázolva.
- **Kütyük**: kattintson egy kamerára vagy lámpára 3D-ben (vagy a listában), és húzással mozgassa az X/Y/Z nyilakat.
- **Adjon hozzá** vezető-, utas- és tüköroldali kamerákat, valamint **másodpéldányokat** a lámpákhoz (a másolat a másik oldalra kerül).
- **Lámpák**: a modell összes lámpája, 3D-ben megjelölve és kapcsolható tesztelés céljából; áthelyezve, és új lámpákat írnak a táblába `model.cfg` (jelölve a `.bak`)-vel, majd a buszt visszahelyezik a helyére, hogy megmutassák őket.
- **Újrafestés**: a busz kinézetét a listából cseréld le; az új festéssel visszakerül a helyére.
- Amikor kilépsz, megkérdezi, hogy frissíteni kell-e a `.bus`: `.bak` először az a kerül létrehozásra, a fájl megőrzi a kódolását és a sorvégeket, és csak a megváltozott számok íródnak át.

![Busz szerkesztési mód a térképen: ütközési mező, tengelyek, kamerák és a modell minden lámpája 3D-ben jelölve](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Busz szerkesztési mód: kameralista, ütközési doboz és felfüggesztés">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Vezető kameráján keresztül nézve szerkesztés közben">
</p>

<a id="bus-picker-with-live-preview"></a>

### Buszválasztó élő előnézettel

Böngészd át az összes buszodat az openOMSI által készített 3D előnézetben, a játékban leírtak szerint csoportosított átfestésekkel, mindkét felével rendelkező csuklós buszokkal.

![Buszválasztó 3D előnézettel és átfestési listával](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Építsetek közös térképeket (kooperatív mód)

Többen szerkesztik **ugyanazt a térképet egyszerre**, mindegyikük a saját számítógépén, LAN-on vagy interneten keresztül (automatikus Cloudflare tunnel, nincs porttovábbítás). Oldalpanel → **Munkamenet** → **Szoba létrehozása** → **Meghívás** → másold ki a kódot; a barátok beilleszthetik **Belépés kóddal**.

<a id="spline-creator-build-your-own-roads"></a>

### Spline készítő (építsd meg a saját utaidat)

Egy külön eszköz (**Eszközök → Spline-készítő**) új útszakaszok létrehozásához `.sli` a semmiből vagy egy meglévőből: rajzolja meg a keresztmetszetet 2D-ben, lássa az utat 3D-ben építés közben, rendeljen hozzá textúrákat, sávokat és ösvényeket, és használja a magassági segédvonalakat (szegély, burkolat), hogy a profil megfeleljen az OMSI-nak. Több száz profillal és nehéz 4K-s textúrákkal (ezek a háttérben töltődnek be) sima marad, és sötét, világos és kávé témákkal rendelkezik.

![Spline készítő: 2D keresztmetszet, 3D előnézet és profillista](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### A Google 3D referenciaként szolgál

Töltsd le a valós hely 3D-s épületeit, fáit és tereptárgyait (mint például a Google Earth), és jelenítsd meg őket a csempéhez igazítva, így a térképezés közben nyomon követheted a valódi utcákat és épületeket. Az átlátszóság és a magasság állítható, egyetlen kattintással eltávolítható; semmi sem kerül a térképre.

![Google 3D épületek Berlin-Spandau felett, a térkép spline-jaihoz igazítva](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Térképböngésző és térképek egyesítése

A szerkesztő egyenesen a **térképböngészőben** nyílik meg : minden telepített térkép a képével, a csempék számával és azzal, hogy világkoordinátákat használ-e. Innen létrehozhat egy új térképet az OMSI sablonjából, vagy **két térképet egyesíthet egy újba** (**Térképek → Térképek egyesítése…**): húzza és forgassa el a második térképet egy csempe előnézete fölé, amelyen az utak és sínek láthatók, tekintse meg a távolságot és az átfedő csempéket, válassza ki a hídcsempéket (automatikusan vagy kattintással), és illessze a magasságokat. Az objektumok, spline-ok, terep, belépési pontok, vonalak, túrák, útvonalak és megállók egyesülnek; az eredeti térképeket nem érinti.

![A térképböngésző: minden telepített térkép, valamint térkép létrehozása és térképek egyesítése](docs/assets/screens/map-browser.jpg)

![Térképek egyesítése: a második térkép az első mellé húzva és elforgatva, hídcsempék és magasságvezérlők](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### És még sok más

- **Gyaloglás mód** (**F7**): a térkép bejárása. **A Ctrl+F7** billentyűkombinációval gyalogosan szerkeszthet egy célkereszt segítségével.
- **Ctrl+Alt billentyűkombinációval** mozgatás közben illesztés (G): az objektum vagy spline a legközelebbi 3D csúcsponthoz, élhez vagy laphoz illeszthető.
- **Igazítsa az alatta lévő spline-hoz** és **illessze az alatta lévő felülethez** hidak vagy más utak felett fektetett spline-ok esetén.
- **Légifotó** és Google 3D a klasszikus térképekhez is: a szerkesztő először megkérdezi, hol van a térkép.
- **Térképcsomagoló**: tömöríts be egy térképet mindennel, amit használ, opcionálisan kihagyva az alapjátékot és a Steam DLC-ket.
- **Spline készítő** 3D előnézettel, `.o3d` hálószerkesztővel, SLI → `.sco` sütéssel.
- **DirectX 12, Vulkan vagy OpenGL**, valamint **laptop mód** 2 magos / 4 GB-os PC-khez.
- **Nedves utak**: eső hatására az aszfalt, a macskakövek és a járdák sötétebbek lesznek, tükrözik az eget, a napot és az utcai lámpákat, és lassan száradnak, amikor az eső megáll.
- **Utcakép** a szerkesztőben.
- Ég, időjárás, évszakok, köd és árnyékok zuhatagai; **automatikus frissítés**.

![Az Eszközök menü](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Miért a Feditor?

| | Feditor OMSI 2 | Eredeti OMSI 2 szerkesztő |
|---|---|---|
| Ár | **Ingyenes** | A játékkal együtt érkezik |
| Vezetés közben buszozzon | **Igen**, openOMSI szimuláció, vezetőülés kamerái, tükrök | Nem (csak a játékban) |
| AI forgalom szerkesztés közben | **Igen**: autók, parkoló autók, menetrend szerinti buszok | Nem |
| Grafikák | DirectX 12, Vulkan vagy OpenGL; kaszkádos árnyékok, MSAA, SMAA, köd, égbolt és napszak | DirectX 9 |
| Alsó kategóriás laptopok | **Laptop mód**: 60 fps célsebesség 2 magos / 4 GB RAM-mal rendelkező PC-n | — |
| Teljesítmény | Többszálú streamelés, 60 fps célsebesség több csempével | Egyetlen szál |
| Kooperatív szerkesztés | **Igen** (LAN vagy internet) | Nem |
| Sétálj be a térképen / szerkeszd gyalog | Igen | Nem |
| Térkép becsomagolása a függőségeivel együtt | Igen, alapjáték / DLC tartalom nélkül | Nem |
| Nyílt forráskódú | Igen (AGPL-3.0) | Nem |

<a id="download-and-install"></a>

## Letöltés és telepítés

1. `Feditor-<version>.zip` Kiadásokból szerezhető be **[(](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** nem "Forráskódból").
2. Csomagold ki egy olyan mappába, ahová írhatsz, pl. `C:\Games\Feditor` (avoid `Program Files`).
3. Fuss **`omsi_f4_viewer.exe`**.

Nincs más telepítendő: a zip fájl tartalmazza a Visual C++ futtatókörnyezetet, a shadereket, a betűtípusokat, a spline készítőt és a térképcsomagolót a saját Python kódjukkal. Az OMSI 2 telepítésed addig nem változik, amíg el nem mentesz egy térképet.

Ha a Windows SmartScreen azt mondja, hogy „A Windows megvédte a számítógépét”, kattintson **a További információ → Futtatás mégis lehetőségre** (ez minden olyan új program esetében előfordul, amely nincs fizetős tanúsítvánnyal aláírva).

<a id="first-start"></a>

### Első kezdés

1. Válaszd ki **az OMSI 2 mappádat** (amelyiken a jel van `Omsi.exe`). A rendszer megjegyzi.
2. Válassz egy **térképet** és egy **belépési pontot**.
3. Válassza **a szerkesztés** vagy **a csak megtekintés lehetőséget**. Mentés **a Ctrl+S** billentyűkombinációval.

Tipp: mielőtt szerkesztenél egy számodra fontos térképet, másold át a mappáját a mappába `OMSI 2\maps`.

<a id="system-requirements"></a>

## Rendszerkövetelmények

> [!IMPORTANT]
> **A Feditor szerény PC-ken fut.** Egy 2 magos laptopra, 4 GB RAM-mal és integrált grafikával (AMD A6-9220C / Radeon R5) tervezték és szimulálták. Az ilyen PC-ken magától bekapcsolja **a laptop módot.**

| | **Minimum** (laptop mód) | **Ajánlott** | **Ideális** (nagy térképek, vezetés, kooperatív) |
|---|---|---|---|
| **Operációs rendszer** | Windows 10 64 bites | Windows 10 / 11 64 bites | Windows 11 64 bites |
| **CPU** | 2 mag, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 mag (Ryzen 3 / Core i3 8. generáció) | 6+ mag (Ryzen 5 / Core i5) |
| **RAM** | 4 GB | 8 GB | 16 GB |
| **GPU** | Integrált DirectX 11-osztályú illesztőprogrammal vagy OpenGL 3.3-mal (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 vagy jobb |
| **VRAM** | Megosztva | 1 GB | 4 GB |
| **Lemez** | 350 MB ingyenes + az OMSI 2 kártyád | SSD | SSD |
| **Képernyő** | 1366×768 | 1920×1080 | 1920 × 1080 vagy nagyobb |
| **Várható teljesítmény** | ~60 képkocka/másodperc 300 méteres látószöggel, árnyékok nélkül | 60 képkocka/másodperc árnyékokkal, 1–2 km-es nézet | 60+ képkocka/másodperc mindennel bekapcsolva |

- **Az OMSI 2 telepítése** (Steam vagy más kiadás) mindig szükséges: nem tartalmaznak OMSI 2 fájlokat.
- **Grafikus háttérprogramok** — A Feditor automatikusan kiválaszt egyet, és ha az nem sikerül, a következővel próbálkozik: **DirectX 12** (bármely DirectX 11-osztályú GPU: NVIDIA GTX 400+, AMD HD 7000 / RX, Intel HD 4400+) → **Vulkan** (vkd3d-proton, Vulkan 1.1 illesztőprogramok vagy újabb) → **OpenGL 3.3+** → **WARP** (szoftveres, GPU nem szükséges). Az egyik kikényszerítéséhez használd a **Grafika** listában az indítóban, vagy ezzel a lehetőséggel: `--gfx d3d12|vulkan|opengl|warp`.
- **A laptop mód** ≤ 2 maggal vagy ≤ 4,5 GB RAM-mal kapcsolható be (vagy `FEDITOR_PERF=laptop`): nincsenek árnyékok, 256 px-es textúrák, akár 300 m-es látósugár, a 3D 75%-os felbontásban rajzolható éles felhasználói felülettel. Ha utólag bármit megváltoztat, az a beállítások szerint marad. A minimális specifikációs számok egy szimulációból származnak (Vega 11 2 magra korlátozva), nem egy valódi A6-ból: lásd [a docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md) fájlt.
- Internetre csak az internetes kooperatív játékhoz, a Google 3D-hez és a frissítések ellenőrzéséhez van szükség.

<a id="controls"></a>

## Vezérlők

| Művelet | Billentyű / egér |
|---|---|
| Forgassa el a kamerát | Középső gomb (nyomd meg a kereket) + húzás |
| Nagyítás | Jobb gomb + húzás fel / le |
| Menj egy pontra | Jobb klikk a földön |
| Válasszon | Bal kattintás |
| Csomópont / objektum mozgatása | **G** vagy a gizmo nyilai |
| Visszavonás / mentés | **Ctrl+Z** / **Ctrl+S** |
| Busz nézetek | **F1** Vezetői nézet · **F2** Utas nézete · **F3** Külső nézet · **F4** A térkép nézete · **Szóköz billentyű** Normál kamera |
| Rejtse el az ösvényeket vezetés közben | **Shift+F3** |
| Séta mód | **F7** |
| Szerkesztés gyalogosan | **Ctrl+F7** |
| Sztori mód telefonja | **Ctrl+T** |
| Minden parancsikon | **Eszközök → Billentyűparancsok…** |

<a id="performance-reaching-60-fps"></a>

## Teljesítmény: eléri a 60 fps-t

Válasszon alacsonyabb minőséget **Beállítások → Grafika**: mindent egyszerre megváltoztat ([táblázat](README.md#one-settings-window)). A finomhangoláshoz,**Beállítások → Távolság és betöltés** csökkentse a **csempe sugarát** (1–2 szerkesztéshez, 3–4 vezetéshez) és növelje a **minimális képernyőn megjelenő méretet**;**Beállítások → Grafika** Csökkentsd a **renderelési skálát** és az **árnyék távolságát**, és használd a **256 px-es textúrakorlátot** a kevés videómemóriával rendelkező kártyákon. Kevesebb mesterséges intelligenciával működő autó is segít (**Beállítások → Forgalom és busz**).

<a id="auto-update"></a>

## Automatikus frissítés

Indításkor a Feditor ellenőrzi a GitHubon az új verziót, és ha van, megkérdezi a telepítését, mielőtt továbblépne (internetkapcsolat hiányában, vagy ha a telepítés sikertelen, akkor is megnyílik): letölti, felülírja a fájljait, és újraindul. A beállításaid és a térképeid nem változnak. Az ellenőrzés letiltásához állítsd be a értéket `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### Felhasználói számláló

Az 1.41-es verzió óta, amikor először megnyitod a Feditort internetkapcsolattal, a program letölt egy apró szöveges fájlt ebből a tárhelyről, Windows-felhasználónként egyszer. A GitHub megmutatja, hogy hányszor töltötték le, ami megmondja, hányan használják. Nem jön létre azonosító, és semmi sem kerül rólad, a számítógépedről vagy a térképeidről; a GitHub látja az IP-címedet, ahogyan a frissítések keresésekor is. A számláló elkerülése érdekében állítsd be a környezeti változót `FEDITOR_NO_COUNT=1` az első megnyitás előtt.

<a id="faq"></a>

## GYIK

**Ingyenes?** Igen — ingyenes, hirdetések és fiók nélküli, nyílt forráskódú (AGPL-3.0). Nincs fizetős verzió.

**Szükségem van az OMSI 2-re?** Igen, a Feditor olvassa az OMSI 2 telepítését. Nem tartalmazza és nem tölti le az OMSI tartalmat.

**A szerkesztett térképek továbbra is működnek az OMSI 2-ben?** Igen, a Feditor az eredeti formátumokat menti (`.map`, `.sli`, `.sco`, `global.cfg`…).

**Helyettesíti az OMSI 2 szerkesztőt?** Kiegészíti azt: mindkettőt használhatod ugyanazon a pályán.

**Futtatható a régi laptopomon?** Valószínűleg: lásd [a Rendszerkövetelményeket](#system-requirements). A laptop mód magától bekapcsol a 2 magos / 4 GB-os PC-ken.

**Linux / Mac?** Nem hivatalosan (csak Windows). Linuxon futtatható Proton/Wine + VKD3D-vel, garancia nincs rá.

**A GPU-mban nincs DirectX 12.** A DirectX 11 osztályú kártyák működnek. Ha a DirectX 12 nem működik, a Feditor újraindul a Vulkannal, majd az OpenGL-lel, végül a WARP-pal. Kényszerítsd ki a `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX` vagy a jellel `gfx_backend.txt` az exe mellett.

**Van benne vírus? Nem. A teljes forráskód itt található, és a zip fájl is ebből épül fel. Néhány víruskereső program nem bízik az új, aláíratlan programokban; a zip fájlt** [a VirusTotalon](https://www.virustotal.com/) ellenőrizheted.

<a id="common-problems"></a>

## Gyakori problémák

| Probléma | Javítás |
|---|---|
| Nem indul el/záródik le azonnal | Csomagold ki **mindent** (ne a zip-ből futtasd) egy olyan mappába, ahová írhatsz. Ellenőrizd a `logfile.log` és a `crash_report.txt` jelet az exe mellett. |
| Minden alkalommal kéri az OMSI 2 mappát | A szerkesztő mappájának írhatónak kell lennie (nem lehet a mappában `Program Files`). |
| Szürke objektumok | A textúrájuk még töltődik: várjon néhány másodpercet. |
| Alacsony képkocka/másodperc | Lásd [a Teljesítmény részt](#performance-reaching-60-fps), és frissítsd a GPU-illesztőprogramokat. |
| Egy barát nem csatlakozhat | Használat **Online (internet)** Ha nem ugyanazon a hálózaton vagytok, mindkettőtöknek engedélyeznie kell a hálózati hozzáférést. |

Hibát találtál? Nyiss egy [problémát](https://github.com/FelixAyram/Feditor-OMSI-2/issues) a következővel: `logfile.log`, és ha van ilyen, akkor a következővel `crash_report.txt`:.

<a id="building-from-source"></a>

## Fordítás a forráskódból

Szükséged lesz a Visual Studio 2022-re (vagy a Build Tools-ra) "Desktop development with C++" csomaggal, [CMake](https://cmake.org/) 3.24+-ra, [vcpkg-re](https://github.com/microsoft/vcpkg) (x64-windows) a következő csomagokkal: `glfw3` és . Az openOMSI fordításához [Rust-ra](https://rustup.rs/)`imgui[glfw-binding,dx12-binding,win32-binding]` is szükséged van . Kiadott zip fájlhoz: Python 3 .`pip install pyinstaller pygame moderngl Pillow`

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` alkalmazza a Feditor módosításait az openOMSI-ra (`patches/openOMSI-feditor.patch`, lásd [a patchs/README.md fájlt](patches/README.md)); az ezek nélkül létrehozott DLL másképp vezérli az AI forgalmat. A program végül a következő helyre kerül `build\Release\omsi_f4_viewer.exe`: . Kiadási futtatáshoz `build_tools.ps1` ezután `package_release.ps1` a (builds `dist\Feditor-<version>.zip`) történik.

<a id="the-story-behind-feditor"></a>

## A Feditor mögött álló történet

**Felix** vagyok , **Argentínából**.

Az OMSI életem nagy részében velem volt. A nehéz pillanatokban, amikor beszálltam a vezetőfülkébe, éjszaka vezettem egy útvonalat az esőben a szélvédőn, és minden megállónál megálltam, ez segített kitisztítani a fejem és fellélegezni. Soha nem volt „csak egy játék” számomra: egy hely, ahová visszatérhettem.

És miközben vezettem, mindig ugyanazt akartam: **saját pályákat építeni**. A városom utcáit, a vonalakat, amiket kívülről ismerek. De az OMSI-hoz nehéz pályákat készíteni – a hivatalos szerkesztő régi, lassú, és nem lehet kipróbálni, amit építettél, anélkül, hogy bezárnád és megnyitnád a játékot. Sokan, akiknek nagyszerű ötleteik vannak, feladják, mielőtt befejeznék az első utcájukat.

**A Feditor az én módom arra, hogy visszaadjam azt, amit az OMSI adott nekem**: egy eszközt, amely megkönnyíti, gyorsabbá és szórakoztatóbbá teszi a térképek készítését bárki számára – a szerkesztőt először megnyitóktól kezdve a tapasztalt térképkészítőkig, akik már annyit adtak nekünk. Ha ez segít még egy embernek befejezni az álmai térképét, megérte.

<a id="thanks-and-inspiration"></a>

## Köszönet és inspiráció

- **[nEditor](https://neditor.eu/en)** **mmiki26** -tól— egy modern térképszerkesztő az OMSI 2-höz és **a legnagyobb inspirációm**. Teljesen csodálom a mögötte álló munkát: megmutatta, hogy az OMSI térképezés ismét modernnek tűnhet. Ha OMSI 2 térképszerkesztőket keresel, nézd meg a nEditor-t is. A Feditor egy független projekt, nem kapcsolódik hozzá.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt és Rüdiger Hülsmann) – az OMSI létrehozásáért és azért, hogy ennyi éven át nyitva tartották a modok számára.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — az OMSI 2 buszok és térképek ingyenes és nyílt szimulátora.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — egy egyszerű, nyílt térképszerkesztő az openOMSI-hoz.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — egy openMapper-alapú szerkesztő, számos ötlettel Buenos Aires utcáihoz.
- **A Blender és eszközei közösség**, amely lehetővé tette több ezer ember számára a tartalomkészítést: **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, és importja/exportja `.o3d`) , **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), a MichauSto O3D Model Exporterje és **az** **OMSI** - **[Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).`.sco``.cfg`
- Az OMSI közösség (OMSI WebDisk, strefa-omsi, Steam Workshop, a spanyol ajkú közösség és még sokan mások) **minden pályakészítője, moddere, átfestője és tesztelője : ti vagytok az oka annak, hogy az OMSI még mindig él.**

<a id="support-feditor"></a>

## Feditor támogatás

A Feditor ingyenes, és ingyenes is marad. Ha több órányi munkát takarít meg neked, és szeretnél segíteni a fejlesztésében:

- **Cafecito (Argentína, pesóban):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (bármely más országból):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/Feditor OMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [nyisd meg a Binance alkalmazásban](https://app.binance.com/uni-qr/Um8uXgfH), vagy olvasd be az első kódot
- **USDT, csak a BNB Smart Chain (BEP20) hálózaton:** `0xad7f264961124e760a873b073956458adb279020` (második kód). Egy másik hálózaton keresztül küldött érmék elveszhetnek.

<img src="docs/assets/donate-binance.png" width="160" alt="Binance QR-kód"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 cím QR-kód">

Az adományozás nem kötelező, és semmit sem old fel: mindenki ugyanazt a szerkesztőt kapja. Köszönjük!

<a id="contact-and-suggestions"></a>

## Kapcsolat és javaslatok

Ötletek, javaslatok, egy hiányzó funkció, vagy csak hogy szia – mindent elolvastam:

- **Discord:** [csatlakozz a Feditor szerverhez](https://discord.gg/9TWQfXzUXG) — bejelentések, segítség, javaslatok és a térképeid
- **OMSI WebDisk:** [Feditor oldala](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **Email:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (a szerkesztőben is:**Súgó → Javaslatok és kapcsolat**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Hibák:** csatolt fájllal kapcsolatos [probléma](https://github.com/FelixAyram/Feditor-OMSI-2/issues) megnyitása `logfile.log`.

Ha a Feditor hasznosnak bizonyult számodra, egy csillag a GitHubon segít az OMSI közösség több tagjának megtalálni.

[A forgalomban részt vevő autók Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)) modelljein alapulnak , Feditor számára módosítva; a teljes lista itt található `assets/own_cars/creditos.txt`:.

<a id="license"></a>

## Licenc

**A név, a logó és a forrásmegjelölés** a szerző tulajdonát képezi, és a szerző kéri, hogy a kód vagy annak logikájának újrafelhasználása előtt vegyétek fel vele a kapcsolatot: lásd `NOTICE.md` és `AGENTS.md`.

A Feditor egy **szabad szoftver a** **GNU Affero General Public License v3.0** (lásd ) alatt `LICENSE`. Almodulként az openOMSI (AGPL-3.0) licencet használja; a harmadik féltől származó komponensek és licenceik a részben vannak felsorolva `NOTICE.md`.

Az OMSI és az OMSI 2 az MR Software / Aerosoft védjegyei. A Feditor egy független közösségi projekt, amely nem áll kapcsolatban velük, és nem is támogatja őket.

<div align="center">

Argentínában készítette: **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))

[Weboldal](https://felixayram.github.io/Feditor-OMSI-2/) · [Letöltések](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Problémák](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

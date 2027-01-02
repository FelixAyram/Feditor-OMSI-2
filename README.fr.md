<div align="center">

<img src="docs/assets/logo.svg" alt="Logo Feditor" width="96">

# Feditor OMSI 2

**Modifiez une carte OMSI 2 et faites-y circuler un bus, simultanément.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · **Français** · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · [Türkçe](README.tr.md) · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Télécharger pour Windows](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/fr/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Vidéo : télécharger et installer Feditor" width="640"></a>

**[▶ Vidéo : télécharger et installer Feditor](https://felixayram.github.io/Feditor-OMSI-2/fr/#video)**

[Site web](https://felixayram.github.io/Feditor-OMSI-2/fr/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Guides](https://felixayram.github.io/Feditor-OMSI-2/fr/#guides) · [Signaler un bug](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Assistance](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="La fenêtre Feditor : une ville d’OMSI 2 en vue 3D avec les panneaux d’édition autour." width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Contribuez à l'amélioration de Feditor, pour le bien de tous ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor est gratuit et open source, et il le restera. S'il vous fait gagner des heures, un café vous permettra de continuer à travailler. [Autres moyens d'aider](#support-feditor)

<a id="top-supporters"></a>

### Principaux contributeurs

Merci de faire vivre Feditor :

| | Donateur | Montant | Projet / web |
|:---:|:---|---:|:---:|
| 🥇 | **La mère de Felix** ❤️<br><sub>pour Claude Max haha, Noël 2026</sub> | **100 USD** | Aucun |
| 🥈 | **Hristofor**<br><sub>sur Ko-fi</sub> | **5 USD** | Aucun |

</div>

> **Nouveau : conversion de cartes entre OMSI 2 et Proton Bus, dans les deux sens.** Importez votre carte OMSI dans Proton Bus Simulator avec ses rues, lignes de bus, arrêts, passagers et circulation, ou importez une carte Proton dans OMSI et modifiez son terrain. [Découvrez les nouveautés.](README.md#new-in-146)

Feditor est un éditeur de cartes gratuit et open source pour OMSI 2. Il ouvre vos cartes telles quelles et les enregistre dans leurs formats d'origine. Une fois l'éditeur ouvert, vous pouvez placer un bus de votre installation sur la carte et le conduire : déplacez une route et empruntez-la une seconde plus tard.

Sans publicité, sans compte, sans version payante. Vous avez besoin de Windows 10 ou 11 et de votre propre copie d'OMSI 2. Le seul téléchargement officiel se trouve sur la page [des versions](https://github.com/FelixAyram/Feditor-OMSI-2/releases).

**Sur cette page :** [Nouveautés de la version 1.50](#new-in-150) · [Fonctionnalités](#what-you-can-do) · [Installation](#download-and-install) · [Configuration](#system-requirements) requise · [Commandes](#controls) · [Performances](#performance-reaching-60-fps) · [FAQ](#faq) · [Compilation à partir du code source](#building-from-source)

---

<a id="new-in-150"></a>

## Nouveautés de la version 1.50

- **Workshop.** Télécharge des bus et partage les lignes que tu génères, depuis Feditor. Le premier bus est un cadeau : le King Long XMQ6127G au gaz.
- **Feditor pour Android.** Ouvre, modifie, crée et parcours des cartes sur ton téléphone, avec les fichiers d'OMSI 2 que tu y copies.
- **De meilleures rues et carrefours.** Les voies se rejoignent, les bordures sont plus régulières et bien moins de murs barrent la chaussée. Ajoute une ligne à une carte déjà faite.
- **Des rues vivantes.** Oiseaux, chiens, feuilles et détritus, et bien moins de gens qui flottent.
- **Hong Kong en 3D.** Les vrais bâtiments d'Open3Dhk dans les cartes générées, une contribution de KF8311.

<a id="new-in-149"></a>

## Nouveautés de la version 1.49

- **Ton histoire sur la carte.** Marche, prends des missions au téléphone, commande une voiture ou une moto, hèle un taxi ou prends le bus. Achète une maison, entre, cuisine, dors et peins ses pièces.
- **De meilleures rues générées.** Chaque rue garde une seule largeur mesurée, les virages serrés laissent la place aux longs bus et Feditor suggère les encoches d'arrêt : un clic suffit.
- **Connecte ta propre IA (MCP).** Elle peut créer une carte, une maison ou des détails, prendre des photos et faire un essai de conduite. Désactivé par défaut ; les changements attendent ton accord.
- **Jouer en ligne à plusieurs (expérimental).** Nouvel écran de session et messages au téléphone. Sans le bus de l'autre, tu vois sa forme.
- **Convertir des cartes et des bus.** Cartes et bus entre OMSI 2 et Proton Bus, dans les deux sens.

<a id="new-in-148"></a>

## Nouveauté de la version 1.48

**Une ville entière en quelques clics.** Choisissez un lieu ou une ligne de bus et Feditor crée ses rues, bâtiments, gares, commerces et transports à partir de données ouvertes, pour OMSI 2 et Proton Bus Simulator.

- **Métros :** les nouvelles cartes indiquent les tunnels, les stations, les escaliers et les personnes sur les quais, avec les trains en circulation.
- **Gares ferroviaires :** quais couverts et panneaux nominatifs, bâtiment de la gare, passages à niveau et passages souterrains pour piétons.
- **Boutiques, coins de rue et stations-service :** vitrines et auvents par type de commerce, tables, kiosques et boîtes aux lettres ; stations-service avec pompes, auvent lumineux et panneau de prix, sans marque.
- **Rues :** les larges avenues ne sont plus étroites ; les feux de circulation, les panneaux d’arrêt et les lampadaires ressemblent à ceux utilisés dans chaque pays, et les poteaux de tramway ne se trouvent plus au milieu des carrefours.
- **Terrain :** relief également hors d'Europe, murs de soutènement, clôtures et pentes.
- **Reprenez plus tard :** si la création d’une carte est interrompue, vous pourrez la terminer lors de votre prochaine ouverture de Feditor. Pour agrandir une carte, faites glisser le curseur pour sélectionner plusieurs zones, ou sélectionnez-les toutes à l’aide d’un bouton.
- **Assistant (menu Outils) :** saisissez « Placer des arbres des deux côtés de cette rue » ou « Remplir ce pâté de maisons », visualisez la modification sur la carte et appliquez-la. Fonctionne hors ligne, en anglais, espagnol, portugais et allemand.
- **Connectez une IA (MCP) :** un programme d’IA que vous avez créé peut analyser la carte et proposer des modifications. Il est désactivé par défaut, fonctionne uniquement sur votre ordinateur et chaque modification nécessite votre validation (« Appliquer ») sauf indication contraire de votre part. Un simple Ctrl+Z permet de l’annuler.
- **Les modèles de bus sont convertis entre les jeux Proton Bus et OMSI, dans les deux sens :** dans la fenêtre Proton Bus, onglet « Bus ». Les écrans et certains boutons de chaque bus ne sont pas convertis. Veuillez demander l’autorisation à l’auteur avant de publier un modèle de bus créé par un tiers.
- **Pack de véhicules (en option) :** désormais 37 véhicules sans marque, comprenant des camions-poubelles, des ambulances, des voitures de patrouille, des taxis et une dépanneuse, ainsi qu’un métro, un train, un trolleybus et un tramway. La touche L allume les phares.
- **Pluie et neige sur les vitres :** gouttes et neige sur les vitres du bus, essuie-glaces qui les dégagent, vitres embuées et flaques d'eau qui reflètent la rue.
- **Conduite :** le bus ne s’enfonce plus dans des trous inexistants et ne saute plus pendant le chargement de la carte ; les itinéraires sont désormais classés par direction, les variantes étant listées séparément.
- **Circulation :** les voitures ne disparaissent plus devant vous, elles respectent l’arrière des bus articulés et l’éditeur se fige moins lorsqu’il y a beaucoup de circulation.
- **Créateur de splines :** modélisez une rue ou une piste tout en visualisant le résultat grâce à une caméra WASD, et utilisez les fonctions Annuler et Rétablir. Vous pouvez modifier et visualiser les textures d’un objet avant de l’enregistrer.
- **Signes dans d'autres alphabets :** les textes qui ne correspondent pas à la langue de Windows sont enregistrés intégralement.
- **Vulkan sur davantage de cartes :** Feditor détecte automatiquement la version acceptée par votre carte et la mémorise.

Une fois le pack de véhicules installé, Feditor copie ses véhicules dans les dossiers de votre installation d'OMSI 2. Il ne remplace aucun de vos fichiers existants. Les cartes créées avec des versions antérieures doivent être mises à jour ou régénérées pour que les modifications soient prises en compte.

Les informations concernant chaque version précédente se trouvent dans le [fichier README en anglais](README.md#new-in-147).

<a id="what-you-can-do"></a>

## Ce que vous pouvez faire

<a id="drive-a-bus-inside-the-editor"></a>

### Conduisez un bus à l'intérieur de l'éditeur

Choisissez n'importe quel bus de votre installation OMSI 2, placez-le sur la carte et conduisez-le : moteur, boîte de vitesses, sons, physique et scripts sont inclus. L'éditeur reste toujours ouvert : sélectionnez une spline, déplacez un objet ou modifiez l'heure pendant que le bus circule.

- **Caméras OMSI dans la cabine du conducteur** depuis le bus `.bus` (touche F1 : siège du conducteur ; touche F2 : siège passager ; touche F3 : vue extérieure ; touche F4 : vue libre de la carte), rotation de la tête avec la souris, zoom précis comme OMSI.
- **Miroirs fonctionnels**, rendus comme openOMSI.
- **Jour et nuit** : les phares, l'éclairage intérieur et le tableau de bord s'allument comme dans le jeu.
- Arrêtez-vous, appuyez sur **F7**, sortez et marchez ; déplacez le bus comme n'importe quel autre objet ; **F7** à nouveau pour remonter.
- **Conduite automatique** : laissez l'IA conduire votre bus tout au long de son trajet — arrêts, feux de circulation et tout le reste.

![Vue depuis le siège du conducteur de bus dans la circulation, le rétroviseur gauche montrant la rue derrière.](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Vue nocturne depuis le siège du conducteur de bus">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="Le bus la nuit à côté d'une station-service éclairée">
</p>

<a id="watch-the-traffic-flow"></a>

### Surveillez la circulation.

Les voitures et les bus IA, gérés par l'IA, parcourent la carte avec l'éditeur ouvert : vous voyez immédiatement si un carrefour, une voie ou un feu tricolore fonctionne. Cliquez sur une voiture IA pour l'inspecter ou la supprimer, cliquez sur une voiture stationnée pour sélectionner son emplacement, suivez ou prenez le contrôle de n'importe quel bus.**Tools → AI buses (timetable)** Des motos, des vélos et des scooters électriques circulent parmi eux, tandis que des voitures doublent et se garent le long du trottoir.

<a id="edit-roads-objects-and-paths"></a>

### Modifier les routes, les objets et les chemins

- **Splines (`.sli`)** : déplacer, faire pivoter, chaîner et réajuster les routes avec des gadgets ; pente, inclinaison et biais par extrémité ; voir les voies de voiture et de piéton dessinées en haut.
- **Objets (`.sco`)** : sélectionnez n'importe quel objet pour voir ses maillages, textures et LOD ; déplacez, faites pivoter, copiez, remplacez toutes les copies à la fois, placez des préfabriqués.
- **Éditeur de trajectoires** : modifiez les trajectoires IA d’un objet directement sur place grâce à une interface filaire en direct ; *l’AA* remplit automatiquement les espaces entre les voies.
- **Flèches d'itinéraire** (**Outils → Flèches d'itinéraire**): placer les flèches du jeu le long d'un itinéraire, les modifier ou les supprimer.
- Tuiles, terrain, points d'entrée, voies et horaires, gares, signaux, parkings ; annuler (**Ctrl+Z**) et enregistrer (**Ctrl+S**) dans les formats OMSI 2 d'origine.

![Modification d'une spline de route : outil, flèches de voie et géométrie de la spline dans le panneau latéral](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Un bâtiment sélectionné dans l'éditeur">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="Le panneau des voies et des horaires">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Modifier un bus en direct (Outils → Modifier le bus)

Avec un bus sur la carte, ouvrez le **Bus** touchez et ajustez pendant l'exécution :

- **Caméras** : chaque caméra (conducteur, passager et rétroviseur) — position, pivot, champ de vision, lacet, tangage. Sélectionnez-en une et vous regardez à travers elle pendant que vous la modifiez.
- **Boîte de collision** et **suspension** : dimensions et centre, masse, centre de gravité, chaque essieu (ressorts, amortisseurs, dimensions des roues, essieu moteur). La boîte, les caméras et les roues sont modélisées en 3D sur le bus.
- **Gizmos** : cliquez sur une caméra ou une lumière en 3D (ou dans la liste) et faites glisser ses flèches X/Y/Z pour la déplacer.
- **Ajouter** les caméras conducteur, passager et rétroviseur, et **dupliquer** les feux (la copie va de l'autre côté).
- **Lumières** : toutes les lumières du modèle, marquées en 3D et commutables pour les tester ; les lumières déplacées et les nouvelles lumières sont écrites sur le `model.cfg` (avec un `.bak`) et le bus est remis à sa place pour les afficher.
- **Repeindre** : changez la couleur du bus dans la liste ; il est remis en place avec la nouvelle peinture.
- Lorsque vous quittez, il vous demande si vous souhaitez mettre à jour le fichier `.bus`: une mise à `.bak` jour est effectuée en premier, le fichier conserve son encodage et ses fins de ligne, et seuls les nombres modifiés sont réécrits.

![Mode d'édition de bus sur la carte : la boîte de collision, les essieux, les caméras et tous les points lumineux du modèle sont marqués en 3D.](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Mode édition de bus : liste des caméras, zone de collision et suspension">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="En regardant à travers la caméra du conducteur pendant le montage">
</p>

<a id="bus-picker-with-live-preview"></a>

### Sélecteur de bus avec aperçu en direct

Parcourez tous vos bus grâce à un aperçu 3D créé par openOMSI, les nouvelles livrées regroupées comme dans le jeu, les bus articulés avec leurs deux moitiés.

![Sélecteur de bus avec aperçu 3D et liste des livrées](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Créez des cartes ensemble (en coopération)

Plusieurs personnes modifient **simultanément la même carte**, chacune sur son propre PC, via un réseau local ou Internet (tunnel Cloudflare automatique, sans redirection de port). Panneau latéral → **Session** → **Créer une salle** → **Inviter** → Copiez le code ; vos amis le collent dans **Rejoindre avec un code**.

<a id="spline-creator-build-your-own-roads"></a>

### Créateur de lignes splines (construisez vos propres routes)

Un outil séparé (**Outils → Créateur de splines** Pour créer de nouvelles `.sli` courbes de route à partir de zéro ou d'une courbe existante : dessinez le profil en 2D, visualisez la route en 3D pendant sa construction, appliquez des textures, définissez les voies et les tracés, et utilisez les repères de hauteur (bordure, chaussée) pour que le profil corresponde à celui d'OMSI. Le rendu reste fluide même avec des centaines de profils et des textures 4K complexes (chargées en arrière-plan), et propose des thèmes sombres, clairs et café.

![Créateur de splines : section transversale 2D, aperçu 3D et liste de profils](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3D comme référence

Téléchargez les bâtiments, arbres et reliefs 3D du lieu réel (comme sur Google Earth) et affichez-les alignés sur la tuile, afin de pouvoir reproduire les rues et bâtiments réels lors de la cartographie. Opacité et hauteur réglables, suppression en un clic ; aucune modification n'est ajoutée à la carte.

![Bâtiments 3D de Google au-dessus de Berlin-Spandau, alignés avec les splines de la carte](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Navigateur de cartes et fusion de cartes

L'éditeur s'ouvre directement sur le **navigateur de cartes** : chaque carte installée avec son image, le nombre de tuiles et l'indication si elle utilise les coordonnées mondiales. À partir de là, vous pouvez créer une nouvelle carte à partir du modèle d'OMSI ou **fusionner deux cartes en une seule** (**Cartes → Fusionner des cartes…** Faites glisser et pivoter la seconde carte sur un aperçu des tuiles avec ses routes et ses voies ferrées, visualisez les distances et les tuiles qui se chevauchent, sélectionnez les tuiles de pont (automatiquement ou en cliquant) et ajustez les altitudes. Les objets, les splines, le terrain, les points d'entrée, les lignes, les circuits, les trajets et les arrêts sont fusionnés ; les cartes originales restent inchangées.

![Le navigateur de cartes : toutes les cartes installées, plus Créer une carte et Fusionner des cartes](docs/assets/screens/map-browser.jpg)

![Fusionner les cartes : la deuxième carte est déplacée et pivotée à côté de la première, les tuiles de pont et les commandes de hauteur](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### Et plus

- **Mode marche** (**F7**) : permet de parcourir la carte à pied. **Ctrl+F7** permet d’éditer à pied à l’aide d’un réticule.
- **Alignement avec Ctrl+Alt** lors du déplacement (G) : l’objet ou la spline s’aligne sur le sommet, l’arête ou la face 3D la plus proche.
- **Alignez-vous à la spline ci-dessous** et **ajustez-la à la surface ci-dessous** pour les splines posées sur des ponts ou d'autres routes.
- **Photos aériennes** et Google 3D également disponibles pour les cartes classiques : l’éditeur demande la première fois où se trouve la carte.
- **Outil de compression de cartes** : compresse une carte avec tout ce qu’elle utilise, en omettant éventuellement le jeu de base et les DLC Steam.
- **Créateur de splines** avec aperçu 3D, `.o3d` éditeur de maillage, SLI → `.sco` cuisson.
- **DirectX 12, Vulkan ou OpenGL**, et un **mode ordinateur portable** pour les PC 2 cœurs / 4 Go.
- **Routes mouillées** : sous la pluie, l'asphalte, les pavés et les trottoirs s'assombrissent et reflètent le ciel, le soleil et les lampadaires, et ils sèchent lentement une fois la pluie cessée.
- **Street View** intégré à l'éditeur.
- Ciel, météo, saisons, brouillard et ombres filantes ; **mise à jour automatique**.

![Le menu Outils](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Pourquoi Feditor

| | Feditor OMSI 2 | Éditeur original d'OMSI 2 |
|---|---|---|
| Prix | **Gratuit** | Il est fourni avec le jeu |
| Conduire un bus tout en faisant du montage | **Oui**, simulation openOMSI, caméras côté conducteur, rétroviseurs | Non (uniquement dans le jeu) |
| Trafic IA pendant l'édition | **Oui** : voitures, voitures garées, bus horaires | Non |
| Graphiques | DirectX 12, Vulkan ou OpenGL ; ombres en cascade, MSAA, SMAA, brouillard, ciel et heure du jour | DirectX 9 |
| Ordinateurs portables d'entrée de gamme | **Mode ordinateur portable** : objectif de 60 images par seconde sur un PC à 2 cœurs et 4 Go de RAM | — |
| Performance | Streaming multithread, objectif de 60 images par seconde avec plusieurs tuiles affichées | Fil unique |
| Édition coopérative | **Oui** (réseau local ou internet) | Non |
| Parcourir la carte / modifier à pied | Oui | Non |
| Empaqueter une carte avec ses dépendances | Oui, sans contenu du jeu de base ni des DLC | Non |
| Source ouverte | Oui (AGPL-3.0) | Non |

<a id="download-and-install"></a>

## Télécharger et installer

1. Récupérez-le `Feditor-<version>.zip` à partir **[des versions publiées](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)** (et non du « code source »).
2. Décompressez-le dans un dossier dans lequel vous pouvez écrire, par exemple `C:\Games\Feditor` (évitez `Program Files`).
3. Courir **`omsi_f4_viewer.exe`**.

Aucune autre installation requise : l’archive ZIP contient l’environnement d’exécution Visual C++, les shaders, les polices, le créateur de splines et l’outil de compression de cartes avec leur propre version de Python. Votre installation d’OMSI 2 reste inchangée jusqu’à ce que vous enregistriez une carte.

Si Windows SmartScreen affiche « Windows a protégé votre PC », cliquez sur **Plus d'infos → Exécuter quand même** (cela se produit avec tout nouveau programme qui n'est pas signé avec un certificat payant).

<a id="first-start"></a>

### Premier démarrage

1. Sélectionnez votre **dossier OMSI 2** (celui avec `Omsi.exe`). Il est mémorisé.
2. Choisissez une **carte** et un **point d'entrée**.
3. Choisissez **« Modifier »** ou **« Afficher seulement »**. Enregistrez avec **Ctrl+S**.

Conseil : avant de modifier une carte qui vous tient à cœur, copiez son dossier dans `OMSI 2\maps`.

<a id="system-requirements"></a>

## Configuration système requise

> [!IMPORTANT]
> **Feditor fonctionne sur des PC modestes.** Il a été conçu et optimisé pour un ordinateur portable à deux cœurs, doté de 4 Go de RAM et d'une carte graphique intégrée (AMD A6-9220C / Radeon R5). Sur ce type de PC, il active automatiquement **le mode ordinateur portable.**

| | **Minimum** (mode ordinateur portable) | **Recommandé** | **Idéal** (grandes cartes, conduite, coopération) |
|---|---|---|---|
| **Système d'exploitation** | Windows 10 64 bits | Windows 10/11 64 bits | Windows 11 64 bits |
| **Processeur** | 2 cœurs, 1,6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 cœurs (Ryzen 3 / Core i3 8e génération) | 6+ cœurs (Ryzen 5 / Core i5) |
| **RAM** | 4 Go | 8 Go | 16 Go |
| **GPU** | Intégré avec un pilote de classe DirectX 11 ou OpenGL 3.3 (Radeon R5, Intel HD 4400+) | Vega 8-11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 ou mieux |
| **VRAM** | Partagé | 1 Go | 4 Go |
| **Disque** | 350 Mo gratuits + votre OMSI 2 | SSD | SSD |
| **Écran** | 1366×768 | 1920×1080 | 1920×1080 ou plus |
| **Performances attendues** | ~60 images par seconde avec un champ de vision de 300 m, sans ombres | 60 images/seconde avec ombres, champ de vision de 1 à 2 km | Plus de 60 images par seconde avec toutes les options activées |

- **OMSI 2 installé** (Steam ou une autre édition) est toujours requis : aucun fichier OMSI 2 n’est inclus.
- **Moteurs graphiques** — Feditor en choisit un automatiquement et essaie le suivant en cas d’échec : **DirectX 12** (tout GPU compatible DirectX 11 : NVIDIA GTX 400+, AMD HD 7000/RX, Intel HD 4400+) → **Vulkan** (vkd3d-proton, pilotes Vulkan 1.1 ou plus récents) → **OpenGL 3.3+** → **WARP** (logiciel, aucun GPU requis). Pour forcer l’utilisation d’un moteur graphique, utilisez l’option correspondante.**Graphismes** liste dans le lanceur, ou cette option : `--gfx d3d12|vulkan|opengl|warp`.
- **Le mode ordinateur portable** s'active avec ≤ 2 cœurs ou ≤ 4,5 Go de RAM (ou `FEDITOR_PERF=laptop`) : pas d'ombres, textures 256 px, rayon d'affichage jusqu'à 300 m, rendu 3D à 75 % de la résolution avec une interface utilisateur nette. Toute modification ultérieure est conservée. Les spécifications minimales indiquées proviennent d'une simulation (Vega 11 limitée à 2 cœurs), et non d'un véritable processeur A6 : voir [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md).
- L'accès à Internet est uniquement nécessaire pour le mode coopératif en ligne, Google 3D et la vérification des mises à jour.

<a id="controls"></a>

## Contrôles

| Action | Clavier / souris |
|---|---|
| Faire pivoter la caméra | Bouton central (appuyer sur la molette) + glisser |
| Zoom | Clic droit + glisser vers le haut/bas |
| Aller à un point | Faites un clic droit sur le sol |
| Sélectionner | Clic gauche |
| Déplacer un nœud / un objet | **G** ou les flèches du gadget |
| Annuler / Enregistrer | **Ctrl+Z** / **Ctrl+S** |
| Vues de bus | **F1** Vue du conducteur · **F2** Vue du passager · **F3** Vue extérieure · **F4** Vue de la carte · **Barre d'espace** Appareil photo standard |
| Masquer les chemins pendant la conduite | **Maj+F3** |
| Mode marche | **F7** |
| Modifier au pied | **Ctrl+F7** |
| Téléphone du mode histoire | **Ctrl+T** |
| Tous les raccourcis | **Outils → Raccourcis…** |

<a id="performance-reaching-60-fps"></a>

## Performances : jusqu'à 60 images par seconde

Choisissez une qualité inférieure en **Réglages → Graphismes**: cela change tout d'un coup ([tableau](README.md#one-settings-window)). Pour affiner, dans **Réglages → Distance et chargement** Réduisez le **rayon des vignettes** (1–2 pour l’édition, 3–4 pour la conduite) et augmentez la **taille minimale à l’écran** ;**Réglages → Graphismes** Réduisez l' **échelle de rendu** et la **distance des ombres**, et utilisez la **limite de texture de 256 px** sur les cartes ayant peu de mémoire vidéo. Moins de voitures IA aident également (**Réglages → Trafic et bus**).

<a id="auto-update"></a>

## Mise à jour automatique

Au démarrage, Feditor vérifie la disponibilité d'une nouvelle version sur GitHub et, le cas échéant, propose de l'installer avant de poursuivre (même sans connexion internet ou en cas d'échec de l'installation, le programme s'ouvre quand même) : il télécharge les fichiers, remplace les autres et redémarre. Vos paramètres et cartes restent inchangés. Pour désactiver cette vérification , définissez la valeur correspondante `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### Compteur d'utilisateurs

Depuis la version 1.41, lors de votre première ouverture de Feditor avec une connexion Internet, un petit fichier texte est téléchargé depuis ce dépôt, une seule fois par utilisateur Windows. GitHub comptabilise le nombre de téléchargements, ce qui me permet d'estimer le nombre d'utilisateurs. Aucun identifiant n'est créé et aucune information vous concernant, concernant votre ordinateur ou vos cartes, n'est transmise ; GitHub a accès à votre adresse IP, comme lors de la vérification des mises à jour. Pour éviter d'être comptabilisé, configurez la variable d'environnement `FEDITOR_NO_COUNT=1` avant la première ouverture de Feditor.

<a id="faq"></a>

## FAQ

**Est-ce gratuit ?** Oui, c’est gratuit, sans publicité, sans inscription et open source (AGPL-3.0). Il n’existe pas de version payante.

**Ai-je besoin d'OMSI 2 ?** Oui, Feditor lit votre installation d'OMSI 2. Il n'inclut ni ne télécharge le contenu d'OMSI.

**Les cartes modifiées fonctionnent-elles toujours dans OMSI 2 ?** Oui, Feditor enregistre les formats d’origine (`.map`, `.sli`, `.sco`, `global.cfg`…).

**Remplace-t-il l'éditeur d'OMSI 2 ?** Il le complète : vous pouvez utiliser les deux sur la même carte.

**Fonctionnera-t-il sur mon ancien ordinateur portable ?** Probablement : consultez [la configuration système requise](#system-requirements). Le mode ordinateur portable s’active automatiquement sur les PC à 2 cœurs et 4 Go de RAM.

**Linux/Mac ?** Pas officiellement (uniquement sous Windows). Sous Linux, il peut fonctionner avec Proton/Wine et VKD3D, mais sans garantie.

**Ma carte graphique ne prend pas en charge DirectX 12.** Les cartes compatibles DirectX 11 fonctionnent. En cas d'échec de DirectX 12, Feditor redémarre successivement avec Vulkan, OpenGL et enfin WARP. Vous pouvez forcer le lancement d'un mode de développement avec l'option `--vulkan` `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX``--openg` ou un `--warp` `gfx_backend.txt` à côté de l'exécutable.

**Ce programme contient-il un virus ?** Non. Le code source complet est disponible ici et l’archive ZIP a été créée à partir de celui-ci. Certains antivirus se méfient des nouveaux programmes non signés ; vous pouvez vérifier l’archive ZIP sur [VirusTotal](https://www.virustotal.com/).

<a id="common-problems"></a>

## Problèmes courants

| Problème | Fixer |
|---|---|
| Ne démarre pas / s'arrête immédiatement | Décompressez **tous les fichiers** (ne les exécutez pas directement depuis l'archive zip) dans un dossier où vous avez les droits d'écriture. Cochez `logfile.log` la case `crash_report.txt` correspondante à côté du fichier exe. |
| Demande systématiquement le dossier OMSI 2 | Le dossier de l'éditeur doit être accessible en écriture (et non dans `Program Files`). |
| Objets gris | Leur texture est encore en cours de chargement : veuillez patienter quelques secondes. |
| Faible nombre d'images par seconde | Consultez [la section Performances](#performance-reaching-60-fps) et mettez à jour vos pilotes de carte graphique. |
| Un ami ne peut pas se joindre | Utiliser **Online (internet)** Si vous n'êtes pas sur le même réseau, les deux appareils doivent autoriser l'accès au réseau. |

Vous avez trouvé un bug ? Ouvrez un [ticket](https://github.com/FelixAyram/Feditor-OMSI-2/issues) auprès de `logfile.log` et, s’il y en a un, `crash_report.txt`.

<a id="building-from-source"></a>

## Compilation à partir du code source

Vous avez besoin de Visual Studio 2022 (ou des outils de compilation) avec « Développement de bureau avec C++ », [CMake](https://cmake.org/) 3.24+, [vcpkg](https://github.com/microsoft/vcpkg) (x64-windows) avec les paquets suivants : `glfw3` et . [Rust](https://rustup.rs/)`imgui[glfw-binding,dx12-binding,win32-binding]` est également requis pour compiler openOMSI. Pour une archive ZIP : Python 3 avec .`pip install pyinstaller pygame moderngl Pillow`

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` Applique les modifications de Feditor à openOMSI (`patches/openOMSI-feditor.patch` voir [patches/README.md](patches/README.md)) ; la DLL compilée sans ces modifications gère différemment le trafic IA. Le programme se retrouve dans `build\Release\omsi_f4_viewer.exe`. Pour une version finale , exécutez `build_tools.ps1`, puis `package_release.ps1` (compile `dist\Feditor-<version>.zip`).

<a id="the-story-behind-feditor"></a>

## L'histoire de Feditor

Je suis **Félix**, d' **Argentine**.

OMSI m'a accompagné pendant une grande partie de ma vie. Dans les moments difficiles, prendre le volant, conduire de nuit sous la pluie, m'arrêter à chaque point de contrôle, c'était ce qui me permettait de me vider la tête et de respirer. Ce n'était jamais « juste un jeu » pour moi : c'était un refuge.

Et pendant que je conduisais, je rêvais toujours de la même chose : **créer mes propres cartes**. Les rues de ma ville, les tracés que je connais par cœur. Mais créer des cartes pour OMSI est difficile : l’éditeur officiel est ancien et lent, et on ne peut pas tester ses créations sans le fermer et relancer le jeu. Beaucoup de personnes pleines d’idées abandonnent avant même d’avoir terminé leur première rue.

**Feditor est ma façon de rendre la pareille à OMSI** : un outil pour simplifier, accélérer et rendre plus agréable la création de cartes, pour tous, du débutant qui ouvre l’éditeur pour la première fois aux cartographes chevronnés qui nous ont déjà tant apporté. Si cela permet à ne serait-ce qu’une seule personne de finaliser la carte de ses rêves, alors cela en aura valu la peine.

<a id="thanks-and-inspiration"></a>

## Merci et inspiration

- **[nEditor,](https://neditor.eu/en)** développé par **mmiki26**, est un éditeur de cartes moderne pour OMSI 2 et **ma principale source d'inspiration**. J'admire profondément le travail accompli : il a prouvé que la création de cartes pour OMSI pouvait retrouver une certaine modernité. Si vous recherchez un éditeur de cartes pour OMSI 2, jetez un œil à nEditor. Feditor est un projet indépendant, sans aucun lien avec nEditor.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt et Rüdiger Hülsmann) — pour avoir créé OMSI et l'avoir maintenu ouvert au modding pendant tant d'années.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — le simulateur libre et gratuit pour les bus et les cartes OMSI 2.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — un éditeur de cartes simple et ouvert pour openOMSI.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)** — un éditeur basé sur openMapper, avec de nombreuses idées pour les rues de Buenos Aires.
- **La communauté Blender et ses outils**, qui a permis à des milliers de personnes de créer du contenu : **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)** (space928, import/export de `.o3d`, `.sco` et `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), l' **exportateur de modèles O3D** de **MichauSto** et **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- **À tous les créateurs de cartes, moddeurs, repeints et testeurs** de la communauté OMSI (OMSI WebDisk, strefa-omsi, Steam Workshop, la communauté hispanophone et bien d'autres) : c'est grâce à vous qu'OMSI est toujours en vie.

<a id="support-feditor"></a>

## Prise en charge de Feditor

Feditor est gratuit et le restera. S'il vous fait gagner des heures de travail et que vous souhaitez m'aider à continuer à l'améliorer :

- **Cafecito (Argentine, en pesos) :** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (depuis n'importe quel autre pays) :** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal :** [paypal.me/Feditor OMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance :** [ouvrez dans l’application Binance](https://app.binance.com/uni-qr/Um8uXgfH) ou scannez le premier code
- **USDT, uniquement sur le réseau BNB Smart Chain (BEP20) :** `0xad7f264961124e760a873b073956458adb279020` (deuxième code). Les pièces envoyées via un autre réseau peuvent être perdues.

<img src="docs/assets/donate-binance.png" width="160" alt="Code QR Binance"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="Code QR de l'adresse USDT BEP20">

Faire un don est facultatif et ne débloque rien : tout le monde a accès au même éditeur. Merci !

<a id="contact-and-suggestions"></a>

## Contact et suggestions

Idées, suggestions, une fonctionnalité qui vous manque, ou juste pour dire bonjour — je lis tout :

- **Discord :** [rejoignez le serveur Feditor](https://discord.gg/9TWQfXzUXG) — annonces, aide, suggestions et vos cartes
- **OMSI WebDisk :** [page de Feditor](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **Courriel :** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (également dans l’éditeur :**Aide → Suggestions et contact**)
- **Instagram :** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn :** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Bogues :** veuillez ouvrir un [ticket](https://github.com/FelixAyram/Feditor-OMSI-2/issues) avec `logfile.log` les pièces jointes.

Si Feditor vous est utile, une étoile sur GitHub aidera davantage de membres de la communauté OMSI à le découvrir.

Les voitures du trafic sont basées sur des modèles de [Daniel Zhabotinsky](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), modifiés pour Feditor ; la liste complète se trouve dans `assets/own_cars/creditos.txt`.

<a id="license"></a>

## Licence

**Le nom, le logo et les crédits** sont réservés à l'auteur, et l'auteur vous demande de prendre contact avant de réutiliser le code ou sa logique : voir `NOTICE.md` et `AGENTS.md`.

Feditor est **un logiciel libre distribué** sous la **licence publique générale GNU Affero v3.0** (voir [lien `LICENSE`]). Il utilise openOMSI (AGPL-3.0) comme sous-module ; les composants tiers et leurs licences sont listés dans [lien] `NOTICE.md`.

OMSI et OMSI 2 sont des marques déposées de MR Software / Aerosoft. Feditor est un projet communautaire indépendant, sans lien ni affiliation avec ces sociétés.

<div align="center">

Fabriqué en Argentine par **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram))

[Site web](https://felixayram.github.io/Feditor-OMSI-2/) · [Téléchargements](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Problèmes](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>

# Notice

This program is free software: you can redistribute it and/or modify it under the terms of the
GNU Affero General Public License as published by the Free Software Foundation, version 3 of the
License (see `LICENSE`).

Copyright (C) 2026 FelixAyram for the parts written for Feditor. Those of other projects are their authors' (see below).

## Additional terms (section 7 of the AGPL-3.0)

For the material that FelixAyram added:

- **Credit (7b):** copies and modified versions must keep this notice, the copyright line above, and "Based on Feditor by
  FelixAyram — https://github.com/FelixAyram/Feditor-OMSI-2" where the program shows its own legal notices.
- **Origin (7c):** a modified version must say that it is one and must not be presented as the original.
- **Name and logo (7e):** the licence gives no right to use the name "Feditor" or its logo as the name or brand of another
  program.

## A request, not a condition

The author asks to be told before their code or its logic is reused in another project, by a person or with the help of an
AI (`AGENTS.md`): https://discord.gg/9TWQfXzUXG. It does not limit what the AGPL-3.0 allows.

## Derived work

Parts of the vehicle simulation (rigid-body chassis, suspension and damping, tyre grip, steering
geometry, sound mixing, OMSI script semantics) are ported from or based on
**openOMSI** — https://github.com/openOMSI-org/openOMSI — licensed under the GNU AGPL-3.0.
Ported files say so in a header comment.

The reader and writer of Euro Truck Simulator 2 maps (`src/ets2`) follow how these projects read the game's files:
**scs-parser-rs** by Yugveer06 (https://github.com/Yugveer06/scs-parser-rs, GPL-3.0) and **maps** by truckermudgeon
(https://github.com/truckermudgeon/maps, GPL-3.0) for the sectors and the archives, and **ts-map** by dariowouters
(https://github.com/dariowouters/ts-map, MIT) for the older versions of the sectors;
**ConverterPIX** by mwl4 (https://github.com/mwl4/ConverterPIX, LGPL-3.0) for the models, and SCS Software's own **Blender Tools**
(https://github.com/SCSSoftware/BlenderTools, GPL-2.0 or later) for the text files its Conversion Tools take (models, collisions and
crossings). `src/ets2/cityhash.cpp` is the 64-bit part of
Google's **CityHash** (MIT; its text is in the file). TruckLib by sk-zk (GPL-2.0 only) and the map-docs wiki were read to understand
the format; no code of them is used. No file of SCS Software is part of this program.

The editor's drivable bus runs **openOMSI's own vehicle simulation, unmodified**: the
`third_party/openOMSI` git submodule is compiled into `omsi_vehicle_ffi.dll` by
`ffi/omsi_vehicle_ffi` (a thin C ABI, `include/omsi/vehicle/oo_vehicle.h`). Its source is the
openOMSI repository at the pinned submodule commit.

The AI traffic's sounds (`ffi/omsi_vehicle_ffi/src/traffic_audio.rs`) began as a port of openOMSI's `traffic_audio.rs`. The
wind, cobbles, motorbike engine, sirens, air brake and brake squeal it adds are computed in that file from noise and tones:
no recording is used, so there is nothing to credit or license.

The lorries parked in the map generator's yards (`assets/camion`) use the frame, floor and rails of the trailer of "Auto mezzanine deck
trailer" by 3D (@scratchi), https://sketchfab.com/3d-models/auto-mezzanine-deck-trailer-6ca42681c69845caabe58ddda39ab348, Creative
Commons Attribution 4.0 (https://creativecommons.org/licenses/by/4.0/). Changes: only the trailer itself was used (no cargo, signs or
tractor), small parts were removed, and curtains, doors, wheels, lights, shading and paint were added. The tractor, wheels, curtains,
doors and textures are this project's own work, made by `tools/camion`.

The furniture of the story's houses (`assets/houses`) comes from third-party models under free licences, converted for the
editor by the scripts in `tools/house`. Each piece, its author, its licence and its original is listed in
`assets/houses/creditos.txt`.

The birds, dogs, rats, leaves and litter of the streets (`ffi/omsi_vehicle_ffi/src/wild`) are this project's own work, made by
its code. Their picture, `assets/wild/wild.png`, is made by `tools/wild_atlas.py` out of photographs that are all CC0-1.0
(public domain): LeafSet028, LeafSet030, Cardboard004 and Paper005 of **ambientCG** (https://ambientcg.com) for the leaves, the
cardboard and the paper, and "Fur of Tiger, Giraffe and Zebra"
(https://opengameart.org/content/fur-of-tiger-giraffe-and-zebra) for the hair. Feathers, labels and print are drawn by the script.
Their sizes and how they move follow published measurements (rock dove, brown rat, breed standards, Dial and Biewener 1993 for
the wingbeat); no model, drawing or picture of those sources is in here. The names of the cab's switches
(`ffi/omsi_vehicle_ffi/src/control_names.tsv`) come from openOMSI's translations (`omsi-app/locales/app.yml`, AGPL-3.0).

The rooms behind the windows (`assets/rooms/rooms.dds`) are panoramas of real ones from **Poly Haven** (https://polyhaven.com),
CC0-1.0 (https://polyhaven.com/license: no credit asked for, given all the same), turned into what the shader reads by
`tools/room_panoramas.py`. Each is at https://polyhaven.com/a/<name>.
**Greg Zaal**: `anniversary_lounge`, `fireplace`, `reading_room`, `lebombo`, `small_empty_house`, `wooden_lounge`, `blinds`,
`kiara_interior`, `hotel_room`, `cabin`, `lythwood_room`, `poly_haven_studio`, `bush_restaurant`; **Sergej Majboroda**:
`photo_studio_loft_hall`, `photo_studio_london_hall`, `brown_photostudio_05`, `brown_photostudio_06`, `combination_room`,
`christmas_photo_studio_07`, `studio_country_hall`, `brown_photostudio_07`, `small_empty_room_1`, `small_empty_room_2`,
`small_empty_room_3`, `decor_shop`, `comfy_cafe`, `entrance_hall`, `vestibule`; **Dario Barresi and Jenelle van Heerden**:
`relax_inn_seaview_suite`; **Oliksiy Yakovlyev**: `art_studio`, `artist_workshop`, `hospital_room`, `childrens_hospital`;
**Savva Zakharov**: `newman_cafeteria`; **Jenelle van Heerden**: `witsand_woolshop`; **Greg Zaal and Jarod Guest**:
`warm_restaurant`, `warm_bar`; **Dario Barresi**: `church_stairway`.
The sounds of the tyres on cobbles, paving, gravel, grates and the rest are made by the program itself (`tyre_sound.rs`): no recordings.

The animations that come with the mode "Animaciones de archivo" (`assets/animaciones`) are clips of the free packs **Universal
Animation Library** 1 and 2 of **Quaternius** (https://quaternius.com), CC0-1.0, taken out by `tools/clips_pack.py`. Files that
people add themselves stay on their computer, under the licence they have.

The motorbikes, scooters, bicycles and electric kick scooters of the traffic (`assets/two_wheels`: models, textures, scripts
and sounds) are this project's own work, made by the scripts in `tools/two_wheels`: no third-party model, photograph or
recording is in them.

The cars of the optional vehicle pack (`assets/own_cars` in the source) are modified versions of models by **Daniel Zhabotinsky**
(https://sketchfab.com/DanielZhabotinsky), published under the Creative Commons Attribution 4.0 licence
(https://creativecommons.org/licenses/by/4.0/). Badges and plate letters were removed; doors, people, lights, lighter
distance versions and paint were added. Each file and its original is listed in `assets/own_cars_credits.txt`.

The metro, train, trolleybus and tram-bus of the same pack (`assets/own_transit`) are this project's own work, made by the scripts
in `tools/own_transit`. The letters of their destination signs are drawn from **DejaVu Sans Bold** (Bitstream Vera and DejaVu
fonts licence, https://dejavu-fonts.github.io/License.html).

The map generator's bus corridors (thin platforms beside the bus lanes, no car turning across them, the look of the
Juan B. Justo stations) follow ideas of **OpenAgus**, a fork of openMapper, licensed under the GNU AGPL-3.0. No code
of it was copied.

The route map generator's photographed house fronts (`src/routegen/fronts*.cpp`) are ported from **OpenAgus /
openMapper** (`src/zone/look`), licensed under the GNU AGPL-3.0. Their pictures, `assets/barrio/barrio_*.jpg`, are
photographs of Buenos Aires by Just a Man (Wikimedia Commons), Bastian Greshake Tzovaras (Panoramax Argentina) and
others, cropped and retouched, under **CC BY 2.0 / 4.0 and CC BY-SA 4.0**: every author, source and licence is listed in
`assets/barrio/AUTORES.txt`, which is written beside the textures of each generated map (`barrio_autores.txt`) and
must stay with them when a map is handed on.

The fronts of other places (`assets/looks/<id>/hoja_*.jpg`, `techo_*.jpg`) are cut out of freely licensed photographs
(Wikimedia Commons, Panoramax), straightened and retouched. Each folder's `AUTORES.txt` lists every author, source and
licence; it is written beside the textures of each generated map (`asp_<id>_autores.txt`) and must stay with them too.

The street tiles (`assets/looks/calles`) are made from photographs of Panoramax, Wikimedia Commons and Poly Haven; authors,
links and licences in `assets/looks/calles/AUTORES.txt`. Those made from CC BY-SA photographs keep that licence.

Where the generated houses stand and how high they are (`src/routegen/footprints.*`,
`src/routegen/route_map_gen_prints.inc.cpp`) is ported from the same project (`src/zone/overture.rs`, `pmtiles.rs`,
`mvt.rs`, `heights.rs`, `plan.rs`, `site.rs`, `align.rs`), GNU AGPL-3.0. The data is downloaded while a map is made:
building outlines © OpenStreetMap contributors, **Overture Maps Foundation**, Microsoft, Google Open Buildings and Esri
(ODbL), and building heights from Google's **Open Buildings 2.5D Temporal** data set (CC BY 4.0 / ODbL). Heights still missing, and buildings nobody else has, come from the
**GlobalBuildingAtlas** (Zhu et al., Technical University of Munich, https://doi.org/10.14459/2025mp1782307; CC BY-NC 4.0: not for
commercial use), read from its public copy at Source Cooperative with the zstd decoder in `third_party/zstd` (Meta, BSD licence). The offline street backups are Geofabrik's extracts of OpenStreetMap (ODbL).

The small network that looks for bus bays in an aerial picture (`assets/bays/bays.net`, `src/routegen/bus_bays.*`) was trained for
Feditor with labels from © OpenStreetMap contributors (ODbL) and open aerial pictures: **PDOK** Luchtfoto (Netherlands, CC BY 4.0),
**IGN** BD ORTHO (France, Licence Ouverte 2.0), **swisstopo** SWISSIMAGE (Switzerland, open data, source: Federal Office of Topography
swisstopo) and **PNOA**, © Instituto Geográfico Nacional de España (CC BY 4.0). None of those pictures is included.

Which shops there are, and of what trade (`src/routegen/shop_*`): © OpenStreetMap contributors (ODbL) and, where those are few, the
places of the **Overture Maps Foundation** (https://overturemaps.org): Meta, Microsoft and others (CDLA-Permissive-2.0), Foursquare
(Apache-2.0), AllThePlaces (CC0-1.0). Only their trade, position, confidence and whether they are open are used, never a name. The
fronts themselves are drawn by the generator.

Where a country or a city publishes better measurements, a new map uses them (`src/routegen/city_models.*`,
`src/routegen/place_data.*`; nothing of it is bundled, each piece is downloaded while the map is made):

- Ground heights: **Mapterhorn** (https://mapterhorn.com; each country's own survey, listed at https://mapterhorn.com/attribution)
  and the **Lands Department of the Hong Kong SAR** (CSDI Portal, https://portal.csdi.gov.hk), which also gives Hong Kong's buildings.
- Hong Kong's textured 3D buildings (only when asked for, and only those already on the PC or fetched with the user's own key):
  Government of the Hong Kong Special Administrative Region, Lands Department, **Open3Dhk** (https://3d.map.gov.hk/). The credit
  goes into the map that uses them. Their import was written by **KF8311**.
- Land cover (what the ground is where OpenStreetMap says nothing): **ESA WorldCover 2021**, © ESA WorldCover project, contains modified Copernicus Sentinel data, by way of Overture Maps Foundation (CC BY 4.0)
- Trees and woods: canopy heights of the **Version 2 High Resolution Canopy Height Maps** (CHMv2), Meta and World Resources
  Institute, 2026, CC BY 4.0; source imagery (c) 2016 Vantor.
- Buildings: **3DBAG** by the 3D geoinformation group of TU Delft and 3DGI (CC BY 4.0), **IGN** BD TOPO (France, Licence Ouverte 2.0),
  the **Estonian Land and Spatial Development Board** (ETAK), the **City of New York** (NYC Open Data), **Geobasis NRW**, the
  **Bayerische Vermessungsverwaltung** (CC BY 4.0), **GeoBasis-DE / LVermGeoRP** (dl-de/by-2-0), **Geoportal Berlin** (dl-de/zero-2-0),
  **GeoBasis-DE / LGB** (dl-de/by-2-0), Project **PLATEAU** (MLIT, Japan, CC BY 4.0; its photographed fronts too), **GeoSampa**
  (Prefeitura de São Paulo) and **Buenos Aires Data** (GCBA, "Tejido urbano", CC BY 2.5 AR). Most were found through the list
  **awesome-citygml** (https://github.com/OloOcki/awesome-citygml).
- Lines of other years: the history of **OpenStreetMap** and **OpenHistoricalMap** (https://www.openhistoricalmap.org), and old
  GTFS files kept by the **Mobility Database**; each belongs to the agency that published it.

From versions of Feditor that others made and published under the same licence (GNU AGPL-3.0): the NeTEx timetable reader
(`src/routegen/netex_import.*`) and the guards against very large or broken street data (`graph.cpp`, `turns.cpp`, `smooth.cpp`,
`route_map_gen_mouths.inc.cpp`, `route_preview_window.cpp`) are from **Feditor Renew** by Technicolor789
(https://github.com/Technicolor789/Feditor-OMSI-2_Renew); the measured sidewalk widths follow spotteurdu932's fork
(https://github.com/spotteurdu932/Feditor-OMSI-2); two fixes to attached objects are Shiko215's.

The street tools (`src/editor/street_*.cpp`,
`src/app/detail/modules/mod_street_tools.inc.cpp`, `mod_street_more.inc.cpp`: level crossings with their lights, barriers and bell, humps, ends of
streets, garage entrances, Metrobus, bridges, stops, green wave...) are ported from or follow **OpenAgus / openMapper** —
https://github.com/agustinrichettajuan-collab/OpenAgus — licensed under the GNU AGPL-3.0.

The layout of BeamNG's `.cdae` files (`src/beamng_convert/cdae.cpp`) was learnt from **Blender_BeamNG_CDAE** by Paul Hirch —
https://github.com/Grille/Blender_BeamNG_CDAE — MIT. No code of it is included.

The bay painted at British bus stops (`src/routegen/stop_marks.hpp`) follows diagram 1025.1 as figure 13-71 of the
Traffic Signs Manual, chapter 3, shows it: Crown copyright, Department for Transport, Open Government Licence v3.0. Only
its layout is used; it is drawn here.

## Third-party components

| Component | Licence |
|---|---|
| GLFW | zlib |
| Dear ImGui | MIT |
| miniaudio | Public domain / MIT-0 |
| miniz | MIT |
| bcdec (Sergii Kudlai) | MIT |
| SMAA | MIT |
| AMD FidelityFX Super Resolution 1.0 (`third_party/fsr1`, unmodified; Copyright (c) 2021 Advanced Micro Devices, Inc.) | MIT |
| ECC (`third_party/ECC`) | MIT |
| Ultralight (optional, `OMSI_ULTRALIGHT_ROOT`) | Proprietary — **not** AGPL-compatible: release builds must be built without it |

### Bundled in the release zip (so nothing else has to be installed)

| Component | Licence |
|---|---|
| Microsoft Visual C++ runtime (`msvcp140*.dll`, `vcruntime140*.dll`) | Microsoft Visual Studio redistributable files |
| vkd3d-proton 3.1 (`vkd3d/d3d12.dll`, `vkd3d/d3d12core.dll`, unmodified; source: https://github.com/HansKristian-Work/vkd3d-proton/releases/tag/v3.1) | LGPL-2.1-or-later — loaded at run time only for `--gfx vulkan`; replaceable with your own build |
| DXVK 3.1.1 (`vkd3d/dxgi.dll`, unmodified; https://github.com/doitsujin/dxvk/releases/tag/v3.1.1) | zlib |
| vkd3d-proton 2.14.1, 2.6, 2.0 (`vkd3d/vulkan13`, `vkd3d/vulkan11`, `vkd3d/vulkan11min`, unmodified; source: the same repository, tags v2.14.1, v2.6, v2.0) | LGPL-2.1-or-later — loaded at run time only, on drivers too old for 3.1 |
| DXVK 2.6.2, 1.10.3 (`dxgi.dll` of those folders, unmodified; tags v2.6.2, v1.10.3) | zlib |
| AMD FSR 3.1 (`amd_fidelityfx_dx12.dll` and the headers in `third_party/fsr31`, unmodified, from the FidelityFX SDK 1.1.4: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v1.1.4; Copyright (C) 2024 Advanced Micro Devices, Inc.) | MIT (`third_party/fsr31/LICENSE.txt`) |
| Python 3 runtime (frozen tools in `tools\`) | PSF License |
| PyInstaller bootloader | GPL-2.0 with the PyInstaller bootloader exception |
| pygame / SDL2 | LGPL-2.1 / zlib |
| moderngl, glcontext | MIT |
| Pillow | MIT-CMU (HPND) |
| Tcl/Tk | Tcl/Tk license (BSD-style) |

## Feditor for Android

The app in `android/` is a modified version of Feditor: its screens, touch controls and drawing (`android/app`,
`android/native`) were written for it; the reading and writing of maps are this repository's own sources. It is inspired by
openOMSI, without any code of openOMSI's own app, screens or touch controls. Driving runs the same vehicle library as on the PC
(`ffi/omsi_vehicle_ffi`, openOMSI's simulation with `patches/openOMSI-feditor.patch`, GNU AGPL-3.0). It also contains:

| Component | Licence |
|---|---|
| stb_image, stb_image_write (`third_party/stb`), stb_truetype (`android/native/third_party`) | MIT or public domain |
| Zstandard decoder (`third_party/zstd`) | BSD-3-Clause |
| bcdec (`third_party/bcdec`) | MIT or public domain |
| miniz (`third_party/miniz`) | MIT |
| The Rust crates of openOMSI's simulation | MIT, Apache-2.0 and other permissive licences |
| Oboe (Google; sound of the simulation) | Apache-2.0 |
| libc++ of the Android NDK | Apache-2.0 with the LLVM exception |

## Not part of this program

OMSI 2 and its content are © MR Software / Aerosoft and are required separately; no OMSI 2 files
are distributed here. Extracted third-party game code (for example `docs/beamng_re/lua_extract/`)
must not be published.

NVIDIA DLSS is not part of this program either: no NVIDIA library, header or logo is in the source or in the release zip.
Someone with an RTX card may download Streamline from NVIDIA (https://github.com/NVIDIA-RTX/Streamline/releases, under NVIDIA's
own licences) and put it beside their own copy; `src/gfx/streamline.cpp` then loads it at run time through its public interface
(MIT), with declarations written for this program. The combination is that user's: do not redistribute it.

# Hong Kong 3D building import

The `tools/` utilities prepare an offline cache. By default, route generation reads that cache only. An opt-in checkbox can run the Python preparer during Hong Kong map generation to fetch and cache missing sheets.

## What it does

- Converts WGS84 longitude/latitude to Hong Kong 1980 Grid (`EPSG:2326`) with `pyproj` and `always_xy=True`.
- Looks up intersecting `1:1000` sheets from a local CSV rectangle index.
- Downloads Open3Dhk `FBX` ZIP archives by default on `download`/`prepare`, or during opt-in route-generation preparation. `FBX` includes textures and UVs; `FBX0` is smaller but untextured. Archives and converted sheets are cached separately by format and sheet ID.
- Treats HTTP 404 as a procedural-building fallback, fails clearly on HTTP 401, and reuses cached ZIPs without requiring an API key.
- Safely extracts ZIPs and converts georeferenced OBJ vertices to OMSI object axes (`x=east, y=up, z=north`) around one caller-supplied map origin.
- Converts downloaded FBX models through the open-source Assimp CLI to OBJ before applying the same coordinate conversion.
- Writes attribution into converted OBJ comments and `feditor_hk_metadata.json`. Generated scenery-object folders also receive `feditor_hk_attribution.txt`.

The converter accepts `--source-axes auto` to infer one of the georeferenced OBJ axis layouts, or an explicit `enu` (`x=easting,y=northing,z=height`), `eun` (`x=easting,y=height,z=northing`), or `eun-neg-n` (`x=easting,y=height,z=-northing`). Automatic inference fails clearly if coordinates are ambiguous or not in the expected EPSG:2326 ranges. The supplied FBX sample was verified as `eun-neg-n`; its heights are metres relative to Hong Kong Principal Datum, so use a height offset of `0`.

## Sheet index input

The official Lands Department iG1000 sheet-index PDF is a visual overview of parent 1:20,000 sheets and quadrants, not a machine-readable table of individual 1:1000 sheet boundaries. This prototype therefore requires a local CSV with rectangle bounds in EPSG:2326:

```csv
sheet_id,min_e,min_n,max_e,max_n,min_lon,min_lat,max_lon,max_lat
```

The EPSG:2326 extents are authoritative; the WGS84 bounds are derived from their corners for route-generation lookup. The project does not ship guessed sheet extents.

The supplied iC1000 File Geodatabase contains the authoritative `TileIndex` layer in EPSG:2326. Create the local CSV once with the optional GIS dependencies:

```powershell
python -m pip install -r tools/hk_3d_buildings/requirements-gis.txt
python tools/hk_3d_buildings/hk_3d_import.py index-from-fgdb `
  --source D:\Downloads\Digital_Land_Boundary_Map_iC1000_FGDB.zip `
  --output "$env:LOCALAPPDATA\Feditor\HK3DBuildings\sheet_index.csv"
```

The generated CSV and its attribution metadata stay local; the source archive is not copied into the repository.

## Setup and examples

```powershell
python -m pip install -r tools/hk_3d_buildings/requirements.txt

# Optional alternative to entering it in Feditor's masked per-generation field:
$env:HK_MAP_API_KEY = '<your-local-key>'

python tools/hk_3d_buildings/hk_3d_import.py point `
  --lat 22.30 --lon 114.17 --origin 836694.05 819069.80 0

python tools/hk_3d_buildings/hk_3d_import.py lookup `
  --index C:\path\to\verified_sheet_index.csv --bbox 114.15 22.28 114.20 22.33

python tools/hk_3d_buildings/hk_3d_import.py prepare `
  --index C:\path\to\verified_sheet_index.csv --bbox 114.15 22.28 114.20 22.33 `
  --origin 836694.05 819069.80 0 --source-axes auto
```

`prepare` uses the one origin for every sheet in the request, so adjacent sheets do not drift. It requests textured `FBX` by default, then uses the Assimp CLI to convert each FBX to OBJ; install Assimp and make `assimp.exe` available on `PATH`, or pass `--assimp` with its full path. Pass `--format FBX0` to choose smaller untextured downloads. Cached archives and conversions are under format-specific directories in the user cache (`%LOCALAPPDATA%\Feditor\HK3DBuildings` on Windows by default). Downloads stream to a persistent `.zip.part` file and resume with HTTP Range when supported; transient failures retry with exponential backoff. The default has no archive-size cap, but checks free disk space with a 128 MiB reserve before and during download and extraction. Optional limits can be set with `HK_3D_MAX_ARCHIVE_BYTES` / `HK_3D_MAX_EXTRACTED_BYTES` or `--max-archive-bytes` / `--max-extracted-bytes` (`0` disables a limit). Feditor opens a separate console for the Python fetch and shows its progress separately from map-tile generation. A cached 404 is not retried unless `--retry-missing` is passed.

Each converted sheet contains `feditor_hk_objects.csv`, with each OBJ's path and WGS84 center. Route generation places only entries under the archive's `BUILDING` folder; infrastructure and terrain remain cached but are not treated as buildings. With automatic preparation disabled, route generation reads only these local manifests and the local sheet index. Textured conversions are stored under `converted\fbx\obj\<sheet-id>` and take priority; FBX0 conversions are under `converted\fbx0\obj\<sheet-id>`. Legacy/manual conversions under `converted\obj\<sheet-id>` remain supported as a fallback.

## Generate a Hong Kong map

1. Start the rebuilt Feditor and open the route-map import window.
2. Select Hong Kong and choose the route or lines for the map.
3. In the generation-options step, leave **Hong Kong 3D buildings (local cache)** enabled. It is enabled by default for Hong Kong; turn it off to use only the normal building generator.
4. Optionally enable **Prepare missing Hong Kong 3D sheets automatically**. This runs the local Python tool before generation, reuses prepared sheets, and downloads uncached sheets sequentially. It requires Python 3 with `pyproj`, the Assimp CLI on `PATH`, and the local `sheet_index.csv`. Enter an API key in the masked field for that generation, or configure `HK_MAP_API_KEY`; the entered key is not written to the route recipe or command line. Leave automatic preparation off for fully offline generation. Missing sheets and HTTP 404 responses still use procedural buildings.
5. Continue to the final step and start map generation. Prepared sheets use the cached 3D models; sheets without prepared models (including cached HTTP 404s) use procedural buildings.

The supplied `11-NW-10B` archive and its object manifest are prepared under `%LOCALAPPDATA%\Feditor\HK3DBuildings\converted\obj\11-NW-10B`. A route only uses these models when its generated tiles intersect that sheet.

The [download API](https://3d.map.gov.hk/download-api) is `https://download.map.gov.hk/api/3d-zip/{format}/{tile_sheet_num}.zip?key=...`; its supported formats are `FBX0` and `FBX`. The preparer uses textured `FBX` so building UVs and facade textures are available; this format can be much larger than `FBX0`. The Lands Department [iG1000 sheet index page](https://www.landsd.gov.hk/en/survey-mapping/mapping/other-products/geo-reference-database.html) links the current overview PDF. Keep requests sequential and cached; the [Open3Dhk terms](https://3d.map.gov.hk/download-api) require attribution to the Government and website and restrict excessive API usage. Generated metadata includes attribution.

## Verification boundary

The tests cover projection, sheet lookup, both FBX API formats, OBJ axis conversion (including automatic inference from georeferenced coordinates), georeferenced placement manifests, Assimp invocation, cache reuse, HTTP 401, and HTTP 404. The supplied iC1000 FGDB contains 4,711 `TileIndex` multipolygons in EPSG:2326. Assimp's OBJ export uses x=easting, y=height, z=negative northing; conversion to OMSI uses `x=east, y=up, z=north`. Full conversion produced 204 objects with heights from 22.34 to 199.43 m and no negative vertex heights; all referenced MTL and texture files were found. [Lands Department metadata](https://3d.map.gov.hk/metadata/8f923a13-773f-4d3c-bfa4-cf6c4357c4a5?l=en) states heights are in metres relative to Hong Kong Principal Datum, so the converter records and uses a zero height offset. HK route generation writes `.o3d`/`.sco` assets from the local cache and uses textured FBX conversions when available; legacy FBX0 cache remains available as fallback.

### Local FBX archive conversion

Some individual-model archives contain binary FBX instead of OBJ. For an already downloaded local ZIP, install the open-source [Assimp command-line tool](https://github.com/assimp/assimp) and run:

```powershell
python tools/hk_3d_buildings/hk_3d_import.py convert-archive `
  --archive D:\path\to\11-NW-10B.zip --sheet 11-NW-10B `
  --output "$env:LOCALAPPDATA\Feditor\HK3DBuildings\converted\fbx\obj\11-NW-10B" `
  --origin 836750 822200 0 --source-axes eun-neg-n
```

The command never downloads or changes the source archive. Assimp is an external CLI dependency; it is not bundled or added to Feditor's runtime dependencies. The supplied sample was exported with `eun-neg-n`; use `H0=0` to preserve its HKPD heights.

Run tests without an API key:

```powershell
python -m unittest discover -s tools/hk_3d_buildings -p "test_*.py"
```

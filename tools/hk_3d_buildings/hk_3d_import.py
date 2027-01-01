#!/usr/bin/env python3
"""Offline-first Lands Department HK 3D sheet downloader and OBJ coordinate prototype."""
from __future__ import annotations

import argparse
import csv
import http.client
import json
import math
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
import zlib
from dataclasses import asdict, dataclass
from pathlib import Path, PureWindowsPath
from typing import Callable, Iterable

API_BASE = "https://download.map.gov.hk/api/3d-zip"
ATTRIBUTION = (
    "Source: Government of the Hong Kong Special Administrative Region, Lands Department, "
    "Open3Dhk (https://3d.map.gov.hk/)."
)
SHEET_ID = re.compile(r"[0-9]+-(?:NW|NE|SW|SE)-[0-9]+[A-D]\Z", re.IGNORECASE)
DOWNLOAD_TIMEOUT_SECONDS = 300
DOWNLOAD_MAX_ATTEMPTS = 5
DOWNLOAD_BACKOFF_SECONDS = 2
DOWNLOAD_LOG_INTERVAL_SECONDS = 5
DISK_SPACE_RESERVE_BYTES = 128 * 1024 * 1024
DOWNLOAD_CHUNK_BYTES = 1024 * 1024
DISK_CHECK_INTERVAL_BYTES = 64 * 1024 * 1024


class ImportFailure(RuntimeError):
    """A user-actionable failure in the prototype pipeline."""


def _write_progress_file(path: Path, content: str) -> None:
    with path.open("a", encoding="utf-8") as progress:
        progress.write(content)
        progress.flush()


@dataclass(frozen=True)
class SheetBounds:
    sheet_id: str
    min_e: float
    min_n: float
    max_e: float
    max_n: float

    def intersects(self, min_e: float, min_n: float, max_e: float, max_n: float) -> bool:
        return not (self.max_e < min_e or self.min_e > max_e or self.max_n < min_n or self.min_n > max_n)


def _transformer():
    try:
        from pyproj import Transformer
    except ImportError as exc:
        raise ImportFailure(
            "pyproj is required; install the tool dependency with "
            "python -m pip install -r tools/hk_3d_buildings/requirements.txt"
        ) from exc
    return Transformer.from_crs("EPSG:4326", "EPSG:2326", always_xy=True)


def _inverse_transformer():
    try:
        from pyproj import Transformer
    except ImportError as exc:
        raise ImportFailure(
            "pyproj is required; install the tool dependency with "
            "python -m pip install -r tools/hk_3d_buildings/requirements.txt"
        ) from exc
    return Transformer.from_crs("EPSG:2326", "EPSG:4326", always_xy=True)


def project_lonlat(lon: float, lat: float) -> tuple[float, float]:
    if not math.isfinite(lon) or not math.isfinite(lat) or not -180 <= lon <= 180 or not -90 <= lat <= 90:
        raise ImportFailure("longitude/latitude is outside valid WGS84 ranges")
    easting, northing = _transformer().transform(lon, lat, errcheck=True)
    if not (700_000 <= easting <= 1_000_000 and 700_000 <= northing <= 1_000_000):
        raise ImportFailure("coordinate does not project into the expected Hong Kong grid area")
    return easting, northing


def project_bbox(west: float, south: float, east: float, north: float) -> tuple[float, float, float, float]:
    if not all(math.isfinite(value) for value in (west, south, east, north)):
        raise ImportFailure("bbox coordinates must be finite numbers")
    if not (-180 <= west < east <= 180 and -90 <= south < north <= 90):
        raise ImportFailure("bbox must be ordered west,south,east,north with nonzero area")
    transform = _transformer()
    points: list[tuple[float, float]] = []
    for row in range(9):
        lat = south + (north - south) * row / 8
        for col in range(9):
            lon = west + (east - west) * col / 8
            easting, northing = transform.transform(lon, lat, errcheck=True)
            points.append((easting, northing))
    if not any(700_000 <= e <= 1_000_000 and 700_000 <= n <= 1_000_000 for e, n in points):
        return (0.0, 0.0, 0.0, 0.0)
    return (
        min(p[0] for p in points),
        min(p[1] for p in points),
        max(p[0] for p in points),
        max(p[1] for p in points),
    )


def read_sheet_index(path: Path) -> list[SheetBounds]:
    required = {"sheet_id", "min_e", "min_n", "max_e", "max_n"}
    result: list[SheetBounds] = []
    seen: set[str] = set()
    try:
        with path.open("r", encoding="utf-8-sig", newline="") as stream:
            reader = csv.DictReader(stream)
            if not reader.fieldnames or not required.issubset(reader.fieldnames):
                raise ImportFailure("sheet index must have columns: sheet_id,min_e,min_n,max_e,max_n")
            for line, row in enumerate(reader, 2):
                sheet = (row.get("sheet_id") or "").strip().upper()
                if not SHEET_ID.fullmatch(sheet):
                    raise ImportFailure(f"{path}:{line}: invalid 1:1000 sheet identifier {sheet!r}")
                if sheet in seen:
                    raise ImportFailure(f"{path}:{line}: duplicate sheet identifier {sheet}")
                try:
                    bounds = SheetBounds(
                        sheet,
                        float(row["min_e"]),
                        float(row["min_n"]),
                        float(row["max_e"]),
                        float(row["max_n"]),
                    )
                except (TypeError, ValueError) as exc:
                    raise ImportFailure(f"{path}:{line}: sheet bounds must be numeric") from exc
                if bounds.min_e >= bounds.max_e or bounds.min_n >= bounds.max_n:
                    raise ImportFailure(f"{path}:{line}: sheet bounds are empty or reversed")
                seen.add(sheet)
                result.append(bounds)
    except OSError as exc:
        raise ImportFailure(f"cannot read sheet index {path}: {exc}") from exc
    return result


def index_from_fgdb(source: Path, output: Path) -> int:
    try:
        import pyogrio
        from shapely import from_wkb
    except ImportError as exc:
        raise ImportFailure(
            "pyogrio and shapely are required to read iC1000 File Geodatabases; install "
            "tools/hk_3d_buildings/requirements-gis.txt"
        ) from exc

    def find_gdb(root: Path) -> Path:
        matches = [path for path in root.rglob("*.gdb") if path.is_dir()]
        if len(matches) != 1:
            raise ImportFailure(f"expected exactly one .gdb directory in {root}, found {len(matches)}")
        return matches[0]

    def write_index(gdb: Path) -> int:
        try:
            layers = pyogrio.list_layers(gdb)
            if not any(str(layer[0]) == "TileIndex" for layer in layers):
                raise ImportFailure(f"File Geodatabase has no TileIndex layer: {gdb}")
            info = pyogrio.read_info(gdb, layer="TileIndex")
            if info.get("crs") != "EPSG:2326":
                raise ImportFailure(f"TileIndex must be EPSG:2326, found {info.get('crs')!r}")
            metadata, _fids, geometries, columns = pyogrio.raw.read(
                gdb,
                layer="TileIndex",
                columns=["SHEETNO"],
            )
        except (OSError, RuntimeError, ValueError) as exc:
            raise ImportFailure(f"cannot read iC1000 TileIndex from {gdb}: {exc}") from exc

        if "SHEETNO" not in metadata["fields"] or not columns:
            raise ImportFailure(f"TileIndex has no SHEETNO values: {gdb}")
        sheet_ids = columns[0]
        if len(sheet_ids) != len(geometries) or len(sheet_ids) == 0:
            raise ImportFailure(f"TileIndex has no complete sheet geometries: {gdb}")

        bounds_rows: list[SheetBounds] = []
        geographic_rows: list[tuple[float, float, float, float]] = []
        seen: set[str] = set()
        inverse = _inverse_transformer()
        for sheet_value, geometry_bytes in zip(sheet_ids, geometries):
            sheet_id = str(sheet_value).strip().upper()
            if not SHEET_ID.fullmatch(sheet_id):
                raise ImportFailure(f"TileIndex contains an invalid sheet identifier: {sheet_id!r}")
            if sheet_id in seen:
                raise ImportFailure(f"TileIndex contains duplicate sheet identifier: {sheet_id}")
            try:
                geometry = from_wkb(geometry_bytes)
            except (TypeError, ValueError) as exc:
                raise ImportFailure(f"cannot decode TileIndex geometry for {sheet_id}") from exc
            if geometry.is_empty or not geometry.is_valid:
                raise ImportFailure(f"TileIndex geometry is empty or invalid for {sheet_id}")
            min_e, min_n, max_e, max_n = geometry.bounds
            if not all(math.isfinite(value) for value in (min_e, min_n, max_e, max_n)):
                raise ImportFailure(f"TileIndex geometry has non-finite bounds for {sheet_id}")
            if min_e >= max_e or min_n >= max_n:
                raise ImportFailure(f"TileIndex geometry has empty bounds for {sheet_id}")
            corners = (
                inverse.transform(min_e, min_n, errcheck=True),
                inverse.transform(min_e, max_n, errcheck=True),
                inverse.transform(max_e, min_n, errcheck=True),
                inverse.transform(max_e, max_n, errcheck=True),
            )
            geographic_rows.append(
                (
                    min(point[0] for point in corners),
                    min(point[1] for point in corners),
                    max(point[0] for point in corners),
                    max(point[1] for point in corners),
                )
            )
            seen.add(sheet_id)
            bounds_rows.append(SheetBounds(sheet_id, min_e, min_n, max_e, max_n))

        output.parent.mkdir(parents=True, exist_ok=True)
        temp_path = output.with_name(output.name + ".tmp")
        try:
            with temp_path.open("w", encoding="utf-8-sig", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(
                    ("sheet_id", "min_e", "min_n", "max_e", "max_n", "min_lon", "min_lat", "max_lon", "max_lat")
                )
                for sheet, geographic in zip(bounds_rows, geographic_rows):
                    writer.writerow((sheet.sheet_id, sheet.min_e, sheet.min_n, sheet.max_e, sheet.max_n, *geographic))
            os.replace(temp_path, output)
        finally:
            temp_path.unlink(missing_ok=True)
        _write_json(
            output.with_name(output.name + ".metadata.json"),
            {
                "source": "HKSAR Lands Department iC1000 Digital Land Boundary Map",
                "source_archive": source.name,
                "layer": "TileIndex",
                "epsg": 2326,
                "sheet_count": len(bounds_rows),
                "attribution": ATTRIBUTION,
            },
        )
        return len(bounds_rows)

    if source.is_dir():
        return write_index(source if source.suffix.lower() == ".gdb" else find_gdb(source))
    if not source.is_file() or source.suffix.lower() != ".zip":
        raise ImportFailure(f"source must be an iC1000 FGDB directory or ZIP archive: {source}")
    with tempfile.TemporaryDirectory(prefix="hk-ic1000-index-") as temp_name:
        extracted = extract_archive(source, Path(temp_name) / "source")
        return write_index(find_gdb(extracted))


def lookup_sheets(
    index: Iterable[SheetBounds], min_e: float, min_n: float, max_e: float, max_n: float
) -> list[SheetBounds]:
    return sorted(
        (sheet for sheet in index if sheet.intersects(min_e, min_n, max_e, max_n)),
        key=lambda sheet: sheet.sheet_id,
    )


def default_cache_dir() -> Path:
    if os.name == "nt" and os.environ.get("LOCALAPPDATA"):
        return Path(os.environ["LOCALAPPDATA"]) / "Feditor" / "HK3DBuildings"
    return Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "feditor" / "hk_3d_buildings"


def _write_json(path: Path, payload: dict[str, object]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + ".tmp")
    temp.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(temp, path)


def _metadata_path(cache: Path, fmt: str, sheet_id: str) -> Path:
    return cache / "metadata" / fmt / f"{sheet_id}.json"


def _resolve_byte_limit(value: int | None, environment_name: str) -> int | None:
    if value is None:
        raw = os.environ.get(environment_name)
        if raw is None or not raw.strip():
            return None
        try:
            value = int(raw)
        except ValueError as exc:
            raise ImportFailure(f"{environment_name} must be a non-negative number of bytes") from exc
    if value < 0:
        raise ImportFailure(f"{environment_name} must be a non-negative number of bytes")
    return value or None


def _enforce_byte_limit(size: int, maximum: int | None, description: str) -> None:
    if maximum is not None and size > maximum:
        raise ImportFailure(f"{description} is larger than the configured {maximum}-byte limit")


def _check_disk_space(path: Path, required_bytes: int = 0) -> None:
    try:
        free_bytes = shutil.disk_usage(path).free
    except OSError as exc:
        raise ImportFailure(f"cannot check free disk space at {path}: {exc}") from exc
    required = max(0, required_bytes) + DISK_SPACE_RESERVE_BYTES
    if free_bytes < required:
        raise ImportFailure(
            f"not enough free disk space at {path}: need {required:,} bytes including a safety reserve, "
            f"have {free_bytes:,}"
        )


def _format_bytes(value: int) -> str:
    amount = float(value)
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if amount < 1024 or unit == "TB":
            return f"{amount:.1f} {unit}"
        amount /= 1024
    return f"{amount:.1f} TB"


def _parse_content_range(value: str | None) -> tuple[int, int, int | None] | None:
    if value is None:
        return None
    match = re.fullmatch(r"bytes\s+(\d+)-(\d+)/(\d+|\*)", value.strip(), re.IGNORECASE)
    if match is None:
        return None
    start, end = int(match.group(1)), int(match.group(2))
    total = None if match.group(3) == "*" else int(match.group(3))
    if start > end or (total is not None and end >= total):
        return None
    return start, end, total


def _parse_unsatisfied_range(value: str | None) -> int | None:
    if value is None:
        return None
    match = re.fullmatch(r"bytes\s+\*/(\d+)", value.strip(), re.IGNORECASE)
    return int(match.group(1)) if match else None


def _valid_cached_zip(path: Path, max_extracted_bytes: int | None = None) -> bool:
    try:
        with zipfile.ZipFile(path) as archive:
            expanded_size = sum(item.file_size for item in archive.infolist())
            if max_extracted_bytes is not None and expanded_size > max_extracted_bytes:
                return False
            return archive.testzip() is None
    except (OSError, RuntimeError, NotImplementedError, zlib.error, zipfile.BadZipFile):
        return False


def download_archive(
    cache: Path,
    fmt: str,
    sheet_id: str,
    *,
    api_key: str | None = None,
    api_base: str = API_BASE,
    retry_missing: bool = False,
    progress: Callable[[int, int | None], None] | None = None,
    max_archive_bytes: int | None = None,
    max_extracted_bytes: int | None = None,
) -> Path | None:
    fmt = fmt.upper()
    sheet_id = sheet_id.upper()
    if fmt not in {"FBX0", "FBX"}:
        raise ImportFailure("the Open3Dhk download API supports FBX0 and FBX formats")
    if not SHEET_ID.fullmatch(sheet_id):
        raise ImportFailure(f"invalid 1:1000 sheet identifier {sheet_id!r}")

    max_archive_bytes = _resolve_byte_limit(max_archive_bytes, "HK_3D_MAX_ARCHIVE_BYTES")
    max_extracted_bytes = _resolve_byte_limit(max_extracted_bytes, "HK_3D_MAX_EXTRACTED_BYTES")
    cache_format = fmt.lower()
    archive_path = cache / "archives" / cache_format / f"{sheet_id}.zip"
    metadata_path = _metadata_path(cache, cache_format, sheet_id)
    if archive_path.is_file():
        if not _valid_cached_zip(archive_path, max_extracted_bytes):
            raise ImportFailure(f"cached archive is invalid: {archive_path}; move it aside and retry")
        return archive_path

    if not retry_missing and metadata_path.is_file():
        try:
            saved = json.loads(metadata_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            saved = {}
        if saved.get("status") == "not_found":
            return None

    api_key = api_key if api_key is not None else os.environ.get("HK_MAP_API_KEY", "")
    if not api_key.strip():
        raise ImportFailure("HK_MAP_API_KEY is unset; configure it locally before downloading uncached sheets")

    url = f"{api_base.rstrip('/')}/{fmt}/{urllib.parse.quote(sheet_id, safe='')}.zip"
    url += "?" + urllib.parse.urlencode({"key": api_key})
    archive_path.parent.mkdir(parents=True, exist_ok=True)
    part_path = archive_path.with_name(archive_path.name + ".part")
    _check_disk_space(archive_path.parent)
    started = time.monotonic()

    def finish_download() -> Path:
        if not _valid_cached_zip(part_path, max_extracted_bytes):
            part_path.unlink(missing_ok=True)
            raise ImportFailure(f"downloaded archive for {sheet_id} failed ZIP integrity or expanded-size validation")
        os.replace(part_path, archive_path)
        _write_json(
            metadata_path,
            {
                "status": "downloaded",
                "format": fmt,
                "sheet_id": sheet_id,
                "archive": archive_path.name,
                "source": "HKSAR Lands Department Open3Dhk",
                "attribution": ATTRIBUTION,
            },
        )
        return archive_path

    for attempt in range(1, DOWNLOAD_MAX_ATTEMPTS + 1):
        offset = part_path.stat().st_size if part_path.is_file() else 0
        _enforce_byte_limit(offset, max_archive_bytes, f"partial archive for {sheet_id}")
        retry_after: str | None = None
        headers = {
            "User-Agent": "Feditor-HK3D-building-tool/0.1",
            "Accept-Encoding": "identity",
        }
        if offset:
            headers["Range"] = f"bytes={offset}-"
        request = urllib.request.Request(url, headers=headers)
        attempt_started = time.monotonic()
        try:
            with urllib.request.urlopen(request, timeout=DOWNLOAD_TIMEOUT_SECONDS) as response:
                status = response.status
                content_range = _parse_content_range(response.headers.get("Content-Range"))
                try:
                    content_length = int(response.headers.get("Content-Length", ""))
                    if content_length <= 0:
                        content_length = None
                except ValueError:
                    content_length = None

                if status == 206:
                    if content_range is None or content_range[0] != offset:
                        raise ImportFailure(f"server returned an invalid byte range while downloading {sheet_id}")
                    range_start, range_end, range_total = content_range
                    range_length = range_end - range_start + 1
                    if content_length is not None and content_length != range_length:
                        raise ImportFailure(f"server returned an inconsistent byte range while downloading {sheet_id}")
                    file_offset = offset
                    expected_total = range_total or (file_offset + content_length if content_length is not None else None)
                    expected_response = content_length or range_length
                    mode = "ab" if offset else "wb"
                elif status == 200:
                    if offset:
                        part_path.unlink(missing_ok=True)
                    file_offset = 0
                    expected_total = content_length
                    expected_response = content_length
                    mode = "wb"
                else:
                    raise ImportFailure(f"HK 3D download returned HTTP {status} for {sheet_id}")

                if expected_total is not None:
                    _enforce_byte_limit(expected_total, max_archive_bytes, f"archive for {sheet_id}")
                    _check_disk_space(archive_path.parent, max(0, expected_total - file_offset))
                received_response = 0
                transferred_this_run = 0
                last_log = attempt_started - DOWNLOAD_LOG_INTERVAL_SECONDS
                bytes_since_sync = 0
                if progress is not None:
                    progress(file_offset, expected_total)
                with part_path.open(mode) as output:
                    try:
                        while chunk := response.read(DOWNLOAD_CHUNK_BYTES):
                            next_size = file_offset + received_response + len(chunk)
                            _enforce_byte_limit(next_size, max_archive_bytes, f"archive for {sheet_id}")
                            if expected_total is None:
                                _check_disk_space(archive_path.parent, len(chunk))
                            elif next_size > expected_total:
                                raise ImportFailure(f"server sent more data than declared for {sheet_id}")
                            output.write(chunk)
                            received_response += len(chunk)
                            transferred_this_run += len(chunk)
                            bytes_since_sync += len(chunk)
                            now = time.monotonic()
                            if bytes_since_sync >= DISK_CHECK_INTERVAL_BYTES:
                                remaining = max(0, (expected_total or next_size) - next_size)
                                _check_disk_space(archive_path.parent, remaining)
                                output.flush()
                                os.fsync(output.fileno())
                                bytes_since_sync = 0
                            if progress is not None:
                                progress(file_offset + received_response, expected_total)
                            if now - last_log >= DOWNLOAD_LOG_INTERVAL_SECONDS:
                                elapsed = max(now - attempt_started, 0.001)
                                downloaded = file_offset + received_response
                                speed = transferred_this_run / elapsed
                                percent = f"{downloaded * 100 / expected_total:.1f}%" if expected_total else "unknown"
                                print(
                                    f"[HK 3D] {sheet_id}: {_format_bytes(downloaded)} / "
                                    f"{_format_bytes(expected_total) if expected_total else 'unknown'} "
                                    f"({percent}), {_format_bytes(int(speed))}/s",
                                    file=sys.stderr,
                                    flush=True,
                                )
                                last_log = now
                    finally:
                        output.flush()
                        os.fsync(output.fileno())

                if expected_response is not None and received_response != expected_response:
                    raise http.client.IncompleteRead(b"", expected_response - received_response)
                final_size = part_path.stat().st_size
                if expected_total is not None and final_size != expected_total:
                    raise http.client.IncompleteRead(b"", expected_total - final_size)
                elapsed = max(time.monotonic() - attempt_started, 0.001)
                speed = transferred_this_run / elapsed
                percent = f"{final_size * 100 / expected_total:.1f}%" if expected_total else "unknown"
                print(
                    f"[HK 3D] {sheet_id}: {_format_bytes(final_size)} / "
                    f"{_format_bytes(expected_total) if expected_total else 'unknown'} "
                    f"({percent}), {_format_bytes(int(speed))}/s; validating ZIP",
                    file=sys.stderr,
                    flush=True,
                )
                return finish_download()
        except urllib.error.HTTPError as exc:
            status = exc.code
            range_total = _parse_unsatisfied_range(exc.headers.get("Content-Range"))
            retry_after = exc.headers.get("Retry-After")
            exc.close()
            if status == 404:
                part_path.unlink(missing_ok=True)
                _write_json(
                    metadata_path,
                    {
                        "status": "not_found",
                        "format": fmt,
                        "sheet_id": sheet_id,
                        "fallback": "procedural buildings",
                        "source": "HKSAR Lands Department Open3Dhk",
                        "attribution": ATTRIBUTION,
                    },
                )
                return None
            if status == 401:
                raise ImportFailure("HTTP 401: HK_MAP_API_KEY is invalid, expired, or not authorized") from None
            if status == 416 and offset:
                if range_total == offset:
                    return finish_download()
                part_path.unlink(missing_ok=True)
                retry_reason = f"server rejected the resume offset for {sheet_id}; restarting from zero"
            elif status in {408, 429} or 500 <= status <= 599:
                retry_reason = f"HTTP {status} while downloading {sheet_id}"
            else:
                raise ImportFailure(f"HK 3D download returned HTTP {status} for {sheet_id}") from None
        except (urllib.error.URLError, TimeoutError, ConnectionError, http.client.IncompleteRead) as exc:
            retry_reason = f"interrupted download for {sheet_id}: {exc}"
        except OSError as exc:
            raise ImportFailure(f"could not write the download for {sheet_id}: {exc}") from exc

        if attempt >= DOWNLOAD_MAX_ATTEMPTS:
            raise ImportFailure(
                f"HK 3D download for {sheet_id} did not complete after {DOWNLOAD_MAX_ATTEMPTS} attempts: {retry_reason}"
            )
        delay = min(60, DOWNLOAD_BACKOFF_SECONDS * (2 ** (attempt - 1)))
        if retry_after is not None:
            try:
                delay = max(delay, min(120, int(retry_after)))
            except ValueError:
                pass
        print(
            f"[HK 3D] {retry_reason}; retrying in {delay}s "
            f"({attempt}/{DOWNLOAD_MAX_ATTEMPTS - 1} retries used)",
            file=sys.stderr,
            flush=True,
        )
        time.sleep(delay)
    raise ImportFailure(f"HK 3D download for {sheet_id} did not complete")


def extract_archive(
    archive_path: Path,
    destination: Path,
    *,
    max_extracted_bytes: int | None = None,
) -> Path:
    max_extracted_bytes = _resolve_byte_limit(max_extracted_bytes, "HK_3D_MAX_EXTRACTED_BYTES")
    marker = destination / ".feditor-extract.json"
    if marker.is_file():
        return destination
    if destination.exists():
        raise ImportFailure(f"extraction directory exists without a completion marker: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(archive_path) as archive:
        members = archive.infolist()
        total_expanded_bytes = sum(item.file_size for item in members)
        _enforce_byte_limit(total_expanded_bytes, max_extracted_bytes, f"expanded archive {archive_path.name}")
        _check_disk_space(destination.parent, total_expanded_bytes)
        with tempfile.TemporaryDirectory(prefix=f".{destination.name}.", dir=destination.parent) as temp_name:
            temp_dir = Path(temp_name)
            root = temp_dir.resolve()
            extracted_bytes = 0
            next_disk_check = DISK_CHECK_INTERVAL_BYTES
            for member in members:
                win_path = PureWindowsPath(member.filename)
                if win_path.is_absolute() or ".." in win_path.parts or (win_path.parts and ":" in win_path.parts[0]):
                    raise ImportFailure(f"unsafe archive member path: {member.filename!r}")
                mode = member.external_attr >> 16
                if stat.S_ISLNK(mode):
                    raise ImportFailure(f"archive contains a symbolic link: {member.filename!r}")
                target = (temp_dir / Path(*win_path.parts)).resolve()
                if target != root and root not in target.parents:
                    raise ImportFailure(f"unsafe archive member path: {member.filename!r}")
                if member.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                else:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(member) as source, target.open("wb") as output:
                        while chunk := source.read(DOWNLOAD_CHUNK_BYTES):
                            extracted_bytes += len(chunk)
                            _enforce_byte_limit(
                                extracted_bytes, max_extracted_bytes, f"expanded archive {archive_path.name}"
                            )
                            if extracted_bytes >= next_disk_check:
                                _check_disk_space(destination.parent, max(0, total_expanded_bytes - extracted_bytes))
                                next_disk_check = extracted_bytes + DISK_CHECK_INTERVAL_BYTES
                            output.write(chunk)
            _write_json(
                temp_dir / ".feditor-extract.json",
                {
                    "archive": archive_path.name,
                    "source": "HKSAR Lands Department Open3Dhk",
                    "attribution": ATTRIBUTION,
                },
            )
            os.replace(temp_dir, destination)
    return destination


def _detect_obj_axes(tokens: list[str], line_number: int, path: Path) -> str:
    if len(tokens) < 4:
        raise ImportFailure(f"{path}:{line_number}: OBJ vertex needs three coordinates")
    try:
        x, y, z = (float(tokens[i]) for i in range(1, 4))
    except ValueError as exc:
        raise ImportFailure(f"{path}:{line_number}: OBJ vertex has a non-numeric coordinate") from exc

    def is_grid(value: float) -> bool:
        return 700_000 <= value <= 1_000_000

    def is_height(value: float) -> bool:
        return -1_000 <= value <= 10_000

    if is_grid(x) and is_grid(y) and is_height(z):
        return "enu"
    if is_grid(x) and is_height(y) and is_grid(z):
        return "eun"
    if is_grid(x) and is_height(y) and is_grid(-z):
        return "eun-neg-n"
    raise ImportFailure(
        f"{path}:{line_number}: could not infer OBJ axes from georeferenced coordinates; "
        "inspect a sample OBJ and set --source-axes explicitly"
    )


def _obj_position(tokens: list[str], axes: str, line_number: int, path: Path) -> tuple[float, float, float]:
    if len(tokens) < 4:
        raise ImportFailure(f"{path}:{line_number}: OBJ vertex needs three coordinates")
    try:
        x, y, z = (float(tokens[i]) for i in range(1, 4))
    except ValueError as exc:
        raise ImportFailure(f"{path}:{line_number}: OBJ vertex has a non-numeric coordinate") from exc
    if axes == "enu":
        easting, northing, height = x, y, z
    elif axes == "eun":
        easting, height, northing = x, y, z
    else:
        easting, height, northing = x, y, -z
    if not (700_000 <= easting <= 1_000_000 and 700_000 <= northing <= 1_000_000):
        raise ImportFailure(
            f"{path}:{line_number}: selected axes do not look like georeferenced EPSG:2326 coordinates; "
            "inspect a sample OBJ before choosing --source-axes"
        )
    if not -1_000 <= height <= 10_000:
        raise ImportFailure(f"{path}:{line_number}: selected height axis is outside the expected range")
    return easting, northing, height


def convert_obj(
    source: Path,
    destination: Path,
    *,
    source_axes: str,
    origin: tuple[float, float, float],
) -> dict[str, object]:
    if source_axes not in {"auto", "enu", "eun", "eun-neg-n"}:
        raise ImportFailure(
            "source_axes must be 'auto', 'enu' (x=E,y=N,z=up), 'eun' (x=E,y=up,z=N), "
            "or 'eun-neg-n' (x=E,y=up,z=-N)"
        )
    e0, n0, h0 = origin
    if not all(math.isfinite(value) for value in origin):
        raise ImportFailure("origin E0,N0,H0 must be finite numbers")
    detected_axes = source_axes
    try:
        with source.open("r", encoding="utf-8-sig") as stream:
            found_vertex = False
            for line_number, line in enumerate(stream, 1):
                tokens = line.strip().split()
                if not found_vertex and tokens and tokens[0] == "v":
                    found_vertex = True
                    if source_axes == "auto":
                        detected_axes = _detect_obj_axes(tokens, line_number, source)
        encoding = "utf-8-sig"
    except UnicodeDecodeError:
        encoding = "cp1252"
        if source_axes == "auto":
            with source.open("r", encoding=encoding) as stream:
                found_vertex = False
                for line_number, line in enumerate(stream, 1):
                    tokens = line.strip().split()
                    if not found_vertex and tokens and tokens[0] == "v":
                        found_vertex = True
                        detected_axes = _detect_obj_axes(tokens, line_number, source)

    source_min = [float("inf")] * 3
    source_max = [float("-inf")] * 3
    local_min = [float("inf")] * 3
    local_max = [float("-inf")] * 3
    vertices = faces = 0
    destination.parent.mkdir(parents=True, exist_ok=True)
    temp_path: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", newline="\n", prefix=f".{destination.name}.",
            suffix=".part", dir=destination.parent, delete=False,
        ) as output:
            temp_path = Path(output.name)
            output.write(f"# {ATTRIBUTION}\n")
            output.write("# Converted to local OMSI OBJ axes: x=east, y=up, z=north.\n")
            with source.open("r", encoding=encoding) as stream:
                for line_number, line in enumerate(stream, 1):
                    tokens = line.strip().split()
                    if tokens and tokens[0] == "v":
                        easting, northing, height = _obj_position(tokens, detected_axes, line_number, source)
                        local = (easting - e0, height - h0, northing - n0)
                        for i, value in enumerate((easting, northing, height)):
                            source_min[i] = min(source_min[i], value)
                            source_max[i] = max(source_max[i], value)
                        for i, value in enumerate(local):
                            local_min[i] = min(local_min[i], value)
                            local_max[i] = max(local_max[i], value)
                        tail = " " + " ".join(tokens[4:]) if len(tokens) > 4 else ""
                        output.write(f"v {local[0]:.9f} {local[1]:.9f} {local[2]:.9f}{tail}\n")
                        vertices += 1
                    elif tokens and tokens[0] == "vn":
                        if len(tokens) < 4:
                            raise ImportFailure(f"{source}:{line_number}: OBJ normal needs three coordinates")
                        try:
                            nx, ny, nz = (float(tokens[i]) for i in range(1, 4))
                        except ValueError as exc:
                            raise ImportFailure(f"{source}:{line_number}: OBJ normal has a non-numeric coordinate") from exc
                        if detected_axes == "enu":
                            local_normal = (nx, nz, ny)
                        elif detected_axes == "eun-neg-n":
                            local_normal = (nx, ny, -nz)
                        else:
                            local_normal = (nx, ny, nz)
                        tail = " " + " ".join(tokens[4:]) if len(tokens) > 4 else ""
                        output.write(f"vn {local_normal[0]:.9f} {local_normal[1]:.9f} {local_normal[2]:.9f}{tail}\n")
                    else:
                        if tokens and tokens[0] == "f":
                            faces += 1
                            if detected_axes in ("enu", "eun-neg-n") and len(tokens) >= 4:
                                comment = ""
                                face = line
                                if "#" in line:
                                    face, comment = line.split("#", 1)
                                    comment = "#" + comment
                                tokens = face.split()
                                line = "f " + " ".join(reversed(tokens[1:]))
                                if comment:
                                    line += " " + comment
                        output.write(line if line.endswith("\n") else line + "\n")
        if vertices == 0:
            raise ImportFailure(f"OBJ contains no vertices: {source}")
        os.replace(temp_path, destination)
        temp_path = None
    finally:
        if temp_path is not None:
            temp_path.unlink(missing_ok=True)
    return {
        "source_obj": source.name,
        "converted_obj": destination.name,
        "source_axes": detected_axes,
        "requested_source_axes": source_axes,
        "output_axes": "E,up,N",
        "origin_epsg2326_hkpd": {"e": e0, "n": n0, "h": h0},
        "source_bounds_e_n_h": {"min": source_min, "max": source_max},
        "local_bounds_e_up_n": {"min": local_min, "max": local_max},
        "vertex_count": vertices,
        "face_count": faces,
        "height_datum": "Hong Kong Principal Datum (HKPD), metres; verified from Lands Department metadata",
        "attribution": ATTRIBUTION,
    }


def convert_obj_tree(
    extracted: Path,
    destination: Path,
    *,
    sheet_id: str,
    source_axes: str,
    origin: tuple[float, float, float],
    download_format: str | None = None,
) -> list[Path]:
    all_obj_files = sorted(extracted.rglob("*.obj"))
    if not all_obj_files:
        raise ImportFailure(f"no OBJ files found in extracted archive for {sheet_id}")
    # Route generation only consumes BUILDING models. Open3Dhk vegetation and
    # other feature layers can use a different or local coordinate system, so
    # trying to transform them can abort preparation for every later sheet.
    obj_files = [
        path
        for path in all_obj_files
        if len(path.relative_to(extracted).parts) == 1
        or path.relative_to(extracted).parts[0].upper() == "BUILDING"
    ]
    if destination.exists():
        manifest_path = destination / "feditor_hk_metadata.json"
        if manifest_path.is_file():
            saved = json.loads(manifest_path.read_text(encoding="utf-8"))
            if (
                saved.get("requested_source_axes", saved.get("source_axes")) == source_axes
                and saved.get("origin") == list(origin)
                and saved.get("download_format") == download_format
            ):
                _write_object_index(destination, saved)
                return [destination / obj.relative_to(extracted) for obj in obj_files]
        raise ImportFailure(f"converted output already exists with different settings: {destination}")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{destination.name}.", dir=destination.parent) as temp_name:
        temp_dir = Path(temp_name)
        shutil.copytree(extracted, temp_dir, dirs_exist_ok=True)
        summaries = []
        converted: list[Path] = []
        inverse = _inverse_transformer()
        for source in obj_files:
            target = temp_dir / source.relative_to(extracted)
            summary = convert_obj(source, target, source_axes=source_axes, origin=origin)
            summary["obj_path"] = target.relative_to(temp_dir).as_posix()
            bounds = summary["source_bounds_e_n_h"]
            minimum = bounds["min"]
            maximum = bounds["max"]
            center_e = (minimum[0] + maximum[0]) * 0.5
            center_n = (minimum[1] + maximum[1]) * 0.5
            center_lon, center_lat = inverse.transform(center_e, center_n, errcheck=True)
            summary["center_epsg2326_e_n"] = [center_e, center_n]
            summary["center_wgs84_lat_lon"] = [center_lat, center_lon]
            summaries.append(summary)
            converted.append(destination / target.relative_to(temp_dir))
        metadata = {
            "source": "HKSAR Lands Department Open3Dhk",
            "sheet_id": sheet_id,
            "source_axes": sorted({summary["source_axes"] for summary in summaries}) if source_axes == "auto" else source_axes,
            "requested_source_axes": source_axes,
            "download_format": download_format,
            "origin": list(origin),
            "vertical_datum": "Hong Kong Principal Datum (HKPD), metres",
            "height_offset": 0.0,
            "objects": summaries,
            "attribution": ATTRIBUTION,
        }
        _write_json(temp_dir / "feditor_hk_metadata.json", metadata)
        _write_object_index(temp_dir, metadata)
        os.replace(temp_dir, destination)
    return converted


def _write_object_index(destination: Path, metadata: dict[str, object]) -> None:
    inverse = _inverse_transformer()
    objects = metadata.get("objects")
    if not isinstance(objects, list):
        raise ImportFailure(f"converted metadata has no object list: {destination}")
    rows = []
    for item in objects:
        if not isinstance(item, dict):
            raise ImportFailure(f"converted metadata contains an invalid object entry: {destination}")
        bounds = item.get("source_bounds_e_n_h")
        if not isinstance(bounds, dict) or not isinstance(bounds.get("min"), list) or not isinstance(bounds.get("max"), list):
            raise ImportFailure(f"converted metadata has no source bounds for {item.get('source_obj', 'object')}")
        minimum, maximum = bounds["min"], bounds["max"]
        if len(minimum) != 3 or len(maximum) != 3:
            raise ImportFailure(f"converted metadata has invalid source bounds for {item.get('source_obj', 'object')}")
        center_e = (float(minimum[0]) + float(maximum[0])) * 0.5
        center_n = (float(minimum[1]) + float(maximum[1])) * 0.5
        if item.get("center_epsg2326_e_n") and item.get("center_wgs84_lat_lon"):
            center_e, center_n = map(float, item["center_epsg2326_e_n"])
            center_lat, center_lon = map(float, item["center_wgs84_lat_lon"])
        else:
            center_lon, center_lat = inverse.transform(center_e, center_n, errcheck=True)
        relative = item.get("obj_path")
        if not isinstance(relative, str) or not relative:
            matches = list(destination.rglob(str(item.get("converted_obj", ""))))
            if len(matches) != 1:
                raise ImportFailure(f"cannot uniquely locate converted OBJ for {item.get('source_obj', 'object')}")
            relative = matches[0].relative_to(destination).as_posix()
        rows.append(
            (
                relative,
                center_lat,
                center_lon,
                center_e,
                center_n,
                float(minimum[2]),
                float(maximum[2]),
            )
        )
    index = destination / "feditor_hk_objects.csv"
    with index.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("obj_path", "center_lat", "center_lon", "center_e", "center_n", "min_height", "max_height"))
        writer.writerows(rows)


def export_fbx_to_obj(source: Path, destination: Path, *, assimp_executable: str = "assimp") -> None:
    executable = shutil.which(assimp_executable)
    if executable is None:
        raise ImportFailure(
            f"Assimp CLI was not found ({assimp_executable!r}); install the open-source Assimp command-line tool "
            "or pass its path with --assimp"
        )
    destination.parent.mkdir(parents=True, exist_ok=True)
    command = [executable, "export", str(source), str(destination), "-fobj"]
    try:
        result = subprocess.run(command, capture_output=True, text=True, check=False)
    except OSError as exc:
        raise ImportFailure(f"could not run Assimp for {source}: {exc}") from exc
    if result.returncode != 0:
        detail = result.stderr.strip() or result.stdout.strip()
        suffix = f": {detail}" if detail else ""
        raise ImportFailure(f"Assimp could not convert {source.name} (exit code {result.returncode}){suffix}")
    if not destination.is_file():
        raise ImportFailure(f"Assimp reported success but did not create {destination}")


def convert_fbx_tree(
    extracted: Path,
    destination: Path,
    *,
    sheet_id: str,
    source_axes: str,
    origin: tuple[float, float, float],
    assimp_executable: str = "assimp",
    download_format: str | None = None,
) -> list[Path]:
    fbx_files = sorted(
        (path for path in extracted.rglob("*") if path.is_file() and path.suffix.lower() == ".fbx")
    )
    if not fbx_files:
        raise ImportFailure(f"no FBX files found in extracted archive for {sheet_id}")
    if destination.exists():
        raise ImportFailure(f"converted output already exists: {destination}")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{destination.name}.", dir=destination.parent) as temp_name:
        staging = Path(temp_name) / "source"
        shutil.copytree(extracted, staging)
        for source in fbx_files:
            relative = source.relative_to(extracted)
            staged_source = staging / relative
            export_fbx_to_obj(
                staged_source,
                staged_source.with_suffix(".obj"),
                assimp_executable=assimp_executable,
            )
            staged_source.unlink()
        return convert_obj_tree(
            staging,
            destination,
            sheet_id=sheet_id,
            source_axes=source_axes,
            origin=origin,
            download_format=download_format,
        )


def _parse_bbox(values: list[float]) -> tuple[float, float, float, float]:
    return project_bbox(values[0], values[1], values[2], values[3])


def _add_cache_arg(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--cache", type=Path, default=default_cache_dir(), help="local cache root")


def _converted_sheet_ready(
    output_root: Path,
    sheet_id: str,
    origin: tuple[float, ...],
    *,
    download_format: str | None = None,
) -> bool:
    sheet_dir = output_root / "obj" / sheet_id
    metadata_path = sheet_dir / "feditor_hk_metadata.json"
    if not metadata_path.is_file() or not (sheet_dir / "feditor_hk_objects.csv").is_file():
        return False
    try:
        metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return False
    if not isinstance(metadata, dict):
        return False
    objects = metadata.get("objects")
    saved_origin = metadata.get("origin")
    if (
        metadata.get("sheet_id") != sheet_id
        or metadata.get("download_format") != download_format
        or not isinstance(saved_origin, list)
        or len(saved_origin) != 3
        or not isinstance(objects, list)
    ):
        return False
    try:
        saved_height_origin = float(saved_origin[2])
    except (TypeError, ValueError):
        return False
    if not math.isclose(saved_height_origin, origin[2], abs_tol=1e-9):
        return False
    for item in objects:
        if (
            not isinstance(item, dict)
            or item.get("output_axes") != "E,up,N"
            or not isinstance(item.get("obj_path"), str)
        ):
            return False
        relative = Path(item["obj_path"])
        if relative.is_absolute() or ".." in relative.parts or not (sheet_dir / relative).is_file():
            return False
    return True


def make_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    point = commands.add_parser("point", help="project one WGS84 point into EPSG:2326")
    point.add_argument("--lat", required=True, type=float)
    point.add_argument("--lon", required=True, type=float)
    point.add_argument("--origin", required=True, nargs=3, type=float, metavar=("E0", "N0", "H0"))

    index = commands.add_parser("index-from-fgdb", help="create a sheet-bounds CSV from an iC1000 FGDB ZIP")
    index.add_argument("--source", required=True, type=Path, help="iC1000 FGDB ZIP or extracted .gdb directory")
    index.add_argument("--output", required=True, type=Path, help="local sheet-bounds CSV output")

    lookup = commands.add_parser("lookup", help="find sheet IDs intersecting a WGS84 route bbox")
    lookup.add_argument("--index", required=True, type=Path, help="CSV sheet boundary table in EPSG:2326")
    lookup.add_argument("--bbox", required=True, nargs=4, type=float, metavar=("WEST", "SOUTH", "EAST", "NORTH"))

    download = commands.add_parser("download", help="download or reuse one cached textured FBX sheet archive")
    download.add_argument("--sheet", required=True)
    download.add_argument(
        "--format",
        choices=("FBX", "FBX0"),
        default="FBX",
        help="FB includes textures; FBX0 is smaller and untextured",
    )
    download.add_argument("--retry-missing", action="store_true", help="retry a previously cached HTTP 404")
    download.add_argument("--max-archive-bytes", type=int, help="optional archive size cap; 0 disables the cap")
    download.add_argument("--max-extracted-bytes", type=int, help="optional expanded size cap; 0 disables the cap")
    _add_cache_arg(download)

    prepare = commands.add_parser("prepare", help="download FBX sheets, then locally convert them to OMSI OBJ")
    prepare.add_argument("--index", required=True, type=Path, help="CSV sheet boundary table in EPSG:2326")
    prepare.add_argument("--bbox", required=True, nargs=4, type=float, metavar=("WEST", "SOUTH", "EAST", "NORTH"))
    prepare.add_argument("--origin", required=True, nargs=3, type=float, metavar=("E0", "N0", "H0"))
    prepare.add_argument("--source-axes", required=True, choices=("auto", "enu", "eun", "eun-neg-n"))
    prepare.add_argument(
        "--format",
        choices=("FBX", "FBX0"),
        default="FBX",
        help="FB includes textures; FBX0 is smaller and untextured",
    )
    prepare.add_argument("--retry-missing", action="store_true", help="retry previously cached HTTP 404s")
    prepare.add_argument("--delay", type=float, default=1.0, help="minimum seconds between uncached requests (default: 1)")
    prepare.add_argument("--output", type=Path, help="converted output root (default: CACHE/converted/<format>)")
    prepare.add_argument("--assimp", default="assimp", help="Assimp CLI executable or path")
    prepare.add_argument("--progress-file", type=Path, help=argparse.SUPPRESS)
    prepare.add_argument("--max-archive-bytes", type=int, help="optional archive size cap; 0 disables the cap")
    prepare.add_argument("--max-extracted-bytes", type=int, help="optional expanded size cap; 0 disables the cap")
    _add_cache_arg(prepare)

    convert_archive = commands.add_parser(
        "convert-archive", help="convert a local FBX ZIP with Assimp, then transform its OBJ models"
    )
    convert_archive.add_argument("--archive", required=True, type=Path, help="local FBX ZIP archive")
    convert_archive.add_argument("--sheet", required=True)
    convert_archive.add_argument("--output", required=True, type=Path, help="converted output directory")
    convert_archive.add_argument("--origin", required=True, nargs=3, type=float, metavar=("E0", "N0", "H0"))
    convert_archive.add_argument("--source-axes", required=True, choices=("auto", "enu", "eun", "eun-neg-n"))
    convert_archive.add_argument("--assimp", default="assimp", help="Assimp CLI executable or path")
    return parser


def run(args: argparse.Namespace) -> int:
    if args.command == "point":
        easting, northing = project_lonlat(args.lon, args.lat)
        e0, n0, h0 = args.origin
        print(
            json.dumps(
                {
                    "input_wgs84_lat_lon": [args.lat, args.lon],
                    "epsg": 2326,
                    "easting_northing": [easting, northing],
                    "local_e_up_n": [easting - e0, -h0, northing - n0],
                },
                indent=2,
            )
        )
        return 0
    if args.command == "index-from-fgdb":
        count = index_from_fgdb(args.source, args.output)
        print(
            json.dumps(
                {
                    "status": "indexed",
                    "sheet_count": count,
                    "epsg": 2326,
                    "csv": str(args.output),
                    "metadata": str(args.output.with_name(args.output.name + ".metadata.json")),
                },
                indent=2,
            )
        )
        return 0
    if args.command == "lookup":
        min_e, min_n, max_e, max_n = _parse_bbox(args.bbox)
        sheets = lookup_sheets(read_sheet_index(args.index), min_e, min_n, max_e, max_n)
        print(json.dumps([asdict(sheet) for sheet in sheets], indent=2))
        if not sheets:
            print("No indexed HK sheet intersects this bbox; use procedural buildings.", file=sys.stderr)
        return 0
    if args.command == "download":
        archive = download_archive(
            args.cache,
            args.format,
            args.sheet,
            retry_missing=args.retry_missing,
            max_archive_bytes=args.max_archive_bytes,
            max_extracted_bytes=args.max_extracted_bytes,
        )
        if archive is None:
            print(json.dumps({"sheet_id": args.sheet.upper(), "status": "not_found", "fallback": "procedural buildings"}))
        else:
            print(json.dumps({"sheet_id": args.sheet.upper(), "status": "cached", "archive": str(archive)}))
        return 0
    if args.command == "prepare":
        min_e, min_n, max_e, max_n = _parse_bbox(args.bbox)
        sheets = lookup_sheets(read_sheet_index(args.index), min_e, min_n, max_e, max_n)
        if not sheets:
            print(json.dumps({"status": "procedural_fallback", "reason": "no indexed HK sheet intersects bbox"}))
            return 0
        api_format = args.format
        cache_format = api_format.lower()
        output_root = args.output or args.cache / "converted" / cache_format
        origin = tuple(args.origin)
        results: list[dict[str, object]] = []
        last_request = 0.0
        total_sheets = len(sheets)
        last_console_progress = -10
        last_console_message = ""

        def report_progress(completed_sheets: int, current_fraction: float, message: str) -> None:
            nonlocal last_console_progress, last_console_message
            overall = (completed_sheets + max(0.0, min(1.0, current_fraction))) / total_sheets
            permille = round(overall * 1000)
            if args.progress_file is not None:
                _write_progress_file(
                    args.progress_file, f"FEDITOR_HK_PROGRESS\t{total_sheets}\t{permille}\t{message}\n"
                )
            if permille - last_console_progress >= 10 or message != last_console_message:
                print(f"[HK 3D] {permille / 10:.1f}% - {message}", flush=True)
                last_console_progress = permille
                last_console_message = message

        report_progress(0, 0.0, "Matching route sheets")
        for sheet_number, sheet in enumerate(sheets):
            report_progress(sheet_number, 0.0, f"{sheet.sheet_id}: checking cache")
            if _converted_sheet_ready(output_root, sheet.sheet_id, origin, download_format=api_format):
                results.append({"sheet_id": sheet.sheet_id, "status": "already_prepared"})
                report_progress(sheet_number + 1, 0.0, f"{sheet.sheet_id}: already prepared")
                continue
            metadata_path = _metadata_path(args.cache, cache_format, sheet.sheet_id)
            cached_archive = args.cache / "archives" / cache_format / f"{sheet.sheet_id}.zip"
            prior_missing = False
            if metadata_path.is_file() and not args.retry_missing:
                try:
                    prior_missing = json.loads(metadata_path.read_text(encoding="utf-8")).get("status") == "not_found"
                except (OSError, json.JSONDecodeError):
                    prior_missing = False
            if not cached_archive.exists() and not prior_missing:
                wait = max(0.0, args.delay - (time.monotonic() - last_request))
                if wait:
                    time.sleep(wait)
                last_request = time.monotonic()

            def download_progress(received: int, total_bytes: int | None) -> None:
                fraction = received / total_bytes if total_bytes else 0.0
                report_progress(sheet_number, 0.05 + 0.62 * min(1.0, fraction), f"{sheet.sheet_id}: downloading")

            archive = download_archive(
                args.cache,
                api_format,
                sheet.sheet_id,
                retry_missing=args.retry_missing,
                progress=download_progress,
                max_archive_bytes=args.max_archive_bytes,
                max_extracted_bytes=args.max_extracted_bytes,
            )
            if archive is None:
                results.append({"sheet_id": sheet.sheet_id, "status": "procedural_fallback", "http_status": 404})
                report_progress(sheet_number + 1, 0.0, f"{sheet.sheet_id}: unavailable; using procedural buildings")
                continue
            report_progress(sheet_number, 0.70, f"{sheet.sheet_id}: extracting")
            extracted = extract_archive(
                archive,
                args.cache / "extracted" / cache_format / sheet.sheet_id,
                max_extracted_bytes=args.max_extracted_bytes,
            )
            report_progress(sheet_number, 0.82, f"{sheet.sheet_id}: converting")
            converted = convert_fbx_tree(
                extracted,
                output_root / "obj" / sheet.sheet_id,
                sheet_id=sheet.sheet_id,
                source_axes=args.source_axes,
                origin=origin,
                assimp_executable=args.assimp,
                download_format=api_format,
            )
            results.append(
                {
                    "sheet_id": sheet.sheet_id,
                    "status": "converted",
                    "objects": [str(path) for path in converted],
                }
            )
            report_progress(sheet_number + 1, 0.0, f"{sheet.sheet_id}: ready")
        print(json.dumps({"status": "complete", "results": results}, indent=2))
        return 0
    if args.command == "convert-archive":
        if not args.archive.is_file():
            raise ImportFailure(f"archive does not exist: {args.archive}")
        sheet_id = args.sheet.upper()
        if not SHEET_ID.fullmatch(sheet_id):
            raise ImportFailure(f"invalid 1:1000 sheet identifier {sheet_id!r}")
        with tempfile.TemporaryDirectory(prefix=f"hk-3d-{sheet_id}-") as temp_name:
            extracted = extract_archive(args.archive, Path(temp_name) / "extracted")
            converted = convert_fbx_tree(
                extracted,
                args.output,
                sheet_id=sheet_id,
                source_axes=args.source_axes,
                origin=tuple(args.origin),
                assimp_executable=args.assimp,
            )
        print(
            json.dumps(
                {
                    "status": "converted",
                    "sheet_id": sheet_id,
                    "objects": [str(path) for path in converted],
                    "output": str(args.output),
                },
                indent=2,
            )
        )
        return 0
    raise ImportFailure(f"unsupported command: {args.command}")


def main(argv: list[str] | None = None) -> int:
    parser = make_parser()
    args = parser.parse_args(argv)
    try:
        return run(args)
    except ImportFailure as exc:
        print(f"hk_3d_import: {exc}", file=sys.stderr)
        progress_file = getattr(args, "progress_file", None)
        if progress_file is not None:
            _write_progress_file(progress_file, f"FEDITOR_HK_ERROR\t{exc}\n")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

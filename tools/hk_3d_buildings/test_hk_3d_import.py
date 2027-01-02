from __future__ import annotations

import io
import json
import subprocess
import tempfile
import threading
import unittest
import zipfile
from contextlib import redirect_stdout
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import hk_3d_import as importer


class ImportTests(unittest.TestCase):
    def test_epsg_transform_for_hong_kong_route_point(self) -> None:
        easting, northing = importer.project_lonlat(114.17, 22.30)
        self.assertGreater(easting, 800_000)
        self.assertLess(easting, 900_000)
        self.assertGreater(northing, 800_000)
        self.assertLess(northing, 900_000)

    def test_sheet_lookup_returns_only_intersecting_bounds(self) -> None:
        index = [
            importer.SheetBounds("11-NW-10B", 835_000, 817_000, 835_500, 817_500),
            importer.SheetBounds("11-NW-10C", 835_500, 817_000, 836_000, 817_500),
        ]
        found = importer.lookup_sheets(index, 835_100, 817_100, 835_400, 817_400)
        self.assertEqual([sheet.sheet_id for sheet in found], ["11-NW-10B"])

    def test_sheet_index_csv_reads_epsg2326_rectangles(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "sheets.csv"
            path.write_text(
                "sheet_id,min_e,min_n,max_e,max_n\n11-NW-10B,835000,817000,835500,817500\n",
                encoding="utf-8",
            )
            self.assertEqual(
                importer.read_sheet_index(path),
                [importer.SheetBounds("11-NW-10B", 835_000, 817_000, 835_500, 817_500)],
            )

    def test_obj_conversion_uses_shared_origin_and_oms_axes(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "source.obj"
            target = root / "converted.obj"
            source.write_text(
                "v 836700 819080 25\nvn 0 1 0\nf 1 1 1\n",
                encoding="utf-8",
            )
            metadata = importer.convert_obj(
                source,
                target,
                source_axes="enu",
                origin=(836_694.0, 819_070.0, 20.0),
            )
            converted = target.read_text(encoding="utf-8").splitlines()
            self.assertIn("v 6.000000000 5.000000000 10.000000000", converted)
            self.assertIn("vn 0.000000000 0.000000000 1.000000000", converted)
            self.assertEqual(metadata["output_axes"], "E,up,N")

    def test_obj_conversion_flips_assimp_negative_north_axis(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "source.obj"
            target = root / "converted.obj"
            source.write_text(
                "v 836760 80 -822530\n"
                "v 836761 80 -822530\n"
                "v 836760 81 -822530\n"
                "vn 0 0 -1\n"
                "f 1/1/1 2/2/1 3/3/1 # triangle\n",
                encoding="utf-8",
            )
            importer.convert_obj(
                source,
                target,
                source_axes="eun-neg-n",
                origin=(836_750.0, 822_200.0, 0.0),
            )
            converted = target.read_text(encoding="utf-8").splitlines()
            self.assertIn("v 10.000000000 80.000000000 330.000000000", converted)
            self.assertIn("vn 0.000000000 0.000000000 1.000000000", converted)
            self.assertIn("f 3/3/1 2/2/1 1/1/1 # triangle", converted)

    def test_obj_conversion_auto_detects_georeferenced_axes(self) -> None:
        samples = {
            "enu": "v 836700 819080 25\n",
            "eun": "v 836700 25 819080\n",
            "eun-neg-n": "v 836700 25 -819080\n",
        }
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for expected, contents in samples.items():
                with self.subTest(source_axes=expected):
                    source = root / f"{expected}.obj"
                    target = root / f"{expected}-converted.obj"
                    source.write_text(contents, encoding="utf-8")
                    metadata = importer.convert_obj(
                        source,
                        target,
                        source_axes="auto",
                        origin=(836_694.0, 819_070.0, 0.0),
                    )
                    self.assertEqual(metadata["source_axes"], expected)

    def test_prepared_sheet_is_reused_when_origin_matches(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            sheet = root / "obj" / "11-NW-10B"
            sheet.mkdir(parents=True)
            (sheet / "building.obj").write_text("v 1 2 3\n", encoding="utf-8")
            (sheet / "feditor_hk_objects.csv").write_text("obj,lat,lon\n", encoding="utf-8")
            (sheet / "feditor_hk_metadata.json").write_text(
                json.dumps(
                    {
                        "sheet_id": "11-NW-10B",
                        "origin": [836_694.05, 819_069.80, 0.0],
                        "objects": [{"obj_path": "building.obj", "output_axes": "E,up,N"}],
                    }
                ),
                encoding="utf-8",
            )
            self.assertTrue(
                importer._converted_sheet_ready(root, "11-NW-10B", (836_750.0, 822_200.0, 0.0))
            )
            self.assertFalse(
                importer._converted_sheet_ready(
                    root,
                    "11-NW-10B",
                    (836_750.0, 822_200.0, 0.0),
                    download_format="FBX",
                )
            )
            self.assertFalse(importer._converted_sheet_ready(root, "11-NW-10B", (836_750.0, 822_200.0, 1.0)))

    def test_fbx_tree_uses_assimp_then_converts_obj_with_shared_origin(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            extracted = root / "extracted"
            model = extracted / "BUILDING" / "sample"
            model.mkdir(parents=True)
            source = model / "sample.fbx"
            source.write_bytes(b"binary FBX placeholder")
            (model / "texture.jpg").write_bytes(b"texture placeholder")
            output = root / "converted"

            def fake_export(command: list[str], **_kwargs: object) -> subprocess.CompletedProcess[str]:
                self.assertEqual(command[1], "export")
                self.assertEqual(command[-1], "-fobj")
                Path(command[3]).write_text(
                    "mtllib sample.mtl\n"
                    "v 836700 819080 25\n"
                    "v 836701 819080 25\n"
                    "v 836700 819081 25\n"
                    "vt 0 0\nvt 1 0\nvt 0 1\n"
                    "vn 0 0 1\n"
                    "usemtl facade\n"
                    "f 1/1/1 2/2/1 3/3/1\n",
                    encoding="utf-8",
                )
                Path(command[3]).with_suffix(".mtl").write_text(
                    "newmtl facade\nKd 1 1 1\nmap_Kd texture.jpg\n",
                    encoding="utf-8",
                )
                return subprocess.CompletedProcess(command, 0, "", "")

            (model / "sample.mtl").write_text(
                "newmtl facade\nKd 1 1 1\nmap_Kd texture.jpg\n",
                encoding="utf-8",
            )
            with patch.object(importer.shutil, "which", return_value="assimp.exe"), patch.object(
                importer.subprocess, "run", side_effect=fake_export
            ) as run:
                converted = importer.convert_fbx_tree(
                    extracted,
                    output,
                    sheet_id="11-NW-10B",
                    source_axes="enu",
                    origin=(836_694.0, 819_070.0, 20.0),
                    download_format="FBX",
                )

            self.assertEqual(len(run.call_args_list), 1)
            self.assertEqual(converted, [output / "BUILDING" / "sample" / "sample.obj"])
            self.assertIn(
                "v 6.000000000 5.000000000 10.000000000",
                converted[0].read_text(encoding="utf-8"),
            )
            self.assertTrue((output / "BUILDING" / "sample" / "texture.jpg").is_file())
            self.assertTrue((output / "BUILDING" / "sample" / "sample.mtl").is_file())
            self.assertIn("vt 0 0", converted[0].read_text(encoding="utf-8"))
            self.assertIn("usemtl facade", converted[0].read_text(encoding="utf-8"))
            self.assertIn(
                "map_Kd texture.jpg",
                (output / "BUILDING" / "sample" / "sample.mtl").read_text(encoding="utf-8"),
            )
            self.assertFalse((output / "BUILDING" / "sample" / "sample.fbx").exists())
            with (output / "feditor_hk_objects.csv").open(encoding="utf-8", newline="") as stream:
                rows = list(importer.csv.DictReader(stream))
            self.assertEqual(rows[0]["obj_path"], "BUILDING/sample/sample.obj")
            self.assertAlmostEqual(float(rows[0]["center_e"]), 836_700.5)
            self.assertAlmostEqual(float(rows[0]["center_n"]), 819_080.5)
            self.assertAlmostEqual(float(rows[0]["min_height"]), 25.0)
            metadata = json.loads((output / "feditor_hk_metadata.json").read_text(encoding="utf-8"))
            self.assertEqual(metadata["vertical_datum"], "Hong Kong Principal Datum (HKPD), metres")
            self.assertEqual(metadata["height_offset"], 0.0)
            self.assertEqual(metadata["download_format"], "FBX")

    def test_fbx_conversion_reports_missing_assimp(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "sample.fbx"
            source.touch()
            with patch.object(importer.shutil, "which", return_value=None):
                with self.assertRaisesRegex(importer.ImportFailure, "Assimp CLI was not found"):
                    importer.export_fbx_to_obj(source, root / "sample.obj")

    def test_404_is_cached_as_procedural_fallback(self) -> None:
        requests: list[str] = []

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                requests.append(self.path)
                self.send_response(404)
                self.end_headers()

            def log_message(self, *_args: object) -> None:
                del _args

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as temp:
                cache = Path(temp)
                base = f"http://127.0.0.1:{server.server_port}"
                self.assertIsNone(
                    importer.download_archive(cache, "FBX0", "11-NW-10B", api_key="test-key", api_base=base)
                )
                self.assertIsNone(
                    importer.download_archive(cache, "FBX0", "11-NW-10B", api_base="http://127.0.0.1:1")
                )
                self.assertIsNone(
                    importer.download_archive(cache, "FBX", "11-NW-10B", api_key="test-key", api_base=base)
                )
                self.assertEqual(len(requests), 2)
                self.assertEqual(requests[0].split("?", 1)[0], "/FBX0/11-NW-10B.zip")
                self.assertEqual(requests[1].split("?", 1)[0], "/FBX/11-NW-10B.zip")
                saved = json.loads(
                    (cache / "metadata" / "fbx0" / "11-NW-10B.json").read_text(encoding="utf-8")
                )
                self.assertEqual(saved["fallback"], "procedural buildings")
                self.assertTrue((cache / "metadata" / "fbx" / "11-NW-10B.json").is_file())
        finally:
            server.shutdown()
            thread.join()
            server.server_close()

    def test_401_fails_with_auth_message(self) -> None:
        class Handler(BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                self.send_response(401)
                self.end_headers()

            def log_message(self, *_args: object) -> None:
                del _args

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as temp:
                with self.assertRaisesRegex(importer.ImportFailure, "HTTP 401"):
                    importer.download_archive(
                        Path(temp),
                        "FBX0",
                        "11-NW-10B",
                        api_key="test-key",
                        api_base=f"http://127.0.0.1:{server.server_port}",
                    )
        finally:
            server.shutdown()
            thread.join()
            server.server_close()

    def test_valid_download_is_reused_offline(self) -> None:
        payload = io.BytesIO()
        with zipfile.ZipFile(payload, "w") as archive:
            archive.writestr("buildings.obj", "v 836700 819080 25\n")
        requests: list[str] = []

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                requests.append(self.path)
                self.send_response(200)
                self.send_header("Content-Length", str(len(payload.getvalue())))
                self.end_headers()
                self.wfile.write(payload.getvalue())

            def log_message(self, *_args: object) -> None:
                del _args

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as temp:
                cache = Path(temp)
                progress: list[tuple[int, int | None]] = []
                archive_path = importer.download_archive(
                    cache,
                    "FBX0",
                    "11-NW-10B",
                    api_key="test-key",
                    api_base=f"http://127.0.0.1:{server.server_port}",
                    progress=lambda received, total: progress.append((received, total)),
                )
                self.assertIsNotNone(archive_path)
                self.assertEqual(progress[-1], (len(payload.getvalue()), len(payload.getvalue())))
                reused = importer.download_archive(
                    cache, "FBX0", "11-NW-10B", api_base="http://127.0.0.1:1"
                )
                self.assertEqual(reused, archive_path)
                self.assertEqual(len(requests), 1)
        finally:
            server.shutdown()
            thread.join()
            server.server_close()

    def test_interrupted_download_resumes_with_http_range(self) -> None:
        payload_stream = io.BytesIO()
        with zipfile.ZipFile(payload_stream, "w", compression=zipfile.ZIP_STORED) as archive:
            archive.writestr("large.bin", b"x" * (4 * importer.DOWNLOAD_CHUNK_BYTES))
        payload = payload_stream.getvalue()
        first_response_bytes = 2 * importer.DOWNLOAD_CHUNK_BYTES
        requested_ranges: list[str | None] = []

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                requested_range = self.headers.get("Range")
                requested_ranges.append(requested_range)
                if requested_range is None:
                    self.send_response(200)
                    self.send_header("Accept-Ranges", "bytes")
                    self.send_header("Content-Length", str(len(payload)))
                    self.end_headers()
                    self.wfile.write(payload[:first_response_bytes])
                    self.wfile.flush()
                    self.close_connection = True
                    return

                offset = int(requested_range.removeprefix("bytes=").removesuffix("-"))
                self.send_response(206)
                self.send_header("Accept-Ranges", "bytes")
                self.send_header("Content-Length", str(len(payload) - offset))
                self.send_header("Content-Range", f"bytes {offset}-{len(payload) - 1}/{len(payload)}")
                self.end_headers()
                self.wfile.write(payload[offset:])

            def log_message(self, *_args: object) -> None:
                del _args

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as temp, patch.object(importer.time, "sleep", return_value=None):
                archive_path = importer.download_archive(
                    Path(temp),
                    "FBX0",
                    "11-NE-10B",
                    api_key="test-key",
                    api_base=f"http://127.0.0.1:{server.server_port}",
                )
                self.assertIsNotNone(archive_path)
                self.assertEqual(archive_path.read_bytes(), payload)
                self.assertEqual(len(requested_ranges), 2)
                self.assertIsNone(requested_ranges[0])
                self.assertIsNotNone(requested_ranges[1])
                self.assertGreater(int(requested_ranges[1].removeprefix("bytes=").removesuffix("-")), 0)
        finally:
            server.shutdown()
            thread.join()
            server.server_close()

    def test_server_error_retries_with_backoff(self) -> None:
        payload_stream = io.BytesIO()
        with zipfile.ZipFile(payload_stream, "w") as archive:
            archive.writestr("buildings.obj", "v 836700 819080 25\n")
        payload = payload_stream.getvalue()
        requests = 0

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                nonlocal requests
                requests += 1
                if requests == 1:
                    self.send_response(503)
                    self.end_headers()
                    return
                self.send_response(200)
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

            def log_message(self, *_args: object) -> None:
                del _args

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as temp, patch.object(importer.time, "sleep", return_value=None):
                result = importer.download_archive(
                    Path(temp),
                    "FBX0",
                    "11-NE-10B",
                    api_key="test-key",
                    api_base=f"http://127.0.0.1:{server.server_port}",
                )
                self.assertIsNotNone(result)
                self.assertEqual(requests, 2)
        finally:
            server.shutdown()
            thread.join()
            server.server_close()

    def test_archive_limit_is_optional_and_can_exceed_two_gigabytes(self) -> None:
        archive_size = 2_000_000_001
        importer._enforce_byte_limit(archive_size, None, "test archive")
        importer._enforce_byte_limit(archive_size, 3_000_000_000, "test archive")
        with patch.dict(importer.os.environ, {"HK_3D_MAX_ARCHIVE_BYTES": "3000000000"}):
            self.assertEqual(importer._resolve_byte_limit(None, "HK_3D_MAX_ARCHIVE_BYTES"), 3_000_000_000)
        with self.assertRaisesRegex(importer.ImportFailure, "configured 2000000000-byte limit"):
            importer._enforce_byte_limit(archive_size, 2_000_000_000, "test archive")

    def test_extract_checks_free_space_before_writing(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            archive_path = root / "sheet.zip"
            with zipfile.ZipFile(archive_path, "w") as archive:
                archive.writestr("building.obj", "v 1 2 3\n")
            destination = root / "extracted"
            with patch.object(
                importer.shutil,
                "disk_usage",
                return_value=SimpleNamespace(free=importer.DISK_SPACE_RESERVE_BYTES - 1),
            ):
                with self.assertRaisesRegex(importer.ImportFailure, "not enough free disk space"):
                    importer.extract_archive(archive_path, destination)
            self.assertFalse(destination.exists())

    def test_prepare_downloads_textured_fbx_and_converts_with_assimp(self) -> None:
        west, south, east, north = 114.17, 22.30, 114.18, 22.31
        min_e, min_n, max_e, max_n = importer.project_bbox(west, south, east, north)
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            cache = root / "cache"
            index_path = root / "sheets.csv"
            progress_path = root / "progress.txt"
            index_path.write_text(
                "sheet_id,min_e,min_n,max_e,max_n\n"
                f"11-NW-10B,{min_e - 100},{min_n - 100},{max_e + 100},{max_n + 100}\n",
                encoding="utf-8",
            )
            archive_path = root / "sample.zip"
            with zipfile.ZipFile(archive_path, "w") as archive:
                archive.writestr("BUILDING/sample.fbx", b"sample FBX")
            args = importer.make_parser().parse_args(
                [
                    "prepare",
                    "--index",
                    str(index_path),
                    "--bbox",
                    str(west),
                    str(south),
                    str(east),
                    str(north),
                    "--origin",
                    "836694",
                    "819070",
                    "0",
                    "--source-axes",
                    "auto",
                    "--delay",
                    "0",
                    "--cache",
                    str(cache),
                    "--progress-file",
                    str(progress_path),
                ]
            )
            output = io.StringIO()
            with patch.object(importer, "download_archive", return_value=archive_path) as download, patch.object(
                importer, "convert_fbx_tree", return_value=[root / "converted.obj"]
            ) as convert, redirect_stdout(output):
                self.assertEqual(importer.run(args), 0)

            self.assertEqual(download.call_args.args[:2], (cache, "FBX"))
            self.assertEqual(convert.call_args.kwargs["sheet_id"], "11-NW-10B")
            self.assertEqual(convert.call_args.kwargs["source_axes"], "auto")
            self.assertEqual(convert.call_args.kwargs["assimp_executable"], "assimp")
            self.assertEqual(convert.call_args.kwargs["download_format"], "FBX")
            self.assertEqual(
                convert.call_args.args[1],
                cache / "converted" / "fbx" / "obj" / "11-NW-10B",
            )
            self.assertIn("[HK 3D] 0.0% - Matching route sheets", output.getvalue())
            self.assertIn("[HK 3D] 100.0% - 11-NW-10B: ready", output.getvalue())
            self.assertEqual(
                progress_path.read_text(encoding="utf-8").splitlines()[-1],
                "FEDITOR_HK_PROGRESS\t1\t1000\t11-NW-10B: ready",
            )

    def test_prepare_failure_is_written_to_progress_file(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            progress_path = root / "progress.txt"
            stderr = io.StringIO()
            with redirect_stdout(io.StringIO()), patch("sys.stderr", stderr):
                result = importer.main(
                    [
                        "prepare",
                        "--index",
                        str(root / "missing-index.csv"),
                        "--bbox",
                        "114.17",
                        "22.30",
                        "114.18",
                        "22.31",
                        "--origin",
                        "836694",
                        "819070",
                        "0",
                        "--source-axes",
                        "auto",
                        "--progress-file",
                        str(progress_path),
                    ]
                )

            self.assertEqual(result, 1)
            self.assertIn("FEDITOR_HK_ERROR\t", progress_path.read_text(encoding="utf-8"))
            self.assertIn("sheet index", stderr.getvalue())

    def test_download_rejects_non_api_format(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaisesRegex(importer.ImportFailure, "FBX0 and FBX"):
                importer.download_archive(Path(temp), "obj", "11-NW-10B")

    def test_extract_rejects_zip_path_traversal(self) -> None:
        payload = io.BytesIO()
        with zipfile.ZipFile(payload, "w") as archive:
            archive.writestr("../outside.txt", "not allowed")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            archive_path = root / "unsafe.zip"
            archive_path.write_bytes(payload.getvalue())
            with self.assertRaisesRegex(importer.ImportFailure, "unsafe archive member"):
                importer.extract_archive(archive_path, root / "extracted")
            self.assertFalse((root / "outside.txt").exists())


if __name__ == "__main__":
    unittest.main()

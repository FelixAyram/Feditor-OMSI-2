"""OMSI F4 spline creator — same layout/tools as the C++ dialog, implemented in Python."""

from __future__ import annotations

import argparse
import copy
import json
import math
import os
import shutil
import sys
from pathlib import Path

os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")
import pygame

from mesh import PREVIEW_LEN, build_meshes
from preview_gl import LunaCam, dbg, try_create
from sli_io import HeightProfile, ProfilePoint, SliPath, SplineDefinition, empty_def, format_sli, load_sli, write_sli

try:
    from PIL import Image
except ImportError:
    Image = None

try:
    import tkinter as tk
    from tkinter import filedialog, simpledialog, messagebox
except ImportError:
    tk = None

SLATE = (30, 41, 59)
SLATE2 = (51, 65, 85)
WHITE = (248, 250, 252)
TXT = (226, 232, 240)
ACCENT = (56, 189, 248)
BTN = (71, 85, 105)
GREEN = (22, 163, 74)
RED = (220, 38, 38)
YELLOW = (202, 138, 4)
SNAP_M = [0.01, 0.05, 0.1, 0.5, 0.0]
SNAP_LABELS = ["0.01 m", "0.05 m", "0.1 m", "0.5 m", "Libre"]
SIDE_FOOTER_H = 176
TIP_DELAY_MS = 300
PATH_TYP_NAMES = {0: "autos", 1: "peatones", 2: "riel (tranvía)", 3: "aire"}
PATH_DIR_NAMES = {0: "un sentido (→ a lo largo)", 1: "un sentido (← contrario)", 2: "ambos sentidos"}
PATH_DIR_SHORT = {0: "→", 1: "←", 2: "↔"}
SETTINGS_PATH = Path(os.environ.get("APPDATA") or Path.home()) / "Feditor" / "spline_creator.json"
DEFAULT_OPTS = {
    "snap_i": 1,
    "copy_tex": True,
    "draw_tex": True,
    "draw_path": True,
    "new_profile_width": 3.0,
    "new_profile_z": 0.1,
    "new_tiling": 0.167,
    "new_path_typ": 0,
    "new_path_width": 3.0,
    "new_path_height": 0.1,
    "new_path_dir": 2,
    "import_place": "original",  # "original" | "derecha"
}


def load_opts() -> dict:
    opts = dict(DEFAULT_OPTS)
    try:
        raw = json.loads(SETTINGS_PATH.read_text(encoding="utf-8"))
        for k, v in raw.items():
            if k in opts and type(v) is type(opts[k]):
                opts[k] = v
            elif k in opts and isinstance(opts[k], float) and isinstance(v, int):
                opts[k] = float(v)
    except (OSError, ValueError):
        pass
    return opts


def save_opts(opts: dict) -> None:
    try:
        SETTINGS_PATH.parent.mkdir(parents=True, exist_ok=True)
        SETTINGS_PATH.write_text(json.dumps(opts, indent=1), encoding="utf-8")
    except OSError:
        pass


def path_label(i: int, p: SliPath) -> str:
    typ = PATH_TYP_NAMES.get(p.typ, f"typ {p.typ}")
    return f"{i+1} · {typ} {PATH_DIR_SHORT.get(p.direction, '?')} · lat {p.lateral:+.2f} · alto {p.height:.2f} · ancho {p.width:.2f}"


def path_tip(i: int, p: SliPath) -> str:
    typ = PATH_TYP_NAMES.get(p.typ, f"typ {p.typ}")
    sec = "  ([path_2])" if p.secondary else ""
    return (
        f"Path {i+1}: {typ}, {PATH_DIR_NAMES.get(p.direction, p.direction)}{sec}\n"
        f"lateral {p.lateral:+.3f} m · alto {p.height:+.3f} m · ancho {p.width:.3f} m\n"
        "Arrastrar: mover · arrastrar un extremo: cambiar el ancho\n"
        "Ctrl+clic: sumar a la selección · doble clic: editar valores"
    )
HIT_PT = 16
HIT_SEG = 14
# (frozen release: tools\spline_creator\spline_creator.exe, the assets sit next to the editor)
ASSETS = (Path(sys.executable) if getattr(sys, "frozen", False) else Path(__file__)).resolve().parents[2] / "assets"
ICON_FILES = {
    "espejar": "spline_icon_espejar.png",
    "flip": "spline_icon_flip.png",
    "delPt": "spline_icon_delete.png",
    "pencil": "spline_pencil_tool.png",
    "marquee": "spline_icon_select.png",
    "drawTex": "spline_icon_texture.png",
    "drawPath": "spline_icon_path.webp",
}


def tk_root():
    if tk is None:
        return None
    r = tk.Tk()
    r.withdraw()
    return r


def dist_sq_seg(px, py, ax, ay, bx, by) -> float:
    abx, aby = bx - ax, by - ay
    apx, apy = px - ax, py - ay
    ab2 = abx * abx + aby * aby
    if ab2 < 1e-6:
        return apx * apx + apy * apy
    t = max(0.0, min(1.0, (apx * abx + apy * aby) / ab2))
    dx, dy = px - (ax + t * abx), py - (ay + t * aby)
    return dx * dx + dy * dy


def guess_omsi_root(from_path: Path | None) -> Path | None:
    if not from_path:
        return None
    p = from_path if from_path.is_dir() else from_path.parent
    for _ in range(16):
        tex = (p / "texture").is_dir() or (p / "Texture").is_dir()
        if tex and (p / "maps").is_dir():
            return p
        if p.name.lower() == "splines":
            return p.parent
        if p.parent == p:
            break
        p = p.parent
    return None


def _try_tex_dir(owner: Path, rel: Path) -> Path | None:
    fname = rel.name
    stem = rel.stem
    alts = [stem + ".dds", fname, stem + ".bmp", stem + ".tga", stem + ".png", stem + ".jpg", stem + ".jpeg"]
    folders = [owner / "texture", owner / "Texture", owner]
    if rel.parent != Path("."):
        folders = [owner / rel.parent / "texture", owner / rel.parent / "Texture", owner / rel.parent] + folders
    seen: set[str] = set()
    for folder in folders:
        for a in alts:
            c = folder / a
            key = str(c).lower()
            if key in seen:
                continue
            seen.add(key)
            if c.is_file():
                return c
    return None


def resolve_tex(d: SplineDefinition, name: str, omsi: Path, sli_hint: Path | None = None) -> Path | None:
    if name in d.tex_sources and d.tex_sources[name].is_file():
        return d.tex_sources[name]
    rel = Path(name.replace("\\", "/"))
    abs_try = Path(name)
    if abs_try.is_absolute() and abs_try.is_file():
        return abs_try
    sli = sli_hint or d.origin_sli or d.sli_path
    owners: list[Path] = []
    if sli:
        owners.append(sli.parent)
    roots: list[Path] = []
    for r in (omsi, guess_omsi_root(sli), guess_omsi_root(omsi)):
        if r and r not in roots:
            roots.append(r)
    for owner in owners:
        hit = _try_tex_dir(owner, rel)
        if hit:
            return hit
    for root in roots:
        hit = _try_tex_dir(root, rel)
        if hit:
            return hit
        hit = _try_tex_dir(root / "Splines", rel)
        if hit:
            return hit
    return None


def copy_file_unlocked(src: Path, dst: Path) -> str | None:
    """Copy texture; skip if same path; never crash on WinError 32."""
    try:
        if dst.exists() and src.resolve() == dst.resolve():
            return None
    except OSError:
        pass
    dst.parent.mkdir(parents=True, exist_ok=True)
    try:
        shutil.copy2(src, dst)
        return None
    except OSError:
        pass
    try:
        dst.write_bytes(src.read_bytes())
        return None
    except OSError as e:
        return f"{src.name}: {e}"


def load_rgba(path: Path, max_edge: int = 1024) -> tuple[int, int, bytes] | None:
    if Image is None:
        return None
    try:
        im = Image.open(path).convert("RGBA")
        im.thumbnail((max_edge, max_edge))
        return im.size[0], im.size[1], im.tobytes()
    except OSError:
        return None


def load_icon_file(cmd: str, size: int) -> pygame.Surface | None:
    name = ICON_FILES.get(cmd)
    if not name:
        return None
    p = ASSETS / name
    if not p.is_file() or Image is None:
        return None
    try:
        im = Image.open(p).convert("RGBA")
        im = im.resize((size - 6, size - 6), Image.Resampling.LANCZOS)
        return pygame.image.frombuffer(im.tobytes(), im.size, "RGBA").convert_alpha()
    except OSError:
        return None


def paint_icon(surf: pygame.Surface, cmd: str) -> None:
    w, h = surf.get_size()
    cx, cy = w // 2, h // 2
    c = (248, 250, 252)
    if cmd == "espejar":
        pygame.draw.polygon(surf, c, [(cx - 10, cy), (cx - 2, cy - 7), (cx - 2, cy + 7)])
        pygame.draw.polygon(surf, c, [(cx + 10, cy), (cx + 2, cy - 7), (cx + 2, cy + 7)])
        pygame.draw.line(surf, c, (cx, cy - 8), (cx, cy + 8), 1)
    elif cmd == "flip":
        pygame.draw.arc(surf, c, pygame.Rect(cx - 8, cy - 8, 16, 16), 0.4, 4.8, 2)
        pygame.draw.polygon(surf, c, [(cx + 8, cy - 8), (cx + 2, cy - 2), (cx + 10, cy)])
    elif cmd == "delPt":
        pygame.draw.line(surf, (248, 113, 113), (cx - 6, cy - 6), (cx + 6, cy + 6), 2)
        pygame.draw.line(surf, (248, 113, 113), (cx + 6, cy - 6), (cx - 6, cy + 6), 2)
    elif cmd == "pencil":
        pygame.draw.polygon(surf, c, [(cx - 7, cy + 7), (cx - 4, cy + 8), (cx + 8, cy - 4), (cx + 5, cy - 7)])
        pygame.draw.rect(surf, (251, 191, 36), (cx - 8, cy + 5, 4, 4))
    elif cmd == "marquee":
        pygame.draw.rect(surf, c, (cx - 8, cy - 8, 16, 16), 1)
        pygame.draw.line(surf, c, (cx - 3, cy + 2), (cx - 3, cy - 4), 2)
        pygame.draw.line(surf, c, (cx - 3, cy + 2), (cx + 3, cy + 2), 2)
    elif cmd == "drawTex":
        pygame.draw.rect(surf, (148, 163, 184), (cx - 8, cy - 8, 8, 8))
        pygame.draw.rect(surf, (71, 85, 105), (cx, cy - 8, 8, 8))
        pygame.draw.rect(surf, (71, 85, 105), (cx - 8, cy, 8, 8))
        pygame.draw.rect(surf, (148, 163, 184), (cx, cy, 8, 8))
    elif cmd == "drawPath":
        pygame.draw.line(surf, (34, 197, 94), (cx - 9, cy + 4), (cx + 9, cy - 4), 3)
        pygame.draw.circle(surf, (34, 197, 94), (cx - 9, cy + 4), 3)
        pygame.draw.circle(surf, (34, 197, 94), (cx + 9, cy - 4), 3)


def default_street() -> SplineDefinition:
    d = SplineDefinition()
    d.height_profiles = [HeightProfile(0.0, 6.0, 0.1, 0.1)]
    d.textures = ["str_asphdrk.bmp"]
    d.texture_alpha = [0]
    d.profiles = [[ProfilePoint(0.0, 0.1, 0.0, 0.167, 0), ProfilePoint(6.0, 0.1, 1.0, 0.167, 0)]]
    d.profile_comments = ["Calzada"]
    d.paths = [SliPath(0, 3.0, 0.1, 3.0, 2)]
    return d


def two_lane_street() -> SplineDefinition:
    """7 m street centred on the spline axis, one car lane per direction (right-hand traffic)."""
    d = SplineDefinition()
    d.height_profiles = [HeightProfile(-3.5, 3.5, 0.1, 0.1)]
    d.textures = ["str_asphdrk.bmp"]
    d.texture_alpha = [0]
    d.profiles = [[ProfilePoint(-3.5, 0.1, 0.0, 0.167, 0), ProfilePoint(3.5, 0.1, 1.0, 0.167, 0)]]
    d.profile_comments = ["Calzada"]
    d.paths = [SliPath(0, 1.75, 0.1, 3.5, 0), SliPath(0, -1.75, 0.1, 3.5, 1)]
    return d


class View2D:
    def __init__(self) -> None:
        self.pan_x = 3.0
        self.pan_z = 0.3
        self.scale = 80.0

    def w2s(self, rect, x, z):
        cx = rect.centerx
        cy = rect.centery
        return int(cx + (x - self.pan_x) * self.scale), int(cy - (z - self.pan_z) * self.scale)

    def s2w(self, rect, sx, sy):
        cx = rect.centerx
        cy = rect.centery
        return (sx - cx) / self.scale + self.pan_x, (cy - sy) / self.scale + self.pan_z


class App:
    def __init__(self, omsi: Path, sli: Path | None, status: Path | None) -> None:
        # only what the tool uses: pygame.init() also starts audio / joystick (~0.9 s)
        pygame.display.init()
        pygame.font.init()
        pygame.display.set_caption("Crear spline (.sli)")
        sw, sh = 1440, 860
        try:
            dw, dh = pygame.display.get_desktop_sizes()[0]
            sw, sh = min(sw, dw - 40), min(sh, dh - 90)
        except (pygame.error, IndexError):
            pass
        self.screen = pygame.display.set_mode((max(1100, sw), max(700, sh)), pygame.RESIZABLE)
        self.clock = pygame.time.Clock()
        self.font = pygame.font.SysFont("Segoe UI", 14)
        self.font_s = pygame.font.SysFont("Segoe UI", 12)
        self.font_b = pygame.font.SysFont("Segoe UI", 12, bold=True)
        self.omsi = omsi
        self.status = status
        self.opts = load_opts()
        self.copy_tex = self.opts["copy_tex"]
        self.d = load_sli(sli) if sli else None
        self.pristine = self.d is None  # untouched default street: a first import replaces it
        if self.d is None:
            self.d = default_street()
            if sli:
                self.d.sli_path = sli
        self.undo: list[SplineDefinition] = []
        self.redo: list[SplineDefinition] = []
        self.side_scroll = 0
        self.side_max_scroll = 0
        self.nudge_active: str | None = None
        self.nudge_next_ms = 0
        self.view = View2D()
        self.cam = LunaCam()
        self.gl = None  # created after the first frame, so the window shows up at once
        self.gl_state = "pending"
        self.texels: dict[str, tuple[int, int, bytes]] = {}
        self.thumbs: dict[str, pygame.Surface] = {}
        self.icons: dict[str, pygame.Surface] = {}
        self.sel_profile = 0
        self.sel_tex = 0
        self.sel_path = 0
        self.sel_pts: list[int] = []
        self.sel_multi: list[tuple[int, int]] = []
        self.sel_profiles: set[int] = set()  # multi-select whole profiles (for shared UV texture)
        self.clipboard_profiles: list = []
        self.paste_place = False  # pasted profiles follow mouse until LMB
        self.paste_anchor_x = 0.0
        self.paste_anchor_z = 0.0
        self.paste_ghost: list = []  # list of strips (ProfilePoint lists) being placed
        self.snap_i = self.opts["snap_i"] if 0 <= self.opts["snap_i"] < len(SNAP_M) else 1
        self.pencil = False
        self.marquee = False
        self.draw_tex = self.opts["draw_tex"]
        self.draw_path = self.opts["draw_path"]
        self.sel_paths: set[int] = set()
        self.path_group: list[tuple[int, float, float]] = []  # (path, lateral0, height0) while moving
        self.path_resize: tuple[int, int] | None = None  # (path, -1 left end / +1 right end)
        self.drag_mouse = False  # grab that ends when the mouse button is released
        self.drag_from = (0, 0)
        self.drag3d = False
        self.drag3d_anchor = (0, 0)
        self.drag3d_inv = (1.0, 0.0, 0.0, 1.0)
        self.pan3d = False
        self.hover_since = 0
        self.hover_key = None
        self.toast_msg = ""
        self.toast_until = 0
        self.show_help = False
        self.handles3d: list[tuple[float, float, str, int, int]] = []  # (sx, sy, kind, a, b) in preview px
        self.grab = False
        self.grab_origin = False
        self.grab_undo = False
        self.modified = False
        self.marquee_additive = False
        self.grab_ax = self.grab_az = 0.0
        self.drag_group: list[tuple[int, int, float, float]] = []
        self.path_place = False
        self.path_drag = False
        self.path_ox = self.path_oz = self.path_wx = self.path_wz = 0.0
        self.panning = False
        self.orbit = False
        self.pencil_drag = False
        self.marquee_drag = False
        self.px0 = self.pz0 = self.px1 = self.pz1 = 0.0
        self.mx0 = self.my0 = self.mx1 = self.my1 = 0
        self.last_mouse = (0, 0)
        self.hover_tip = ""
        self.dirty3d = True
        self._framed = False
        self._mesh_sig = None
        self.preview_surf: pygame.Surface | None = None
        self._tk = None  # Tk is created on the first dialog (~0.7 s at startup otherwise)
        self.buttons: list[tuple[pygame.Rect, str, str, str]] = []
        self._load_icons()
        self.center_view()
        self.reload_tex()
        dbg("open sli", self.d.sli_path)
        dbg("profiles", len(self.d.profiles), "textures", self.d.textures)

    @property
    def tk(self):
        if self._tk is None and tk is not None:
            self._tk = tk_root()
        return self._tk

    def toast(self, msg: str, ms: int = 5000) -> None:
        self.toast_msg = msg
        self.toast_until = pygame.time.get_ticks() + ms

    def save_opts_now(self) -> None:
        self.opts["snap_i"] = self.snap_i
        self.opts["copy_tex"] = bool(self.copy_tex)
        self.opts["draw_tex"] = bool(self.draw_tex)
        self.opts["draw_path"] = bool(self.draw_path)
        save_opts(self.opts)

    def ensure_comments(self) -> None:
        while len(self.d.profile_comments) < len(self.d.profiles):
            self.d.profile_comments.append("")

    def profile_name(self, pi: int) -> str:
        c = self.d.profile_comments[pi] if pi < len(self.d.profile_comments) else ""
        return c or f"Perfil {pi+1}"

    def clear_selection(self) -> None:
        self.sel_pts = []
        self.sel_multi = []
        self.sel_profiles = set()
        self.sel_paths = set()

    def new_path(self, lateral: float | None = None, height: float | None = None) -> SliPath:
        o = self.opts
        return SliPath(
            int(o["new_path_typ"]),
            float(o["new_path_width"]) * 0.5 if lateral is None else lateral,
            float(o["new_path_height"]) if height is None else height,
            float(o["new_path_width"]),
            int(o["new_path_dir"]),
        )

    def _load_icons(self) -> None:
        for cmd in ICON_FILES:
            surf = pygame.Surface((26, 26), pygame.SRCALPHA)
            file_ic = load_icon_file(cmd, 26)
            if file_ic:
                surf.blit(file_ic, file_ic.get_rect(center=(13, 13)))
            else:
                paint_icon(surf, cmd)
            self.icons[cmd] = surf

    def push_undo(self) -> None:
        self.pristine = False
        self.modified = True
        self.undo.append(copy.deepcopy(self.d))
        if len(self.undo) > 40:
            self.undo.pop(0)
        self.redo.clear()

    def do_undo(self) -> None:
        if self.undo:
            self.redo.append(copy.deepcopy(self.d))
            self.d = self.undo.pop()
            self.dirty3d = True

    def do_redo(self) -> None:
        if self.redo:
            self.undo.append(copy.deepcopy(self.d))
            self.d = self.redo.pop()
            self.dirty3d = True

    def snap(self, v: float) -> float:
        step = SNAP_M[self.snap_i]
        if step <= 1e-6:
            return v
        return round(v / step) * step

    def grid_m(self) -> float:
        return SNAP_M[self.snap_i] if SNAP_M[self.snap_i] > 0 else 0.05

    def nudge_step(self) -> float:
        step = SNAP_M[self.snap_i]
        return step if step > 1e-6 else 0.05

    def snap_pencil(self, v: float) -> float:
        step = SNAP_M[self.snap_i]
        if step <= 1e-6:
            step = 0.05
        return round(v / step) * step

    def mirror_targets(self) -> list[int]:
        # Prefer explicit multi-profile selection (side panel Ctrl+click)
        if self.sel_profiles:
            return sorted(pi for pi in self.sel_profiles if 0 <= pi < len(self.d.profiles))
        seen: set[int] = set()
        out: list[int] = []
        for pi, _ in self.sel_multi:
            if pi not in seen:
                seen.add(pi)
                out.append(pi)
        if out:
            return out
        if 0 <= self.sel_profile < len(self.d.profiles):
            return [self.sel_profile]
        return []

    def nudge_selection(self, sx: int, sz: int, new_stroke: bool, mult: float = 1.0) -> None:
        step = self.nudge_step() * mult
        if step <= 1e-6:
            return
        if not self.sel_multi and not self.sel_paths and self.d.profiles:
            self.select_whole_profile(self.sel_profile)
        seeds = list(self.sel_multi)
        paths = [i for i in sorted(self.sel_paths) if 0 <= i < len(self.d.paths)]
        if not seeds and not paths:
            return
        if new_stroke:
            self.push_undo()
        for i in paths:
            p = self.d.paths[i]
            p.lateral = self.snap(p.lateral + sx * step)
            p.height = self.snap(p.height + sz * step)
        moved: set[tuple[int, int]] = set()
        for pi, i in seeds:
            if (pi, i) in moved:
                continue
            moved.add((pi, i))
            if 0 <= pi < len(self.d.profiles) and 0 <= i < len(self.d.profiles[pi]):
                pt = self.d.profiles[pi][i]
                pt.x = self.snap(pt.x + sx * step)
                pt.z = self.snap(pt.z + sz * step)
        self.dirty3d = True

    def nudge_once(self, cmd: str, new_stroke: bool = False) -> None:
        deltas = {"nudgeL": (-1, 0), "nudgeR": (1, 0), "nudgeU": (0, 1), "nudgeD": (0, -1)}
        d = deltas.get(cmd)
        if d:
            self.nudge_selection(d[0], d[1], new_stroke)

    def tick_nudge_hold(self) -> None:
        if not self.nudge_active:
            return
        if not pygame.mouse.get_pressed()[0]:
            self.nudge_active = None
            return
        now = pygame.time.get_ticks()
        if now < self.nudge_next_ms:
            return
        self.nudge_next_ms = now + 70
        self.nudge_once(self.nudge_active, new_stroke=False)

    def reload_tex(self) -> None:
        self.texels.clear()
        self.thumbs.clear()
        for name in self.d.textures:
            p = resolve_tex(self.d, name, self.omsi)
            if not p:
                continue
            t = load_rgba(p)
            if t:
                self.texels[name] = t
                w, h, px = t
                im = pygame.image.frombuffer(px, (w, h), "RGBA")
                self.thumbs[name] = pygame.transform.smoothscale(im, (56, 56))
                dbg("tex ok", name, "->", p, f"{w}x{h}")
            else:
                dbg("tex decode FAIL", name, p)
        for name in self.d.textures:
            if name not in self.texels:
                p = resolve_tex(self.d, name, self.omsi)
                dbg("tex missing", name, "resolved", p)
        self._mesh_sig = None
        self.dirty3d = True

    def layout(self):
        w, h = self.screen.get_size()
        chrome_h = 210
        side = 300
        cw = max(420, int((w - side - 32) * 0.5))
        canv = pygame.Rect(8, 8, cw, h - chrome_h - 16)
        prev = pygame.Rect(cw + 16, 8, max(280, w - cw - 16 - side - 16), h - chrome_h - 16)
        side_r = pygame.Rect(w - side - 8, 8, side, h - 16)
        chrome = pygame.Rect(8, h - chrome_h, w - side - 24, chrome_h - 8)
        return canv, prev, side_r, chrome

    def center_view(self) -> None:
        xs, zs = [], []
        for s in self.d.profiles:
            for p in s:
                xs.append(p.x)
                zs.append(p.z)
        if not xs:
            xs, zs = [0, 6], [0, 0.3]
        self.view.pan_x = (min(xs) + max(xs)) * 0.5
        self.view.pan_z = (min(zs) + max(zs)) * 0.5
        canv, *_ = self.layout()
        ww = max(max(xs) - min(xs), 0.5)
        hh = max(max(zs) - min(zs), 0.5)
        self.view.scale = min((canv.w - 48) / ww, (canv.h - 48) / hh)

    def rebuild_3d(self, prev: pygame.Rect) -> None:
        if not self.gl:
            self.preview_surf = None
            self.dirty3d = False
            return
        self.gl.resize(prev.w, prev.h)
        meshes = build_meshes(self.d)
        # Vertex counts stay the same while dragging; always upload so 2D edits show in 3D.
        self.gl.set_meshes(meshes, self.texels)
        xs, ys, zs = [], [], []
        for m in meshes:
            xs += [v.x for v in m.vertices]
            ys += [v.y for v in m.vertices]
            zs += [v.z for v in m.vertices]
        if xs and not self._framed:
            self.cam.frame_bounds(min(xs), min(ys), min(zs), max(xs), max(ys), max(zs))
            self._framed = True
        rgb = self.gl.render(self.cam)
        surf = pygame.image.frombuffer(rgb, self.gl.size, "RGB").convert()
        self.preview_surf = pygame.transform.flip(surf, False, True)
        self.dirty3d = False

    def add_profile_strip(self, x0, z0, x1, z1) -> None:
        x0, z0 = self.snap_pencil(x0), self.snap_pencil(z0)
        x1, z1 = self.snap_pencil(x1), self.snap_pencil(z1)
        mat = min(self.sel_tex, max(0, len(self.d.textures) - 1)) if self.d.textures else 0
        if x0 > x1:
            x0, x1, z0, z1 = x1, x0, z1, z0
        til = float(self.opts["new_tiling"])
        self.ensure_comments()
        self.d.profiles.append(
            [ProfilePoint(x0, z0, 0.0, til, mat), ProfilePoint(x1, z1, 1.0, til, mat)]
        )
        self.d.profile_comments.append("")
        self.sel_profile = len(self.d.profiles) - 1
        self.select_whole_profile(self.sel_profile)

    def select_whole_profile(self, pi: int, *, additive: bool = False) -> None:
        if not (0 <= pi < len(self.d.profiles)):
            return
        self.sel_profile = pi
        self.sel_pts = list(range(len(self.d.profiles[pi])))
        if additive:
            # Toggle this profile in the multi-set; rebuild sel_multi from all selected profiles
            if pi in self.sel_profiles:
                self.sel_profiles.discard(pi)
            else:
                self.sel_profiles.add(pi)
            if not self.sel_profiles:
                self.sel_profiles.add(pi)
            self.sel_multi = []
            for p in sorted(self.sel_profiles):
                if 0 <= p < len(self.d.profiles):
                    for i in range(len(self.d.profiles[p])):
                        self.sel_multi.append((p, i))
            self.sel_pts = [i for p, i in self.sel_multi if p == self.sel_profile]
        else:
            self.sel_profiles = {pi}
            self.sel_multi = [(pi, i) for i in self.sel_pts]
            self.sel_paths = set()

    def _paste_ghost_at(self, wx: float, wz: float) -> list:
        """Return deep-copied strips translated so centroid sits at (wx, wz)."""
        dx = self.snap(wx) - self.paste_anchor_x
        dz = self.snap(wz) - self.paste_anchor_z
        out = []
        for strip in self.paste_ghost:
            ns = copy.deepcopy(strip)
            for p in ns:
                p.x = self.snap(p.x + dx)
                p.z = self.snap(p.z + dz)
            out.append(ns)
        return out

    def _commit_paste_at(self, wx: float, wz: float) -> None:
        if not self.paste_ghost:
            self.paste_place = False
            return
        self.push_undo()
        placed = self._paste_ghost_at(wx, wz)
        new_idxs: list[int] = []
        for strip in placed:
            self.d.profiles.append(strip)
            self.d.profile_comments.append("")
            new_idxs.append(len(self.d.profiles) - 1)
        self.paste_place = False
        self.paste_ghost = []
        # Keep pasted profiles selected and ready to move with mouse (grab)
        self.sel_profiles = set(new_idxs)
        self.sel_multi = []
        for pi in new_idxs:
            for i in range(len(self.d.profiles[pi])):
                self.sel_multi.append((pi, i))
        self.sel_profile = new_idxs[0]
        self.sel_pts = [i for p, i in self.sel_multi if p == self.sel_profile]
        self.dirty3d = True
        # Auto-start grab so they follow the mouse until click
        self.start_grab()

    def profile_has_tex(self, strip: list) -> bool:
        if not strip:
            return False
        m = strip[0].material_id
        return 0 <= m < len(self.d.textures)

    def profile_geo_label(self, strip: list) -> str:
        if not strip:
            return "vacío"
        xs = [p.x for p in strip]
        zs = [p.z for p in strip]
        w = max(xs) - min(xs)
        return f"X {min(xs):+.2f}..{max(xs):+.2f}  Δ{w:.2f} m  Z {min(zs):+.2f}..{max(zs):+.2f}"

    def espejar(self) -> None:
        targets = self.mirror_targets()
        if not targets:
            return
        self.push_undo()
        created: list[int] = []
        for pi in targets:
            if not (0 <= pi < len(self.d.profiles)):
                continue
            strip = self.d.profiles[pi]
            cmt = self.d.profile_comments[pi] if pi < len(self.d.profile_comments) else ""
            if "(espejo)" in cmt or not strip:
                continue
            avg = sum(p.x for p in strip) / len(strip)
            if avg < -1e-4:
                continue
            mir = [ProfilePoint(-p.x, p.z, p.uv_x, p.y_tiling, p.material_id) for p in strip if abs(p.x) > 1e-4]
            if len(mir) < 2:
                continue
            mir.reverse()
            self.d.profiles.append(mir)
            self.d.profile_comments.append((cmt or f"Perfil {pi+1}") + " (espejo)")
            created.append(len(self.d.profiles) - 1)
        if created:
            orig = list(self.d.paths)
            for p in orig:
                if abs(p.lateral) > 1e-4:
                    self.d.paths.append(SliPath(p.typ, -p.lateral, p.height, p.width, p.direction, p.secondary))
            self.select_whole_profile(created[-1])
            self.dirty3d = True

    def flip(self) -> None:
        self.push_undo()
        s = self.d.profiles[self.sel_profile]
        s.reverse()
        self.dirty3d = True

    def apply_tex(self) -> None:
        if not self.d.textures or not self.d.profiles or self.sel_tex < 0:
            return
        self.push_undo()
        mat = min(self.sel_tex, len(self.d.textures) - 1)
        # Profiles to affect: multi-selection (unique profile indices) or active one.
        targets = self.mirror_targets()
        if not targets:
            targets = [self.sel_profile] if 0 <= self.sel_profile < len(self.d.profiles) else []
        n = len(targets)
        for k, pi in enumerate(targets):
            if not (0 <= pi < len(self.d.profiles)):
                continue
            strip = self.d.profiles[pi]
            if not strip:
                continue
            # Even UV split across selected profiles: [0..1/n], [1/n..2/n], ...
            u_lo = k / n
            u_hi = (k + 1) / n
            for p in strip:
                p.material_id = mat
            # Assign U only at the strip endpoints (OMSI transversal UV)
            strip[0].uv_x = u_lo
            strip[-1].uv_x = u_hi
            # Linear intermediate U if more than 2 points
            if len(strip) > 2:
                for i, p in enumerate(strip):
                    t = i / (len(strip) - 1)
                    p.uv_x = u_lo + (u_hi - u_lo) * t
        self.dirty3d = True

    def del_pt(self) -> None:
        if self.sel_paths and not self.sel_multi:
            self.path_del()
            return
        if not self.d.profiles:
            return
        strip = self.d.profiles[self.sel_profile]
        if strip and len(strip) - len(self.sel_pts) >= 2 and self.sel_pts and len(self.sel_pts) < len(strip):
            self.push_undo()
            for i in sorted(self.sel_pts, reverse=True):
                if 0 <= i < len(strip):
                    strip.pop(i)
            self.sel_pts.clear()
            self.dirty3d = True
        elif len(self.d.profiles) > 1:
            self.push_undo()
            self.d.profiles.pop(self.sel_profile)
            if self.sel_profile < len(self.d.profile_comments):
                self.d.profile_comments.pop(self.sel_profile)
            self.sel_profile = max(0, self.sel_profile - 1)
            self.select_whole_profile(self.sel_profile)
            self.dirty3d = True

    def tex_add(self) -> None:
        if self.tk is None:
            return
        path = filedialog.askopenfilename(
            title="Agregar textura",
            filetypes=[("Texturas", "*.bmp;*.tga;*.png;*.jpg;*.dds"), ("Todos", "*.*")]
        )
        if path:
            self.add_texture_file(Path(path))

    def tex_del(self) -> None:
        if not self.d.textures or self.sel_tex < 0:
            return
        self.push_undo()
        i = min(max(self.sel_tex, 0), len(self.d.textures) - 1)
        for strip in self.d.profiles:
            for p in strip:
                if p.material_id < 0:
                    continue
                if p.material_id > i:
                    p.material_id -= 1
                elif p.material_id == i:
                    p.material_id = -1
        self.d.textures.pop(i)
        if i < len(self.d.texture_alpha):
            self.d.texture_alpha.pop(i)
        self.sel_tex = -1
        self.reload_tex()
        self.dirty3d = True

    def path_add(self) -> None:
        self.push_undo()
        self.d.paths.append(self.new_path())
        self.sel_path = len(self.d.paths) - 1
        self.select_path(self.sel_path)
        self.toast("Path nuevo con los valores por defecto (Opciones). Arrastralo en 2D o 3D para ubicarlo.")

    def select_path(self, i: int, additive: bool = False) -> None:
        if not (0 <= i < len(self.d.paths)):
            return
        self.sel_path = i
        if additive:
            if i in self.sel_paths and len(self.sel_paths) > 1:
                self.sel_paths.discard(i)
            else:
                self.sel_paths.add(i)
        else:
            self.sel_pts = []
            self.sel_multi = []
            self.sel_profiles = set()
            self.sel_paths = {i}

    def path_del(self) -> None:
        if not self.d.paths:
            return
        self.push_undo()
        doomed = sorted((i for i in self.sel_paths if 0 <= i < len(self.d.paths)), reverse=True)
        if not doomed:
            doomed = [min(self.sel_path, len(self.d.paths) - 1)]
        for i in doomed:
            self.d.paths.pop(i)
        self.sel_paths = set()
        self.sel_path = max(0, min(doomed) - 1)
        self.toast(f"Borrado{'s' if len(doomed) > 1 else ''} {len(doomed)} path{'s' if len(doomed) > 1 else ''} (Ctrl+Z deshace)")

    def wrap_add(self) -> None:
        self.push_undo()
        wdt = max(0.05, float(self.opts["new_profile_width"]))
        x0, z0, x1 = 0.0, float(self.opts["new_profile_z"]), wdt
        if self.d.profiles and self.d.profiles[-1]:
            x0 = max(p.x for s in self.d.profiles for p in s)
            z0 = self.d.profiles[-1][-1].z
            x1 = x0 + wdt
        self.add_profile_strip(x0, z0, x1, z0)
        self.dirty3d = True

    def open_sli(self) -> None:
        if self.tk is None:
            return
        init_dir = str(self.d.sli_path.parent) if self.d.sli_path else str(self.omsi / "Splines")
        path = filedialog.askopenfilename(
            title="Abrir spline (.sli) — reemplaza lo que está en el editor",
            filetypes=[("Spline OMSI", "*.sli")],
            initialdir=init_dir,
        )
        if not path:
            return
        self.load_replace(Path(path))

    def load_replace(self, path: Path) -> None:
        loaded = load_sli(path)
        if not loaded:
            self.toast(f"No se pudo leer {path.name}")
            return
        self.push_undo()
        self.d = loaded
        self.ensure_comments()
        self.clear_selection()
        self.sel_profile = self.sel_path = 0
        self.sel_tex = 0
        self._framed = False
        self._mesh_sig = None
        self.reload_tex()
        self.center_view()
        self.modified = False
        self.toast(f"Abierto {path.name}: {len(self.d.profiles)} perfiles, {len(self.d.paths)} paths")

    def import_dialog(self) -> None:
        if self.tk is None:
            return
        init_dir = str(self.d.sli_path.parent) if self.d.sli_path else str(self.omsi / "Splines")
        paths = filedialog.askopenfilenames(
            title="Importar y unir splines (.sli) — podés elegir varias con Ctrl o Shift",
            filetypes=[("Spline OMSI", "*.sli")],
            initialdir=init_dir,
        )
        if paths:
            self.import_sli_files([Path(x) for x in paths])

    def import_sli_files(self, files: list[Path]) -> None:
        """Merge other .sli into this one: profiles, textures (deduplicated) and paths are appended.
        The imported parts stay selected so G / arrows / drag place them."""
        loaded = []
        bad = []
        for f in files:
            src = load_sli(f)
            if src is None:
                bad.append(f.name)
            else:
                loaded.append((f, src))
        if not loaded:
            self.toast("No se pudo leer: " + ", ".join(bad) if bad else "Nada para importar")
            return
        replace = self.pristine
        self.push_undo()
        if replace:
            first = loaded[0][1]
            self.d = SplineDefinition(height_profiles=copy.deepcopy(first.height_profiles))
        self.ensure_comments()
        new_prof: list[int] = []
        new_paths: list[int] = []
        lower = {n.lower(): i for i, n in enumerate(self.d.textures)}
        for f, src in loaded:
            dx = 0.0
            if self.opts["import_place"] == "derecha" and self.d.profiles:
                cur_max = max((pt.x for st in self.d.profiles for pt in st), default=0.0)
                src_min = min((pt.x for st in src.profiles for pt in st), default=0.0)
                dx = cur_max - src_min
            tex_map: dict[int, int] = {}
            for ti, name in enumerate(src.textures):
                key = name.lower()
                if key not in lower:
                    self.d.textures.append(name)
                    self.d.texture_alpha.append(src.texture_alpha[ti] if ti < len(src.texture_alpha) else 0)
                    lower[key] = len(self.d.textures) - 1
                    hit = resolve_tex(src, name, self.omsi, f)
                    if hit:
                        self.d.tex_sources[name] = hit
                tex_map[ti] = lower[key]
            while len(self.d.texture_alpha) < len(self.d.textures):
                self.d.texture_alpha.append(0)
            for k, strip in enumerate(src.profiles):
                ns = copy.deepcopy(strip)
                for pt in ns:
                    pt.x += dx
                    pt.material_id = tex_map.get(pt.material_id, -1) if pt.material_id >= 0 else pt.material_id
                cmt = src.profile_comments[k] if k < len(src.profile_comments) else ""
                self.d.profiles.append(ns)
                self.d.profile_comments.append(f"{f.stem}: {cmt or f'P{k+1}'}")
                new_prof.append(len(self.d.profiles) - 1)
            for sp in src.paths:
                np_ = copy.deepcopy(sp)
                np_.lateral += dx
                self.d.paths.append(np_)
                new_paths.append(len(self.d.paths) - 1)
            if not self.d.height_profiles and src.height_profiles:
                self.d.height_profiles = copy.deepcopy(src.height_profiles)
        if replace and self.d.sli_path is None and len(loaded) == 1:
            self.d.sli_path = loaded[0][0]
            self.d.origin_sli = loaded[0][0]
        self.clear_selection()
        self.sel_profiles = set(new_prof)
        self.sel_multi = [(pi, i) for pi in new_prof for i in range(len(self.d.profiles[pi]))]
        self.sel_paths = set(new_paths)
        if new_prof:
            self.sel_profile = new_prof[0]
            self.sel_pts = list(range(len(self.d.profiles[new_prof[0]])))
        if new_paths:
            self.sel_path = new_paths[0]
        self._framed = False
        self.reload_tex()
        self.center_view()
        names = ", ".join(f.name for f, _ in loaded)
        msg = f"Unido: {names} (+{len(new_prof)} perfiles, +{len(new_paths)} paths). Quedan seleccionados: arrastralos, G o flechas para ubicarlos"
        if bad:
            msg += " | no se pudo leer: " + ", ".join(bad)
        self.toast(msg, 9000)

    def new_dialog(self) -> None:
        if self.tk is None:
            return
        win = tk.Toplevel()
        win.title("Nueva spline")
        win.geometry("420x210")
        tk.Label(win, text="Empezar una spline nueva desde:", font=("Segoe UI", 10, "bold")).pack(anchor="w", padx=12, pady=(12, 6))
        choice = {"v": None}

        def pick(v):
            choice["v"] = v
            win.destroy()

        for lab, v in (
            ("Calle 2 carriles (7 m, un path por sentido)", "two"),
            ("Calle simple (6 m, como al abrir el editor)", "street"),
            ("Vacía (sin perfiles ni paths)", "empty"),
        ):
            tk.Button(win, text=lab, anchor="w", command=lambda v=v: pick(v)).pack(fill="x", padx=12, pady=3)
        tk.Button(win, text="Cancelar", command=win.destroy).pack(anchor="e", padx=12, pady=8)
        win.grab_set()
        win.wait_window()
        v = choice["v"]
        if not v:
            return
        self.push_undo()
        if v == "two":
            self.d = two_lane_street()
        elif v == "street":
            self.d = default_street()
        else:
            self.d = SplineDefinition(height_profiles=[HeightProfile(0.0, 6.0, 0.1, 0.1)])
        self.pristine = v != "empty"
        self.clear_selection()
        self.sel_profile = self.sel_path = self.sel_tex = 0
        self._framed = False
        self.reload_tex()
        self.center_view()
        self.toast("Spline nueva. Importar .sli suma otras splines a esta.")

    def options_dialog(self) -> None:
        if self.tk is None:
            return
        o = self.opts
        win = tk.Toplevel()
        win.title("Opciones por defecto del creador de splines")
        win.geometry("580x690")
        frm = tk.Frame(win, padx=12, pady=8)
        frm.pack(fill="both", expand=True)
        tk.Label(frm, text="Se guardan para la próxima vez.", fg="#475569").pack(anchor="w")
        vars_: dict = {}

        def num(key, title, hint):
            tk.Label(frm, text=title, font=("Segoe UI", 9, "bold")).pack(anchor="w", pady=(6, 0))
            row = tk.Frame(frm)
            row.pack(fill="x")
            v = tk.DoubleVar(value=o[key])
            vars_[key] = v
            tk.Entry(row, textvariable=v, width=10).pack(side="left")
            tk.Label(row, text=hint, fg="#475569", wraplength=420, justify="left").pack(side="left", padx=8)

        def menu(key, title, options):
            tk.Label(frm, text=title, font=("Segoe UI", 9, "bold")).pack(anchor="w", pady=(6, 0))
            v = tk.StringVar(value=options.get(o[key], str(o[key])))
            vars_[key] = (v, {lab: k for k, lab in options.items()})
            tk.OptionMenu(frm, v, *options.values()).pack(anchor="w")

        num("new_profile_width", "Ancho de un perfil nuevo (m)", "Botón Agregar del panel de perfiles.")
        num("new_profile_z", "Altura Z de un perfil nuevo (m)", "0.1 = altura típica de calzada.")
        num("new_tiling", "Repetición V nueva (1/m)", "0.167 ≈ la textura se repite cada 6 m.")
        menu("new_path_typ", "Tipo de un path nuevo", PATH_TYP_NAMES)
        menu("new_path_dir", "Sentido de un path nuevo", PATH_DIR_NAMES)
        num("new_path_width", "Ancho de un path nuevo (m)", "")
        num("new_path_height", "Altura de un path nuevo (m)", "")
        menu("import_place", "Al importar otra spline", {"original": "dejarla en su posición original", "derecha": "ponerla a la derecha de lo que ya hay"})
        snap_v = tk.StringVar(value=SNAP_LABELS[self.snap_i])
        tk.Label(frm, text="Snap al abrir", font=("Segoe UI", 9, "bold")).pack(anchor="w", pady=(6, 0))
        tk.OptionMenu(frm, snap_v, *SNAP_LABELS).pack(anchor="w")

        def ok():
            for key, v in vars_.items():
                try:
                    if isinstance(v, tuple):
                        o[key] = v[1].get(v[0].get(), o[key])
                    else:
                        o[key] = float(v.get())
                except (tk.TclError, ValueError):
                    pass
            self.snap_i = SNAP_LABELS.index(snap_v.get())
            self.save_opts_now()
            win.destroy()
            self.toast("Opciones guardadas")

        def reset():
            self.opts.clear()
            self.opts.update(DEFAULT_OPTS)
            self.snap_i = DEFAULT_OPTS["snap_i"]
            self.copy_tex = DEFAULT_OPTS["copy_tex"]
            self.draw_tex = DEFAULT_OPTS["draw_tex"]
            self.draw_path = DEFAULT_OPTS["draw_path"]
            self.save_opts_now()
            win.destroy()
            self.toast("Opciones restauradas a las de fábrica")

        row = tk.Frame(win, padx=12, pady=8)
        row.pack(fill="x", side="bottom")
        tk.Button(row, text="Guardar", width=12, command=ok).pack(side="left")
        tk.Button(row, text="Restaurar de fábrica", command=reset).pack(side="left", padx=8)
        tk.Button(row, text="Cancelar", command=win.destroy).pack(side="right")
        win.grab_set()
        win.wait_window()

    def move_dialog(self) -> None:
        """Exact move of the selection (nodes and paths) in metres."""
        if self.tk is None:
            return
        if not self.sel_multi and not self.sel_paths:
            self.select_whole_profile(self.sel_profile)
        win = tk.Toplevel()
        win.title("Desplazar selección")
        win.geometry("360x170")
        dx, dz = tk.DoubleVar(value=0.0), tk.DoubleVar(value=0.0)
        n_nodes = len(self.sel_multi)
        n_paths = len(self.sel_paths)
        tk.Label(win, text=f"Mover {n_nodes} nodos y {n_paths} paths exactamente:").pack(anchor="w", padx=12, pady=(10, 4))
        for lab, v in (("X lateral (m, + = derecha)", dx), ("Z altura (m, + = arriba)", dz)):
            r = tk.Frame(win)
            r.pack(fill="x", padx=12)
            tk.Label(r, text=lab, width=24, anchor="w").pack(side="left")
            tk.Entry(r, textvariable=v, width=10).pack(side="left")
        res = {"ok": False}

        def ok():
            res["ok"] = True
            win.destroy()

        tk.Button(win, text="Mover", width=10, command=ok).pack(side="left", padx=12, pady=10)
        tk.Button(win, text="Cancelar", command=win.destroy).pack(side="right", padx=12)
        win.grab_set()
        win.wait_window()
        if not res["ok"]:
            return
        try:
            mx, mz = float(dx.get()), float(dz.get())
        except (tk.TclError, ValueError):
            return
        self.push_undo()
        self.start_grab(silent=True)
        self.apply_move(mx, mz, snap=False)
        self.grab = False
        self.toast(f"Desplazado X {mx:+.3f} m, Z {mz:+.3f} m")

    def paste_texture(self) -> None:
        """Texture path from the clipboard (copied in the Explorer as text); else the file picker."""
        clip = ""
        if self.tk is not None:
            try:
                clip = self.tk.clipboard_get().strip().strip('"')
            except Exception:
                clip = ""
        p = Path(clip) if clip else None
        if p and p.is_file() and p.suffix.lower() in (".bmp", ".tga", ".png", ".jpg", ".jpeg", ".dds"):
            self.add_texture_file(p)
        else:
            self.toast("El portapapeles no tiene la ruta de una textura: elegí el archivo")
            self.tex_add()

    def add_texture_file(self, p: Path) -> None:
        name = p.name
        self.push_undo()
        if name not in self.d.textures:
            self.d.textures.append(name)
            self.d.texture_alpha.append(0)
        self.d.tex_sources[name] = p
        self.sel_tex = self.d.textures.index(name)
        self.reload_tex()
        self.apply_tex()
        self.toast(f"Textura {name} agregada y aplicada al perfil seleccionado")

    def save_sli(self) -> None:
        if self.tk is None:
            return
        initial = self.d.sli_path
        init_dir = str(initial.parent) if initial else str(self.omsi / "Splines")
        init_name = initial.name if initial else "nueva.sli"
        picked = filedialog.asksaveasfilename(
            title="Guardar spline (.sli) y texturas",
            defaultextension=".sli",
            filetypes=[("Spline OMSI", "*.sli"), ("Todos", "*.*")],
            initialdir=init_dir,
            initialfile=init_name,
        )
        if not picked:
            return
        path = Path(picked)
        if path.suffix.lower() != ".sli":
            path = path.with_suffix(".sli")
        warns: list[str] = []
        tex_from = self.d.origin_sli or self.d.sli_path
        try:
            write_sli(self.d, path)
            if self.d.origin_sli is None:
                self.d.origin_sli = tex_from
            if self.copy_tex:
                dests = [path.parent / "texture", path.parent]
                for name in self.d.textures:
                    src = resolve_tex(self.d, name, self.omsi, tex_from)
                    if not src:
                        warns.append(f"no se encontró {name}")
                        continue
                    err = copy_file_unlocked(src, dests[0] / src.name)
                    if err:
                        err2 = copy_file_unlocked(src, dests[1] / src.name)
                        if err2:
                            warns.append(err)
            if self.status:
                self.status.write_text(str(path.resolve()), encoding="utf-8")
            self.d.sli_path = path
            self.modified = False
        except OSError as e:
            messagebox.showerror("guardar .sli", str(e))
            return
        if warns:
            messagebox.showwarning(
                "Guardar .sli",
                f"Guardado en {path}\n\nTexturas (archivo en uso o no copiado):\n" + "\n".join(warns[:12]),
            )
        else:
            self.toast(f"Guardado: {path}")

    def wrap_dialog(self) -> None:
        if self.tk is None or not self.d.profiles:
            return
        strip = self.d.profiles[self.sel_profile]
        if len(strip) < 2:
            return
        win = tk.Toplevel()
        win.title(f"Editar textura del perfil — {self.profile_name(self.sel_profile)}")
        win.geometry("1280x820")
        win.minsize(960, 560)
        left_wrap = tk.Frame(win, width=460)
        left_wrap.pack(side="left", fill="y")
        left_wrap.pack_propagate(False)
        btns = tk.Frame(left_wrap, padx=8, pady=8)
        btns.pack(side="bottom", fill="x")
        sb = tk.Scrollbar(left_wrap, orient="vertical")
        canvas_l = tk.Canvas(left_wrap, highlightthickness=0, yscrollcommand=sb.set)
        sb.config(command=canvas_l.yview)
        sb.pack(side="right", fill="y")
        canvas_l.pack(side="left", fill="both", expand=True)
        left = tk.Frame(canvas_l, padx=10, pady=6)
        left_id = canvas_l.create_window((0, 0), window=left, anchor="nw")

        def _sync_scroll(_=None):
            canvas_l.configure(scrollregion=canvas_l.bbox("all"))
            canvas_l.itemconfigure(left_id, width=max(canvas_l.winfo_width(), 400))

        left.bind("<Configure>", _sync_scroll)
        canvas_l.bind("<Configure>", lambda e: canvas_l.itemconfigure(left_id, width=e.width))

        def _wheel(e):
            canvas_l.yview_scroll(int(-e.delta / 120), "units")

        canvas_l.bind("<Enter>", lambda _e: canvas_l.bind_all("<MouseWheel>", _wheel))
        canvas_l.bind("<Leave>", lambda _e: canvas_l.unbind_all("<MouseWheel>"))
        # left form continues below
        name = tk.StringVar(value=(self.d.profile_comments[self.sel_profile] if self.sel_profile < len(self.d.profile_comments) else f"Perfil {self.sel_profile+1}"))
        tex_i = tk.IntVar(value=strip[0].material_id)
        u0 = tk.DoubleVar(value=strip[0].uv_x)
        u1 = tk.DoubleVar(value=strip[-1].uv_x)
        x0 = tk.DoubleVar(value=strip[0].x)
        z0 = tk.DoubleVar(value=strip[0].z)
        x1 = tk.DoubleVar(value=strip[-1].x)
        z1 = tk.DoubleVar(value=strip[-1].z)
        til = tk.DoubleVar(value=strip[0].y_tiling)
        alpha = tk.IntVar(value=self.d.texture_alpha[strip[0].material_id] if strip[0].material_id < len(self.d.texture_alpha) else 0)
        tk.Label(left, text="Textura del perfil", font=("Segoe UI", 9, "bold")).pack(anchor="w")
        tk.Label(
            left,
            text="Elegí la textura. A la derecha se ve la imagen: las líneas Inicio y Fin marcan qué franja (U) se usa.",
            wraplength=400,
            fg="#475569",
            justify="left",
        ).pack(anchor="w")
        lb = tk.Listbox(left, height=6, width=48)
        for t in self.d.textures:
            lb.insert("end", t)
        if self.d.textures:
            lb.selection_set(min(max(tex_i.get(), 0), len(self.d.textures) - 1))
        lb.pack(anchor="w", pady=(2, 8))

        def field(title, var, hint, width=14):
            tk.Label(left, text=title, font=("Segoe UI", 9, "bold")).pack(anchor="w")
            row = tk.Frame(left)
            row.pack(fill="x", pady=(0, 2))
            tk.Entry(row, textvariable=var, width=width).pack(side="left")
            tk.Label(row, text=hint, fg="#475569", wraplength=280, justify="left").pack(side="left", padx=8)

        field("Nombre", name, "Para reconocerlo en la lista.", 24)
        tk.Label(left, text="--- Franja de la textura (U, a lo ancho) ---", font=("Segoe UI", 9, "bold")).pack(anchor="w", pady=(6, 0))
        field("U inicio", u0, "UV horizontal al inicio del perfil. 0 = borde izq. de la textura, 1 = borde der.")
        field("U fin", u1, "UV al final del perfil. Calle entera suele ser 0→1; un cordón puede ser 0.8→1.")
        pick = [0]
        img_meta = {"ox": 0, "oy": 0, "dw": 1, "dh": 1}
        pick_hint = tk.StringVar(value="Tocá Elegir inicio / Elegir fin y después hacé clic en la imagen.")
        pick_row = tk.Frame(left)
        pick_row.pack(fill="x", pady=6)

        def set_pick(n: int):
            pick[0] = n
            if n == 1:
                pick_hint.set("Clic en la imagen: INICIO (U inicio). Esc cancela.")
            elif n == 2:
                pick_hint.set("Clic en la imagen: FIN (U fin). Esc cancela.")
            else:
                pick_hint.set("Tocá Elegir inicio / Elegir fin y después hacé clic en la imagen.")
            redraw_uv()

        tk.Button(pick_row, text="Elegir inicio", command=lambda: set_pick(1)).pack(
            side="left", fill="x", expand=True, padx=(0, 4)
        )
        tk.Button(pick_row, text="Elegir fin", command=lambda: set_pick(2)).pack(side="left", fill="x", expand=True)
        tk.Label(left, textvariable=pick_hint, fg="#0369a1", wraplength=400, justify="left").pack(anchor="w")
        tk.Label(left, text="--- Posición (metros, en el corte) ---", font=("Segoe UI", 9, "bold")).pack(anchor="w", pady=(6, 0))
        field("Inicio X (m)", x0, "Lateral del primer nodo. 0 = eje de la spline; +X a la derecha.")
        field("Inicio Z (m)", z0, "Altura del primer nodo sobre el terreno / eje.")
        field("Fin X (m)", x1, "Lateral del último nodo (ancho del strip = |X1−X0|).")
        field("Fin Z (m)", z1, "Altura del último nodo. Distinto de Z0 = rampa/cordón.")
        field(
            "Repetición a lo largo (1/m)",
            til,
            "Repetición de la textura a lo largo (eje Y de OMSI). 0.167 ≈ 6 m por tile; 1 = 1 m por repetición.",
        )
        tk.Label(left, text="Transparencia [matl_alpha]", font=("Segoe UI", 9, "bold")).pack(anchor="w")
        tk.Label(
            left,
            text="0 opaco · 1 alpha-test (rejas) · 2 blend (vidrio). Tag del material en el .sli.",
            fg="#475569",
            wraplength=400,
            justify="left",
        ).pack(anchor="w")
        tk.Entry(left, textvariable=alpha, width=8).pack(anchor="w")
        lb.configure(height=4)
        tex_cv = tk.Canvas(win, bg="#1e293b", highlightthickness=0, cursor="crosshair")
        tex_cv.pack(side="right", fill="both", expand=True)

        def redraw_uv():
            tex_cv.delete("uv")
            dw = max(img_meta["dw"], 1)
            ox, oy, dh = img_meta["ox"], img_meta["oy"], img_meta["dh"]
            for u, which in ((u0.get(), 1), (u1.get(), 2)):
                try:
                    uu = float(u)
                except (tk.TclError, TypeError, ValueError):
                    uu = 0.0
                x = ox + max(0.0, min(1.0, uu)) * dw
                col = "#38bdf8" if pick[0] == which else "#f8fafc"
                tex_cv.create_line(x, oy, x, oy + dh, fill=col, width=3, tags="uv")
                tex_cv.create_text(
                    x + 4,
                    oy + (10 if which == 1 else 30),
                    text=("Inicio" if which == 1 else "Fin"),
                    fill=col,
                    anchor="nw",
                    tags="uv",
                    font=("Segoe UI", 9, "bold"),
                )

        def show_tex(*_):
            sel = lb.curselection()
            tex_cv.delete("all")
            if not sel or Image is None:
                tex_cv.create_text(16, 16, text="(sin textura)", fill="#94a3b8", anchor="nw")
                return
            nm = self.d.textures[int(sel[0])]
            p = resolve_tex(self.d, nm, self.omsi)
            if not p:
                tex_cv.create_text(16, 16, text=f"no: {nm}", fill="#f87171", anchor="nw")
                return
            im = Image.open(p).convert("RGBA")
            cw = max(tex_cv.winfo_width(), 200)
            ch = max(tex_cv.winfo_height(), 200)
            im.thumbnail((max(cw - 24, 64), max(ch - 24, 64)))
            from PIL import ImageTk

            ph = ImageTk.PhotoImage(im)
            tex_cv.image = ph
            ox = (cw - ph.width()) // 2
            oy = (ch - ph.height()) // 2
            img_meta.update(ox=ox, oy=oy, dw=ph.width(), dh=ph.height())
            tex_cv.create_image(ox, oy, image=ph, anchor="nw")
            redraw_uv()

        def on_tex_click(e):
            if pick[0] == 0:
                return
            dw = max(img_meta["dw"], 1)
            u = max(0.0, min(1.0, (e.x - img_meta["ox"]) / dw))
            if pick[0] == 1:
                u0.set(round(u, 4))
            else:
                u1.set(round(u, 4))
            redraw_uv()

        tex_cv.bind("<Button-1>", on_tex_click)
        tex_cv.bind("<Configure>", lambda _e: show_tex())
        lb.bind("<<ListboxSelect>>", show_tex)
        for v in (u0, u1):
            v.trace_add("write", lambda *_: redraw_uv())
        win.after(80, show_tex)

        def ok():
            self.push_undo()
            sel = lb.curselection()
            mat = int(sel[0]) if sel else 0
            a, b = strip[0], strip[-1]
            a.x, a.z, a.uv_x, a.y_tiling, a.material_id = x0.get(), z0.get(), u0.get(), til.get(), mat
            b.x, b.z, b.uv_x, b.y_tiling, b.material_id = x1.get(), z1.get(), u1.get(), til.get(), mat
            for p in strip:
                p.material_id = mat
                p.y_tiling = til.get()
            if self.sel_profile < len(self.d.profile_comments):
                self.d.profile_comments[self.sel_profile] = name.get()
            while len(self.d.texture_alpha) < len(self.d.textures):
                self.d.texture_alpha.append(0)
            if 0 <= mat < len(self.d.texture_alpha):
                self.d.texture_alpha[mat] = max(0, min(2, int(alpha.get())))
            self.dirty3d = True
            canvas_l.unbind_all("<MouseWheel>")
            win.destroy()

        def flip_uv():
            uu, vv = u0.get(), u1.get()
            u0.set(vv)
            u1.set(uu)
            xx, yy = x0.get(), x1.get()
            x0.set(-yy)
            x1.set(-xx)

        def cancel():
            canvas_l.unbind_all("<MouseWheel>")
            win.destroy()

        def on_esc(_e):
            if pick[0]:
                set_pick(0)
                return "break"
            cancel()

        win.bind("<Escape>", on_esc)
        win.protocol("WM_DELETE_WINDOW", cancel)
        tk.Button(btns, text="Espejar (invierte U y X)", command=flip_uv).pack(fill="x", pady=2)
        tk.Button(btns, text="Aceptar", command=ok).pack(fill="x", pady=2)
        tk.Button(btns, text="Cancelar", command=cancel).pack(fill="x")
        win.wait_window()

    def path_dialog(self) -> None:
        if self.tk is None:
            return
        if not self.d.paths:
            self.path_add()
        idx = min(self.sel_path, len(self.d.paths) - 1)
        p = self.d.paths[idx]
        win = tk.Toplevel()
        win.title(f"Editar path {idx+1}")
        win.geometry("560x440")
        frm = tk.Frame(win, padx=12, pady=10)
        frm.pack(fill="both", expand=True)
        tk.Label(
            frm,
            text="El path es el carril por donde circulan los autos / peatones / tranvías de la IA y el jugador.\n"
            "En la vista 2D es la línea verde: arrastrala para moverla, y sus extremos para cambiar el ancho.",
            justify="left", fg="#334155", wraplength=520,
        ).pack(anchor="w", pady=(0, 8))
        typ_names = dict(PATH_TYP_NAMES)
        if p.typ not in typ_names:
            typ_names[p.typ] = f"typ {p.typ}"
        dir_names = dict(PATH_DIR_NAMES)
        if p.direction not in dir_names:
            dir_names[p.direction] = f"dir {p.direction}"
        typ = tk.StringVar(value=typ_names[p.typ])
        direc = tk.StringVar(value=dir_names[p.direction])
        lat = tk.DoubleVar(value=p.lateral)
        ht = tk.DoubleVar(value=p.height)
        w = tk.DoubleVar(value=p.width)
        sec = tk.BooleanVar(value=p.secondary)

        def row(title, widget_fn, hint):
            tk.Label(frm, text=title, font=("Segoe UI", 9, "bold")).pack(anchor="w")
            r = tk.Frame(frm)
            r.pack(fill="x", pady=(0, 6))
            widget_fn(r).pack(side="left")
            tk.Label(r, text=hint, fg="#475569", wraplength=340, justify="left").pack(side="left", padx=8)

        row("Tipo", lambda r: tk.OptionMenu(r, typ, *typ_names.values()), "Quién usa el carril.")
        row("Sentido", lambda r: tk.OptionMenu(r, direc, *dir_names.values()),
            "→ = en el sentido en que se dibuja la spline, ← = al revés. Calles de doble mano: un path por sentido.")
        row("Lateral (m)", lambda r: tk.Entry(r, textvariable=lat, width=10),
            "Centro del carril respecto del eje de la spline (+ = derecha).")
        row("Alto (m)", lambda r: tk.Entry(r, textvariable=ht, width=10), "Altura sobre el eje; suele coincidir con la calzada (0.10).")
        row("Ancho (m)", lambda r: tk.Entry(r, textvariable=w, width=10), "Ancho del carril.")
        tk.Checkbutton(frm, text="Guardar como [path_2] (formato alternativo de OMSI; dejalo como venía)", variable=sec).pack(anchor="w", pady=4)

        def ok():
            try:
                vals = (float(lat.get()), float(ht.get()), max(0.01, float(w.get())))
            except (tk.TclError, ValueError):
                messagebox.showerror("Editar path", "Lateral, alto y ancho tienen que ser números (con punto decimal).", parent=win)
                return
            self.push_undo()
            p.typ = {v: k for k, v in typ_names.items()}[typ.get()]
            p.direction = {v: k for k, v in dir_names.items()}[direc.get()]
            p.lateral, p.height, p.width = vals
            p.secondary = sec.get()
            self.dirty3d = True
            win.destroy()

        bar = tk.Frame(win, padx=12, pady=8)
        bar.pack(fill="x", side="bottom")
        tk.Button(bar, text="Aceptar", width=12, command=ok).pack(side="left")
        tk.Button(bar, text="Cancelar", command=win.destroy).pack(side="right")
        win.bind("<Return>", lambda _e: ok())
        win.bind("<Escape>", lambda _e: win.destroy())
        win.grab_set()
        win.wait_window()

    def rename_profile(self) -> None:
        if self.tk is None or not self.d.profiles:
            return
        cur = self.d.profile_comments[self.sel_profile] if self.sel_profile < len(self.d.profile_comments) else ""
        n = simpledialog.askstring("Renombrar", "Nombre del perfil", initialvalue=cur)
        if n is not None:
            while len(self.d.profile_comments) <= self.sel_profile:
                self.d.profile_comments.append("")
            self.d.profile_comments[self.sel_profile] = n

    def start_grab(self, silent: bool = False) -> None:
        """Move the selected nodes (and nodes sitting on them) plus the selected paths."""
        if not self.sel_pts and not self.sel_multi and not self.sel_paths and self.d.profiles:
            self.select_whole_profile(self.sel_profile)
        self.drag_group.clear()
        self.path_group = [
            (i, self.d.paths[i].lateral, self.d.paths[i].height) for i in sorted(self.sel_paths) if 0 <= i < len(self.d.paths)
        ]
        seeds = list(self.sel_multi) if self.sel_multi else (
            [(self.sel_profile, i) for i in self.sel_pts] if not self.sel_paths else []
        )
        seen = set()
        for pi, i in seeds:
            if not (0 <= pi < len(self.d.profiles)):
                continue
            strip = self.d.profiles[pi]
            if not (0 <= i < len(strip)):
                continue
            px, pz = strip[i].x, strip[i].z
            for pj, st in enumerate(self.d.profiles):
                for k, pt in enumerate(st):
                    if abs(pt.x - px) < 1e-3 and abs(pt.z - pz) < 1e-3:
                        key = (pj, k)
                        if key not in seen:
                            seen.add(key)
                            self.drag_group.append((pj, k, pt.x, pt.z))
        if not self.drag_group and not self.path_group:
            return
        self.grab = True
        self.grab_origin = False
        self.grab_ax = self.grab_az = 0.0
        if not silent and not self.drag_mouse:
            self.toast("Moviendo: mové el mouse · clic confirma · Esc cancela", 4000)

    def apply_move(self, dxw: float, dzw: float, snap: bool = True) -> None:
        f = self.snap if snap else (lambda v: v)
        for pi, i, x0, z0 in self.drag_group:
            if 0 <= pi < len(self.d.profiles) and 0 <= i < len(self.d.profiles[pi]):
                self.d.profiles[pi][i].x = f(x0 + dxw)
                self.d.profiles[pi][i].z = f(z0 + dzw)
        for i, l0, h0 in self.path_group:
            if 0 <= i < len(self.d.paths):
                self.d.paths[i].lateral = f(l0 + dxw)
                self.d.paths[i].height = f(h0 + dzw)
        self.dirty3d = True

    def select_all(self) -> None:
        self.sel_profiles = set(range(len(self.d.profiles)))
        self.sel_multi = [(pi, i) for pi in sorted(self.sel_profiles) for i in range(len(self.d.profiles[pi]))]
        self.sel_paths = set(range(len(self.d.paths)))
        if self.d.profiles:
            self.sel_profile = min(self.sel_profile, len(self.d.profiles) - 1)
            self.sel_pts = list(range(len(self.d.profiles[self.sel_profile])))
        self.toast("Todo seleccionado (perfiles y paths): arrastrá, G, flechas o Desplazar… para moverlo")

    def cmd(self, c: str) -> None:
        if c == "espejar":
            self.espejar()
        elif c == "flip":
            self.flip()
        elif c == "delPt":
            self.del_pt()
        elif c == "pencil":
            self.pencil = not self.pencil
            if self.pencil:
                self.marquee = False
                self.path_place = False
        elif c == "marquee":
            self.marquee = not self.marquee
            if self.marquee:
                self.pencil = False
                self.path_place = False
        elif c == "drawTex":
            self.draw_tex = not self.draw_tex
        elif c == "drawPath":
            self.draw_path = not self.draw_path
        elif c == "centerView":
            self.center_view()
        elif c == "snap":
            self.snap_i = (self.snap_i + 1) % len(SNAP_M)
        elif c == "wrapDel":
            self.del_pt()
        elif c == "wrapEdit":
            self.rename_profile()
        elif c == "wrapClone":
            self.espejar()
        elif c in ("nudgeL", "nudgeR", "nudgeU", "nudgeD"):
            self.nudge_once(c, new_stroke=True)
        elif c == "wrapAdd":
            self.wrap_add()
        elif c == "wrapOpen":
            self.wrap_dialog()
        elif c == "selProfAll":
            if len(self.sel_profiles) == len(self.d.profiles) and self.d.profiles:
                # Toggle off → keep only active
                self.select_whole_profile(self.sel_profile, additive=False)
            else:
                self.sel_profiles = set(range(len(self.d.profiles)))
                self.sel_multi = []
                for p in sorted(self.sel_profiles):
                    for i in range(len(self.d.profiles[p])):
                        self.sel_multi.append((p, i))
                if self.d.profiles:
                    self.sel_profile = 0
                    self.sel_pts = list(range(len(self.d.profiles[0])))
        elif c == "applyTex":
            self.apply_tex()
        elif c == "texDel":
            self.tex_del()
        elif c == "texAdd":
            self.tex_add()
        elif c == "pathDel":
            self.path_del()
        elif c == "pathAdd":
            self.path_add()
        elif c == "pathCreate":
            self.pencil = False
            self.marquee = False
            self.path_place = True
            self.toast("Clic en la vista 2D donde va el centro del path nuevo (Esc cancela)")
        elif c == "pathConfig":
            self.path_dialog()
        elif c == "openSli":
            self.open_sli()
        elif c == "save":
            self.save_sli()
        elif c == "cancel":
            pygame.event.post(pygame.event.Event(pygame.QUIT))
        elif c == "copyTex":
            self.copy_tex = not self.copy_tex
        elif c == "importSli":
            self.import_dialog()
        elif c == "newSli":
            self.new_dialog()
        elif c == "options":
            self.options_dialog()
        elif c == "help":
            self.show_help = not self.show_help
        elif c == "moveDlg":
            self.move_dialog()
        elif c == "selAll":
            self.select_all()
        elif c == "grab":
            self.start_grab()
        elif c == "texPaste":
            self.paste_texture()

    def hit_pt(self, canv, mx, my):
        best, who = float(HIT_PT), None
        for pi, strip in enumerate(self.d.profiles):
            for i, p in enumerate(strip):
                sx, sy = self.view.w2s(canv, p.x, p.z)
                d = math.hypot(sx - mx, sy - my)
                if d < best:
                    best, who = d, (pi, i)
        return who

    def hit_profile(self, canv, mx, my):
        thr2 = float(HIT_SEG * HIT_SEG)
        best_pi, best_d = None, thr2
        for pi, strip in enumerate(self.d.profiles):
            pts = [self.view.w2s(canv, p.x, p.z) for p in strip]
            for i in range(1, len(pts)):
                d = dist_sq_seg(mx, my, pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1])
                if d <= best_d:
                    best_d, best_pi = d, pi
        return best_pi

    def hit_path(self, canv, mx, my):
        if not self.draw_path:
            return None
        thr2 = 12.0 * 12.0
        best, best_d = None, thr2
        for i, p in enumerate(self.d.paths):
            a = self.view.w2s(canv, p.lateral - p.width * 0.5, p.height)
            b = self.view.w2s(canv, p.lateral + p.width * 0.5, p.height)
            d = dist_sq_seg(mx, my, a[0], a[1], b[0], b[1])
            if d <= best_d:
                best_d, best = d, i
        return best

    def hit_path_end(self, canv, mx, my):
        """(path, -1 | +1) when the mouse is on an end of a path line (drag = change width)."""
        if not self.draw_path:
            return None
        best, best_d = None, 9.0
        for i, p in enumerate(self.d.paths):
            for side in (-1, 1):
                sx, sy = self.view.w2s(canv, p.lateral + side * p.width * 0.5, p.height)
                d = math.hypot(sx - mx, sy - my)
                if d <= best_d:
                    best_d, best = d, (i, side)
        return best

    def profile_tip(self, pi: int) -> str:
        strip = self.d.profiles[pi]
        if not strip:
            return self.profile_name(pi)
        m = strip[0].material_id
        tex = self.d.textures[m] if 0 <= m < len(self.d.textures) else "sin textura"
        return (
            f"{self.profile_name(pi)}  (P{pi+1}, {len(strip)} nodos)\n"
            f"Textura: {tex} · U {strip[0].uv_x:.2f}→{strip[-1].uv_x:.2f} · repetición {strip[0].y_tiling:.3f}/m\n"
            f"{self.profile_geo_label(strip)}\n"
            "Arrastrar: mover el perfil · Ctrl+clic: sumar · doble clic: editar textura"
        )

    def node_tip(self, pi: int, i: int) -> str:
        pt = self.d.profiles[pi][i]
        return (
            f"Nodo {i+1} de {self.profile_name(pi)}\n"
            f"X {pt.x:+.3f} m · Z {pt.z:+.3f} m · U {pt.uv_x:.2f}\n"
            "Arrastrar: mover (los nodos pegados se mueven juntos) · Ctrl+clic: sumar"
        )

    def draw_paths_overlay(self, canv) -> None:
        if not self.draw_path:
            return
        for i, p in enumerate(self.d.paths):
            a = self.view.w2s(canv, p.lateral - p.width * 0.5, p.height)
            b = self.view.w2s(canv, p.lateral + p.width * 0.5, p.height)
            sel = i in self.sel_paths
            pygame.draw.line(self.screen, (10, 40, 20), a, b, 8 if sel else 6)
            pygame.draw.line(self.screen, (52, 211, 153) if sel else (16, 185, 129), a, b, 5 if sel else 3)
            for q in (a, b):
                pygame.draw.circle(self.screen, (6, 95, 70), q, 7 if sel else 6)
                pygame.draw.circle(self.screen, (167, 243, 208) if sel else (52, 211, 153), q, 5 if sel else 4)
            mid = ((a[0] + b[0]) // 2, (a[1] + b[1]) // 2 + 15 + (i % 2) * 13)
            typ = PATH_TYP_NAMES.get(p.typ, f"typ {p.typ}")
            lab = self.font_s.render(f"path {i+1} · {typ} {PATH_DIR_SHORT.get(p.direction, '')}", True, (6, 78, 59))
            lr = lab.get_rect(center=mid)
            pygame.draw.rect(self.screen, (236, 253, 245), lr.inflate(6, 2), border_radius=3)
            self.screen.blit(lab, lr)

    def finish_marquee(self, canv, additive: bool = False) -> None:
        minx, maxx = min(self.mx0, self.mx1), max(self.mx0, self.mx1)
        miny, maxy = min(self.my0, self.my1), max(self.my0, self.my1)
        if not additive:
            self.sel_multi.clear()
            self.sel_pts.clear()
            self.sel_profiles = set()
            self.sel_paths = set()
        if maxx - minx < 6 and maxy - miny < 6:
            cx, cy = (minx + maxx) // 2, (miny + maxy) // 2
            ph = self.hit_path(canv, cx, cy)
            if ph is not None:
                self.select_path(ph, additive)
                return
            hit = self.hit_pt(canv, cx, cy)
            if hit:
                self.sel_profile, i = hit
                self.sel_pts = [i]
                self.sel_multi = [hit]
            else:
                pi = self.hit_profile(canv, cx, cy)
                if pi is not None:
                    self.select_whole_profile(pi)
            return
        for pi, strip in enumerate(self.d.profiles):
            for i, p in enumerate(strip):
                sx, sy = self.view.w2s(canv, p.x, p.z)
                if minx <= sx <= maxx and miny <= sy <= maxy and (pi, i) not in self.sel_multi:
                    self.sel_multi.append((pi, i))
        if self.draw_path:
            for i, p in enumerate(self.d.paths):
                sx, sy = self.view.w2s(canv, p.lateral, p.height)
                if minx <= sx <= maxx and miny <= sy <= maxy:
                    self.sel_paths.add(i)
        if self.sel_multi:
            self.sel_profile = self.sel_multi[0][0]
            self.sel_pts = [i for pi, i in self.sel_multi if pi == self.sel_profile]
            for pi in {pi for pi, _ in self.sel_multi}:
                if all((pi, k) in self.sel_multi for k in range(len(self.d.profiles[pi]))):
                    self.sel_profiles.add(pi)
        n = len(self.sel_multi) + len(self.sel_paths)
        if n:
            self.toast(f"Seleccionados {len(self.sel_multi)} nodos y {len(self.sel_paths)} paths: arrastralos, G o flechas", 3500)

    def add_btn(self, r, cmd, extra="", tip=""):
        self.buttons.append((r, cmd, extra, tip))

    def draw_btn(self, r: pygame.Rect, label: str, on=False, color=BTN, icon=None):
        hover = r.collidepoint(self.last_mouse)
        base = ACCENT if on else color
        if hover:
            base = tuple(min(255, c + 22) for c in base)
        pygame.draw.rect(self.screen, base, r, border_radius=4)
        pygame.draw.rect(self.screen, (203, 213, 225) if hover else (148, 163, 184), r, 1, border_radius=4)
        if icon and icon in self.icons and label:
            ic = self.icons[icon]
            self.screen.blit(ic, ic.get_rect(midleft=(r.x + 3, r.centery)))
            t = self.font_s.render(label, True, WHITE)
            self.screen.blit(t, t.get_rect(midleft=(r.x + 31, r.centery)))
        elif icon and icon in self.icons:
            ic = self.icons[icon]
            self.screen.blit(ic, ic.get_rect(center=r.center))
        elif label:
            t = self.font_s.render(label, True, WHITE)
            if t.get_width() > r.w - 6:
                t = pygame.transform.smoothscale(t, (r.w - 6, t.get_height()))
            self.screen.blit(t, t.get_rect(center=r.center))

    def btn(self, r, label, cmd, tip, extra="", on=False, color=BTN, icon=None):
        self.draw_btn(r, label, on=on, color=color, icon=icon)
        self.add_btn(r, cmd, extra, tip)

    def draw_side_panel(self, side: pygame.Rect) -> None:
        pygame.draw.rect(self.screen, SLATE2, side)
        footer_top = side.bottom - SIDE_FOOTER_H
        area_top = side.y + 8
        area_h = max(0, footer_top - area_top)
        old_clip = self.screen.get_clip()
        self.screen.set_clip(pygame.Rect(side.x, area_top, side.w, area_h))
        x0, fw = side.x + 8, side.w - 16
        third = (fw - 8) // 3

        def sy(vy: int) -> int:
            return area_top + vy - self.side_scroll

        def header(vy: int, title: str, hint: str) -> int:
            self.screen.blit(self.font.render(title, True, TXT), (x0, sy(vy)))
            self.screen.blit(self.font_s.render(hint, True, (148, 163, 184)), (x0, sy(vy) + 19))
            return vy + 38

        vy = header(0, "Perfiles (franjas de la calle)", "clic: elegir · Ctrl+clic: varios · doble clic: textura")
        for i, strip in enumerate(self.d.profiles):
            miss = "" if self.profile_has_tex(strip) else "  · sin textura"
            multi = i in self.sel_profiles
            active = i == self.sel_profile
            bg = (14, 116, 144) if active else ((30, 64, 175) if multi else BTN)
            r = pygame.Rect(x0, sy(vy), fw, 22)
            pygame.draw.rect(self.screen, bg, r, border_radius=3)
            if multi:
                pygame.draw.rect(self.screen, (96, 165, 250), r, 2, border_radius=3)
            mark = "• " if multi else ""
            wid = (max(q.x for q in strip) - min(q.x for q in strip)) if strip else 0.0
            right = self.font_s.render(f"{wid:.2f} m", True, (203, 213, 225))
            self.screen.blit(right, (r.right - right.get_width() - 5, r.y + 3))
            name = self.font_s.render(f"{mark}P{i+1} {self.profile_name(i)}{miss}", True, (254, 202, 202) if miss else WHITE)
            room = r.w - right.get_width() - 16
            self.screen.blit(name, (r.x + 5, r.y + 3), pygame.Rect(0, 0, room, name.get_height()))
            self.add_btn(r, "selProf", str(i), tip=self.profile_tip(i))
            vy += 24
        vy += 4
        n_multi = len(self.sel_profiles)
        self.btn(pygame.Rect(x0, sy(vy), fw, 24),
                 f"Todos los perfiles ({n_multi} elegidos)" if n_multi > 1 else "Elegir todos los perfiles",
                 "selProfAll", "Elegir TODOS los perfiles (otra vez: solo el activo).\n"
                 "Con varios elegidos, Aplicar textura reparte la U 0→1 entre ellos.", on=n_multi > 1)
        vy += 28
        for k, (lab, cmd, tip) in enumerate([
            ("Borrar", "wrapDel", "Borrar los nodos elegidos, o el perfil entero\nsi están todos elegidos (Supr)"),
            ("Renombrar", "wrapEdit", "Ponerle nombre al perfil activo\n(solo en el editor, no cambia el .sli en OMSI)"),
            ("Agregar", "wrapAdd", "Agregar un perfil a la derecha del último.\nAncho y altura: ver Opciones…"),
        ]):
            self.btn(pygame.Rect(x0 + k * (third + 4), sy(vy), third, 24), lab, cmd, tip)
        vy += 30
        self.btn(pygame.Rect(x0, sy(vy), fw, 24), "Clonar al otro lado (espejo)", "wrapClone",
                 "Copia los perfiles elegidos a X negativo, espejados,\ny también los paths (como hace OMSI)")
        vy += 30
        half = (fw - 4) // 2
        self.btn(pygame.Rect(x0, sy(vy), half, 26), "Editar textura…", "wrapOpen",
                 "Ventana del perfil: textura, recorte U, posición,\nrepetición y transparencia (doble clic en el perfil)")
        self.btn(pygame.Rect(x0 + half + 4, sy(vy), half, 26), "Aplicar textura", "applyTex",
                 "Pone la textura elegida abajo en el/los perfil(es) elegido(s)", color=(37, 99, 235))
        vy += 38
        vy = header(vy, "Texturas", "clic: elegir y aplicar al perfil activo")
        for i, name in enumerate(self.d.textures):
            r = pygame.Rect(x0, sy(vy), fw, 60)
            sel = i == self.sel_tex and self.sel_tex >= 0
            pygame.draw.rect(self.screen, (14, 116, 144) if sel else (30, 41, 59), r, 2 if sel else 1)
            if name in self.thumbs:
                self.screen.blit(self.thumbs[name], (r.x + 4, r.y + 2))
            else:
                pygame.draw.rect(self.screen, (51, 65, 85), (r.x + 4, r.y + 2, 56, 56))
                self.screen.blit(self.font_s.render("no está", True, (248, 113, 113)), (r.x + 8, r.y + 22))
            self.screen.blit(self.font_s.render(name[:30], True, WHITE), (r.x + 66, r.y + 12))
            alpha = self.d.texture_alpha[i] if i < len(self.d.texture_alpha) else 0
            used = sum(1 for st in self.d.profiles if st and st[0].material_id == i)
            self.screen.blit(self.font_s.render(f"usada en {used} perfil(es) · alpha {alpha}", True, (148, 163, 184)), (r.x + 66, r.y + 30))
            src = self.d.tex_sources.get(name)
            self.add_btn(r, "selTex", str(i), tip=f"{name}\n" + (f"Archivo: {src}\n" if src else "") +
                         "Clic: elegirla y aplicarla al perfil activo")
            vy += 62
        vy += 4
        for k, (lab, cmd, tip) in enumerate([
            ("Borrar", "texDel", "Quitar la textura elegida de la lista\n(los perfiles que la usan quedan sin textura)"),
            ("Pegar ruta", "texPaste", "Agregar la textura cuya ruta copiaste\n(en el Explorador: Shift+clic der. › Copiar como ruta)"),
            ("Agregar…", "texAdd", "Elegir un archivo de textura (.bmp .tga .png .jpg .dds)\ny aplicarlo al perfil activo"),
        ]):
            self.btn(pygame.Rect(x0 + k * (third + 4), sy(vy), third, 24), lab, cmd, tip)
        vy += 36
        vy = header(vy, "Paths (carriles de tráfico / peatones)", "clic: elegir · Ctrl+clic: varios · doble clic: editar")
        for i, pth in enumerate(self.d.paths):
            r = pygame.Rect(x0, sy(vy), fw, 20)
            pygame.draw.rect(self.screen, (14, 116, 144) if i in self.sel_paths else BTN, r, border_radius=3)
            self.screen.blit(self.font_s.render(path_label(i, pth), True, WHITE), (r.x + 4, r.y + 2))
            self.add_btn(r, "selPath", str(i), tip=path_tip(i, pth))
            vy += 22
        vy += 6
        for k, (lab, cmd, tip) in enumerate([
            ("Borrar", "pathDel", "Borrar los paths elegidos (Supr)"),
            ("Colocar en 2D", "pathCreate", "Después hacé clic en la vista 2D donde va el centro del path"),
            ("Agregar", "pathAdd", "Agregar un path con los valores por defecto (Opciones…)"),
        ]):
            self.btn(pygame.Rect(x0 + k * (third + 4), sy(vy), third, 24), lab, cmd, tip)
        vy += 30
        self.btn(pygame.Rect(x0, sy(vy), fw, 24), "Editar path…", "pathConfig",
                 "Tipo (autos / peatones / riel), sentido, posición, alto y ancho del path elegido")
        vy += 36

        self.side_max_scroll = max(0, vy - area_h)
        self.side_scroll = max(0, min(self.side_scroll, self.side_max_scroll))
        self.screen.set_clip(old_clip)
        if self.side_max_scroll > 0:
            bar_h = max(30, int(area_h * area_h / max(vy, 1)))
            by = area_top + int((area_h - bar_h) * self.side_scroll / self.side_max_scroll)
            pygame.draw.rect(self.screen, (100, 116, 139), (side.right - 5, by, 3, bar_h), border_radius=2)

        fy = footer_top + 4
        half = (fw - 6) // 2
        self.btn(pygame.Rect(x0, fy, half, 30), "Nueva…", "newSli", "Empezar una spline nueva desde una plantilla (Ctrl+N)")
        self.btn(pygame.Rect(x0 + half + 6, fy, half, 30), "Abrir .sli…", "openSli",
                 "Abrir otro .sli REEMPLAZANDO lo que hay (Ctrl+O).\nPara sumar varias splines usá Importar y unir.", color=YELLOW)
        fy += 36
        self.btn(pygame.Rect(x0, fy, fw, 30), "Importar y unir .sli… (varios)", "importSli",
                 "Sumar uno o varios .sli a esta spline (Ctrl+I, o arrastrá los\narchivos a la ventana). Perfiles, texturas y paths se agregan\n"
                 "y quedan elegidos para ubicarlos con el mouse, G o flechas.", color=(124, 58, 237))
        fy += 36
        self.btn(pygame.Rect(x0, fy, half, 30), "Guardar .sli", "save", "Guardar el .sli (Ctrl+S)", color=GREEN)
        self.btn(pygame.Rect(x0 + half + 6, fy, half, 30), "Cerrar", "cancel", "Cerrar el creador (pregunta si hay cambios sin guardar)", color=RED)
        fy += 38
        r = pygame.Rect(x0, fy, 20, 20)
        pygame.draw.rect(self.screen, GREEN if self.copy_tex else BTN, r, border_radius=3)
        if self.copy_tex:
            pygame.draw.lines(self.screen, WHITE, False, [(r.x + 4, r.y + 10), (r.x + 8, r.y + 15), (r.x + 16, r.y + 5)], 2)
        tl = self.font_s.render("Copiar texturas junto al .sli al guardar", True, TXT)
        self.screen.blit(tl, (r.x + 28, r.y + 2))
        self.add_btn(pygame.Rect(r.x, r.y, 30 + tl.get_width(), 20), "copyTex",
                     tip="Al guardar, copia las texturas a la carpeta texture\\ del .sli\npara que OMSI las encuentre")

    def draw_tex_on_strip(self, canv, strip) -> None:
        if len(strip) < 2:
            return
        a = self.view.w2s(canv, strip[0].x, strip[0].z)
        b = self.view.w2s(canv, strip[-1].x, strip[-1].z)
        mx, my = (a[0] + b[0]) // 2, (a[1] + b[1]) // 2
        if math.hypot(b[0] - a[0], b[1] - a[1]) < 34:
            return
        if self.draw_tex and self.profile_has_tex(strip):
            name = self.d.textures[strip[0].material_id]
            if name in self.thumbs:
                th = pygame.transform.smoothscale(self.thumbs[name], (28, 28))
                self.screen.blit(th, (mx - 14, my - 36))
        elif not self.profile_has_tex(strip):
            t = self.font_s.render("sin textura", True, (180, 40, 40))
            self.screen.blit(t, (mx - t.get_width() // 2, my - 28))

    def draw_3d_overlay(self, prev: pygame.Rect) -> None:
        """Nodes and paths drawn on the 3D view (front edge y = 0): they can be clicked and dragged there."""
        self.handles3d = []
        w, h = prev.w, prev.h
        m = self.cam.mvp_list(w / max(h, 1))

        def pr(x, y, z):
            q = self.cam.project(m, x, y, z, w, h)
            return None if q is None else (prev.x + q[0], prev.y + q[1])

        old = self.screen.get_clip()
        self.screen.set_clip(prev)
        if self.draw_path:
            for i, p in enumerate(self.d.paths):
                sel = i in self.sel_paths
                col = (110, 231, 183) if sel else (16, 185, 129)
                a = pr(p.lateral - p.width * 0.5, 0.0, p.height + 0.02)
                b = pr(p.lateral + p.width * 0.5, 0.0, p.height + 0.02)
                c0 = pr(p.lateral, 0.0, p.height + 0.02)
                c1 = pr(p.lateral, PREVIEW_LEN, p.height + 0.02)
                if c0 and c1:
                    pygame.draw.line(self.screen, col, c0, c1, 3 if sel else 2)
                    if p.direction in (0, 2):
                        self._arrow(pr(p.lateral, PREVIEW_LEN * 0.55, p.height + 0.02), pr(p.lateral, PREVIEW_LEN * 0.7, p.height + 0.02), col)
                    if p.direction in (1, 2):
                        self._arrow(pr(p.lateral, PREVIEW_LEN * 0.45, p.height + 0.02), pr(p.lateral, PREVIEW_LEN * 0.3, p.height + 0.02), col)
                if a and b:
                    pygame.draw.line(self.screen, col, a, b, 4 if sel else 2)
                if c0:
                    pygame.draw.circle(self.screen, (6, 95, 70), c0, 8)
                    pygame.draw.circle(self.screen, col, c0, 6)
                    self.handles3d.append((c0[0], c0[1], "path", i, 0))
        for pi, strip in enumerate(self.d.profiles):
            for i, pt in enumerate(strip):
                q = pr(pt.x, 0.0, pt.z)
                if not q:
                    continue
                selected = (pi, i) in self.sel_multi or (pi == self.sel_profile and i in self.sel_pts)
                col = (34, 197, 94) if selected else ((239, 68, 68) if pi == self.sel_profile else (203, 213, 225))
                pygame.draw.circle(self.screen, (15, 23, 42), q, 7)
                pygame.draw.circle(self.screen, col, q, 5)
                self.handles3d.append((q[0], q[1], "node", pi, i))
        self.screen.set_clip(old)

    def _arrow(self, a, b, col) -> None:
        if not a or not b:
            return
        dx, dy = b[0] - a[0], b[1] - a[1]
        ln = math.hypot(dx, dy)
        if ln < 4:
            return
        ux, uy = dx / ln, dy / ln
        pygame.draw.line(self.screen, col, a, b, 2)
        pygame.draw.polygon(self.screen, col, [b, (b[0] - ux * 9 - uy * 5, b[1] - uy * 9 + ux * 5),
                                               (b[0] - ux * 9 + uy * 5, b[1] - uy * 9 - ux * 5)])

    def hit_3d(self, pos):
        best, bd = None, 11.0
        prev = self.layout()[1]
        if not prev.collidepoint(pos):
            return None
        for sx, sy, kind, a, b in self.handles3d:
            d = math.hypot(sx - pos[0], sy - pos[1])
            if d <= bd:
                bd, best = d, (kind, a, b)
        return best

    def draw_tip(self, text: str, mx: int, my: int) -> None:
        lines = text.split("\n")
        bold = len(lines) > 1 and len(lines[0]) <= 48
        surfs = [(self.font_b if bold else self.font_s).render(lines[0], True, (15, 23, 42))]
        surfs += [self.font_s.render(t, True, (30, 41, 59)) for t in lines[1:]]
        w = max(s.get_width() for s in surfs) + 14
        h = sum(s.get_height() for s in surfs) + 10
        pad = pygame.Rect(mx + 16, my + 18, w, h)
        if pad.right > self.screen.get_width() - 4:
            pad.x = mx - pad.w - 10
        if pad.bottom > self.screen.get_height() - 4:
            pad.y = my - pad.h - 10
        pygame.draw.rect(self.screen, (254, 249, 195), pad, border_radius=5)
        pygame.draw.rect(self.screen, (202, 138, 4), pad, 1, border_radius=5)
        y = pad.y + 5
        for s in surfs:
            self.screen.blit(s, (pad.x + 7, y))
            y += s.get_height()

    HELP_LINES = [
        ("Vista 2D (corte de la calle)", ""),
        ("Arrastrar un nodo, perfil o path", "moverlo (los nodos pegados se mueven juntos)"),
        ("Arrastrar en un lugar vacío", "elegir con una caja (Ctrl = sumar)"),
        ("Arrastrar el extremo de un path", "cambiar su ancho"),
        ("Ctrl+clic", "sumar o quitar de la selección"),
        ("Doble clic", "perfil: editar textura · path: editar valores"),
        ("Rueda / clic medio + arrastrar", "zoom / desplazar la vista"),
        ("Vista 3D", ""),
        ("Arrastrar un punto (nodo o path)", "moverlo en el corte, igual que en 2D"),
        ("Arrastrar en vacío / clic der. o medio", "girar la cámara / desplazarla · rueda: zoom"),
        ("Teclado", ""),
        ("Flechas (Shift = x10)", "mover la selección un paso de snap"),
        ("G · Ctrl+A · Supr", "agarrar y mover con el mouse · elegir todo · borrar"),
        ("Ctrl+Z / Ctrl+Y", "deshacer / rehacer"),
        ("Ctrl+C / Ctrl+V", "copiar / pegar perfiles (se ubican con el mouse)"),
        ("Ctrl+N · Ctrl+O · Ctrl+I · Ctrl+S", "nueva · abrir · importar y unir · guardar"),
        ("A · Esc · F1", "selección caja · cancelar · esta ayuda"),
        ("Archivos", ""),
        ("Arrastrar .sli a la ventana", "se suman (unir varias splines en una)"),
        ("Arrastrar imágenes a la ventana", "se agregan como texturas"),
    ]

    def draw_help(self) -> None:
        W, H = self.screen.get_size()
        need = 44 + sum(26 if not b else 18 for _a, b in self.HELP_LINES) + 40
        r = pygame.Rect(0, 0, min(760, W - 40), min(need, H - 40))
        r.center = (W // 2, H // 2)
        shade = pygame.Surface((W, H), pygame.SRCALPHA)
        shade.fill((0, 0, 0, 140))
        self.screen.blit(shade, (0, 0))
        pygame.draw.rect(self.screen, (15, 23, 42), r, border_radius=8)
        pygame.draw.rect(self.screen, ACCENT, r, 2, border_radius=8)
        self.screen.blit(self.font.render("Controles del creador de splines", True, WHITE), (r.x + 18, r.y + 14))
        y = r.y + 44
        for a, b in self.HELP_LINES:
            if not b:
                y += 6
                self.screen.blit(self.font_b.render(a, True, ACCENT), (r.x + 18, y))
                y += 20
                continue
            self.screen.blit(self.font_s.render(a, True, (253, 224, 71)), (r.x + 28, y))
            self.screen.blit(self.font_s.render(b, True, TXT), (r.x + 300, y))
            y += 18
        t = self.font_s.render("F1, Esc o clic para cerrar", True, (148, 163, 184))
        self.screen.blit(t, (r.right - t.get_width() - 16, r.bottom - 24))

    def draw(self) -> None:
        self.screen.fill(SLATE)
        canv, prev, side, chrome = self.layout()
        self.buttons.clear()
        pygame.draw.rect(self.screen, WHITE, canv)
        pygame.draw.rect(self.screen, (100, 116, 139), canv, 1)
        self.screen.set_clip(canv)
        gm = self.grid_m()
        if gm > 0 and gm * self.view.scale > 8:
            wx0, wz0 = self.view.s2w(canv, canv.left, canv.bottom)
            wx1, wz1 = self.view.s2w(canv, canv.right, canv.top)
            x0, x1 = min(wx0, wx1), max(wx0, wx1)
            z0, z1 = min(wz0, wz1), max(wz0, wz1)
            ix = math.floor(x0 / gm)
            while ix * gm <= x1:
                sx, _ = self.view.w2s(canv, ix * gm, 0)
                pygame.draw.line(self.screen, (230, 230, 230), (sx, canv.top), (sx, canv.bottom))
                ix += 1
            iz = math.floor(z0 / gm)
            while iz * gm <= z1:
                _, sy = self.view.w2s(canv, 0, iz * gm)
                pygame.draw.line(self.screen, (230, 230, 230), (canv.left, sy), (canv.right, sy))
                iz += 1
        ax, ay = self.view.w2s(canv, 0, 0)
        pygame.draw.line(self.screen, (140, 140, 140), (canv.left, ay), (canv.right, ay))
        pygame.draw.line(self.screen, (140, 140, 140), (ax, canv.top), (ax, canv.bottom))
        self.screen.blit(self.font_s.render("eje de la spline", True, (150, 150, 150)), (ax + 4, canv.bottom - 18))
        for pi, strip in enumerate(self.d.profiles):
            multi = pi in self.sel_profiles
            col = (30, 90, 180) if pi == self.sel_profile else ((37, 99, 235) if multi else (160, 180, 210))
            pts = [self.view.w2s(canv, p.x, p.z) for p in strip]
            if len(pts) >= 2:
                pygame.draw.lines(self.screen, col, False, pts, 5 if (pi == self.sel_profile or multi) else 3)
            self.draw_tex_on_strip(canv, strip)
            if pi == self.sel_profile and len(strip) >= 2:
                geo = self.profile_geo_label(strip)
                gs = self.font_s.render(geo, True, (15, 23, 42))
                gx = (pts[0][0] + pts[-1][0]) // 2 - gs.get_width() // 2
                gx = max(canv.x + 6, min(gx, canv.right - gs.get_width() - 8))
                gy = max(canv.y + 46, min(p[1] for p in pts) - 52)
                bg = pygame.Rect(gx - 4, gy - 2, gs.get_width() + 8, gs.get_height() + 4)
                pygame.draw.rect(self.screen, (255, 251, 235), bg)
                self.screen.blit(gs, (gx, gy))
            for i, pt in enumerate(pts):
                c = (40, 160, 60) if (pi, i) in self.sel_multi or (pi == self.sel_profile and i in self.sel_pts) else (
                    (200, 60, 40) if pi == self.sel_profile else (190, 190, 200)
                )
                pygame.draw.circle(self.screen, c, pt, 7)
        if self.paste_place and self.paste_ghost:
            mx, my = pygame.mouse.get_pos()
            if canv.collidepoint((mx, my)):
                wx, wz = self.view.s2w(canv, mx, my)
                for strip in self._paste_ghost_at(wx, wz):
                    pts = [self.view.w2s(canv, p.x, p.z) for p in strip]
                    if len(pts) >= 2:
                        pygame.draw.lines(self.screen, (250, 204, 21), False, pts, 3)
                    for pt in pts:
                        pygame.draw.circle(self.screen, (250, 204, 21), pt, 6)
        if self.pencil_drag:
            pygame.draw.line(
                self.screen, (220, 80, 40),
                self.view.w2s(canv, self.px0, self.pz0), self.view.w2s(canv, self.px1, self.pz1), 2,
            )
        self.draw_paths_overlay(canv)
        if self.marquee_drag:
            r = pygame.Rect(min(self.mx0, self.mx1), min(self.my0, self.my1), abs(self.mx1 - self.mx0), abs(self.my1 - self.my0))
            box = pygame.Surface((max(1, r.w), max(1, r.h)), pygame.SRCALPHA)
            box.fill((59, 130, 246, 40))
            self.screen.blit(box, r.topleft)
            pygame.draw.rect(self.screen, (60, 120, 200), r, 1)
        if canv.collidepoint(self.last_mouse):
            wx, wz = self.view.s2w(canv, self.last_mouse[0], self.last_mouse[1])
            lines = [f"mouse  X {wx:+.3f} m   Z {wz:+.3f} m"]
            nsel = len(self.sel_multi) + len(self.sel_paths)
            if nsel:
                lines.append(f"selección: {len(self.sel_multi)} nodos · {len(self.sel_paths)} paths")
            yhud = canv.y + 8
            for t in lines:
                s = self.font_s.render(t, True, (15, 23, 42))
                bg = pygame.Rect(canv.x + 8, yhud, s.get_width() + 10, s.get_height() + 4)
                pygame.draw.rect(self.screen, (254, 240, 138), bg, border_radius=3)
                self.screen.blit(s, (bg.x + 5, bg.y + 2))
                yhud += bg.h + 2
        self.screen.set_clip(None)
        if self.path_place:
            hint = "COLOCAR PATH: clic en la vista 2D  |  Esc cancela"
        elif self.path_resize:
            hint = "ANCHO DEL PATH: arrastrá el extremo  |  soltá para fijar"
        elif self.grab and not self.drag_mouse:
            hint = "MOVER: mové el mouse  |  clic confirma  |  Esc cancela"
        elif self.pencil:
            hint = "LÁPIZ: arrastrá para dibujar un perfil nuevo  |  Esc"
        elif self.marquee:
            hint = "SELECCIÓN CAJA (A): arrastrá  |  Esc"
        elif self.paste_place:
            hint = "PEGAR: clic donde van los perfiles copiados  |  Esc"
        else:
            hint = "Arrastrá nodos, perfiles o paths · caja en vacío · rueda zoom · clic medio: desplazar · F1 ayuda"
        self.screen.blit(self.font_s.render(hint, True, TXT), (canv.x + 6, canv.bottom + 4))
        self.screen.blit(self.font_s.render("Vista 2D (corte)", True, (100, 116, 139)), (canv.right - 100, canv.y + 6))

        pygame.draw.rect(self.screen, (41, 43, 51), prev)
        if self.gl_state == "pending":
            msg = self.font.render("Cargando vista 3D…", True, TXT)
            self.screen.blit(msg, msg.get_rect(center=prev.center))
        else:
            if self.dirty3d or self.preview_surf is None or self.preview_surf.get_size() != (prev.w, prev.h):
                self.rebuild_3d(prev)
            if self.preview_surf:
                self.screen.blit(self.preview_surf, prev)
                self.draw_3d_overlay(prev)
            else:
                msg = self.font.render("Vista 3D no disponible (OpenGL 3.3)", True, (248, 113, 113))
                self.screen.blit(msg, msg.get_rect(center=prev.center))
        pygame.draw.rect(self.screen, (100, 116, 139), prev, 1)
        lab = self.font_s.render(
            "Vista 3D · arrastrar punto: mover · arrastrar vacío: girar · clic der./medio: desplazar · rueda: zoom",
            True, TXT)
        bg = pygame.Rect(prev.x + 6, prev.y + 5, lab.get_width() + 10, lab.get_height() + 4)
        pygame.draw.rect(self.screen, (15, 23, 42), bg, border_radius=3)
        self.screen.blit(lab, (bg.x + 5, bg.y + 2))
        r = pygame.Rect(prev.right - 96, prev.bottom - 30, 90, 24)
        self.btn(r, "Encuadrar", "frame3d", "Volver a encuadrar la cámara 3D sobre la spline")

        pygame.draw.rect(self.screen, SLATE2, chrome)
        y = chrome.y + 8
        x = chrome.x + 8
        self.btn(pygame.Rect(x, y, 118, 32), f"Snap: {SNAP_LABELS[self.snap_i]}", "snap",
                 "Paso al mover nodos y paths (clic: cambiar)\n0.01 / 0.05 / 0.1 / 0.5 m / libre")
        x += 124
        self.btn(pygame.Rect(x, y, 100, 32), "Centrar vista", "centerView", "Encuadrar todos los perfiles en la vista 2D")
        x += 108
        tools = [
            ("espejar", "Espejar", False, "Espejar los perfiles elegidos a X negativo\n(copia; también copia los paths)"),
            ("flip", "Invertir", False, "Invertir el orden de los nodos del perfil activo\n(da vuelta la cara / la textura)"),
            ("delPt", "Borrar", False, "Borrar lo elegido: nodos, perfil o paths (Supr)"),
            ("pencil", "Lápiz", self.pencil, "Lápiz: arrastrá en 2D para dibujar un perfil nuevo"),
            ("marquee", "Caja (A)", self.marquee, "Selección con caja (A). También funciona\narrastrando en un lugar vacío de la vista 2D"),
            ("drawTex", "Ver tex.", self.draw_tex, "Mostrar / ocultar la miniatura de la textura sobre cada perfil"),
            ("drawPath", "Ver paths", self.draw_path, "Mostrar / ocultar los paths (líneas verdes) en 2D y 3D"),
        ]
        tw = max(34, min(98, (chrome.right - 8 - x) // len(tools) - 4))
        for cmd, lab, on, tip in tools:
            self.btn(pygame.Rect(x, y, tw, 32), lab if tw >= 80 else "", cmd, tip, on=on, icon=cmd)
            x += tw + 4
        ny = y + 38
        self.screen.blit(self.font_s.render("Mover:", True, TXT), (chrome.x + 8, ny + 6))
        for i, (cmd, tip) in enumerate([
            ("nudgeL", "Mover la selección a la izquierda un paso de snap\n(mantener = repetir · teclado: ←, Shift = x10)"),
            ("nudgeR", "Mover la selección a la derecha (→)"),
            ("nudgeU", "Mover la selección hacia arriba, +Z (↑)"),
            ("nudgeD", "Mover la selección hacia abajo, -Z (↓)"),
        ]):
            r = pygame.Rect(chrome.x + 54 + i * 36, ny, 32, 28)
            self.draw_btn(r, "")
            cx, cy = r.centerx, r.centery
            pts = {
                "nudgeL": [(cx + 7, cy - 8), (cx - 8, cy), (cx + 7, cy + 8)],
                "nudgeR": [(cx - 7, cy - 8), (cx + 8, cy), (cx - 7, cy + 8)],
                "nudgeU": [(cx - 8, cy + 7), (cx, cy - 8), (cx + 8, cy + 7)],
                "nudgeD": [(cx - 8, cy - 7), (cx, cy + 8), (cx + 8, cy - 7)],
            }[cmd]
            pygame.draw.polygon(self.screen, WHITE, pts)
            self.add_btn(r, cmd, tip=tip)
        x = chrome.x + 54 + 4 * 36 + 8
        row2 = [
            ("Agarrar (G)", "grab", "Mover la selección siguiendo al mouse; clic confirma, Esc cancela"),
            ("Desplazar…", "moveDlg", "Mover la selección una distancia exacta en metros"),
            ("Todo (Ctrl+A)", "selAll", "Elegir todos los perfiles y paths (para mover la spline entera)"),
            ("Deshacer", "undo", "Deshacer (Ctrl+Z)"),
            ("Rehacer", "redo", "Rehacer (Ctrl+Y)"),
            ("Opciones…", "options", "Valores por defecto: ancho de perfiles nuevos, tipo y\nsentido de paths nuevos, snap, cómo se ubica lo importado…"),
            ("Ayuda (F1)", "help", "Ver todos los controles y atajos"),
        ]
        bw = max(60, min(96, (chrome.right - 8 - x) // len(row2) - 4))
        for lab, cmd, tip in row2:
            self.btn(pygame.Rect(x, ny, bw, 28), lab, cmd, tip, color=(14, 116, 144) if cmd == "help" else BTN)
            x += bw + 4

        sli = pygame.Rect(chrome.x + 8, ny + 34, chrome.w - 16, chrome.bottom - ny - 42)
        pygame.draw.rect(self.screen, (15, 23, 42), sli)
        lines = format_sli(self.d).splitlines()
        nfit = max(1, (sli.h - 8) // 14)
        title = self.font_s.render(f"Así queda el .sli ({len(lines)} líneas)", True, (100, 116, 139))
        self.screen.blit(title, (sli.right - title.get_width() - 8, sli.y + 4))
        for i, line in enumerate(lines[:nfit]):
            self.screen.blit(self.font_s.render(line[:110], True, (148, 163, 184)), (sli.x + 6, sli.y + 4 + i * 14))

        self.draw_side_panel(side)

        now = pygame.time.get_ticks()
        if self.toast_msg and now < self.toast_until:
            t = self.font.render(self.toast_msg, True, WHITE)
            maxw = canv.w + prev.w
            if t.get_width() > maxw - 20:
                t = self.font_s.render(self.toast_msg, True, WHITE)
            r = pygame.Rect(0, 0, t.get_width() + 24, t.get_height() + 12)
            r.midbottom = ((canv.x + prev.right) // 2, canv.bottom - 10)
            pygame.draw.rect(self.screen, (30, 41, 59), r, border_radius=6)
            pygame.draw.rect(self.screen, ACCENT, r, 1, border_radius=6)
            self.screen.blit(t, (r.x + 12, r.y + 6))

        if self.show_help:
            self.draw_help()
        elif self.hover_tip and now - self.hover_since >= TIP_DELAY_MS and not (self.grab or self.drag3d or self.pan3d or self.orbit):
            self.draw_tip(self.hover_tip, *self.last_mouse)

    def contextual_tip(self, pos) -> str:
        canv, prev, *_ = self.layout()
        if canv.collidepoint(pos):
            if self.pencil or self.marquee or self.path_place or self.paste_place:
                return ""
            end = self.hit_path_end(canv, *pos)
            if end:
                return f"Extremo del path {end[0]+1}\nArrastrar: cambiar el ancho (ahora {self.d.paths[end[0]].width:.2f} m)"
            ph = self.hit_path(canv, *pos)
            if ph is not None:
                return path_tip(ph, self.d.paths[ph])
            hit = self.hit_pt(canv, *pos)
            if hit:
                return self.node_tip(*hit)
            pi = self.hit_profile(canv, *pos)
            if pi is not None:
                return self.profile_tip(pi)
        elif prev.collidepoint(pos):
            h = self.hit_3d(pos)
            if h:
                kind, a, b = h
                if kind == "path" and a < len(self.d.paths):
                    return path_tip(a, self.d.paths[a]).split("\n")[0] + "\nArrastrar: mover el path en el corte (lateral / altura)"
                if kind == "node" and a < len(self.d.profiles) and b < len(self.d.profiles[a]):
                    return self.node_tip(a, b)
        return ""

    def update_hover(self, pos) -> None:
        tip = ""
        for r, _cmd, _extra, t in reversed(self.buttons):
            if t and r.collidepoint(pos):
                tip = t
                break
        if not tip:
            tip = self.contextual_tip(pos)
        if tip != self.hover_tip:
            self.hover_tip = tip
            self.hover_since = pygame.time.get_ticks()

    def begin_drag(self, canv, pos) -> None:
        """Mouse-down on something selected in 2D: it follows the mouse until the button is released."""
        self.drag_mouse = True
        self.drag_from = pos
        self.start_grab(silent=True)
        if self.grab:
            self.grab_ax, self.grab_az = self.view.s2w(canv, *pos)
            self.grab_origin = True
            self.grab_undo = False

    def handle_click(self, pos, canv, prev) -> None:
        mx, my = pos
        if self.show_help:
            self.show_help = False
            return
        if self.grab and not self.drag_mouse and (canv.collidepoint(pos) or prev.collidepoint(pos)):
            self.grab = False
            return
        if self.paste_place and canv.collidepoint(pos):
            wx, wz = self.view.s2w(canv, mx, my)
            self._commit_paste_at(wx, wz)
            return
        for r, cmd, extra, _tip in reversed(self.buttons):
            if r.collidepoint(pos):
                if cmd == "selProf":
                    additive = bool(pygame.key.get_mods() & pygame.KMOD_CTRL)
                    self.select_whole_profile(int(extra), additive=additive)
                    return
                if cmd == "selTex":
                    self.sel_tex = int(extra)
                    self.apply_tex()
                    return
                if cmd == "selPath":
                    self.select_path(int(extra), bool(pygame.key.get_mods() & pygame.KMOD_CTRL))
                    return
                if cmd == "undo":
                    self.do_undo()
                    return
                if cmd == "redo":
                    self.do_redo()
                    return
                if cmd == "frame3d":
                    self._framed = False
                    self.dirty3d = True
                    return
                if cmd.startswith("nudge"):
                    self.nudge_once(cmd, new_stroke=True)
                    self.nudge_active = cmd
                    self.nudge_next_ms = pygame.time.get_ticks() + 350
                else:
                    self.cmd(cmd)
                return
        ctrl = bool(pygame.key.get_mods() & pygame.KMOD_CTRL)
        if canv.collidepoint(pos):
            if self.path_place:
                wx, wz = self.view.s2w(canv, mx, my)
                self.push_undo()
                self.d.paths.append(self.new_path(self.snap(wx), self.snap(wz)))
                self.select_path(len(self.d.paths) - 1)
                self.path_place = False
                self.toast("Path colocado. Arrastralo para ajustarlo o doble clic para editar sus valores.")
                return
            if self.marquee:
                self.marquee_drag = True
                self.mx0 = self.mx1 = mx
                self.my0 = self.my1 = my
                return
            if self.pencil:
                hit = self.hit_pt(canv, mx, my)
                if hit:
                    self.sel_profile, i = hit
                    p = self.d.profiles[self.sel_profile][i]
                    self.px0, self.pz0 = p.x, p.z
                else:
                    wx, wz = self.view.s2w(canv, mx, my)
                    self.px0, self.pz0 = self.snap_pencil(wx), self.snap_pencil(wz)
                self.px1, self.pz1 = self.px0, self.pz0
                self.pencil_drag = True
                return
            end = self.hit_path_end(canv, mx, my)
            if end and not ctrl:
                self.select_path(end[0])
                self.push_undo()
                self.path_resize = end
                return
            ph = self.hit_path(canv, mx, my)
            if ph is not None:
                if ctrl:
                    self.select_path(ph, additive=True)
                    return
                if ph not in self.sel_paths:
                    self.select_path(ph)
                self.begin_drag(canv, pos)
                return
            hit = self.hit_pt(canv, mx, my)
            if hit:
                pi, i = hit
                self.sel_profile = pi
                if ctrl:
                    if hit in self.sel_multi:
                        self.sel_multi.remove(hit)
                        if i in self.sel_pts:
                            self.sel_pts.remove(i)
                    else:
                        self.sel_multi.append(hit)
                        if i not in self.sel_pts:
                            self.sel_pts.append(i)
                    return
                if hit not in self.sel_multi:
                    self.sel_pts = [i]
                    self.sel_multi = [hit]
                    self.sel_profiles = set()
                    self.sel_paths = set()
                self.begin_drag(canv, pos)
                return
            pi = self.hit_profile(canv, mx, my)
            if pi is not None:
                if ctrl:
                    self.select_whole_profile(pi, additive=True)
                    return
                if pi not in self.sel_profiles:
                    self.select_whole_profile(pi)
                self.sel_profile = pi
                self.begin_drag(canv, pos)
                return
            # empty space: box selection
            self.marquee_drag = True
            self.marquee_additive = ctrl
            self.mx0 = self.mx1 = mx
            self.my0 = self.my1 = my
            return
        if prev.collidepoint(pos) and self.preview_surf is not None:
            h = self.hit_3d(pos)
            if h:
                kind, a, b = h
                if kind == "path":
                    if ctrl:
                        self.select_path(a, additive=True)
                        return
                    if a not in self.sel_paths:
                        self.select_path(a)
                    wx, wz = self.d.paths[a].lateral, self.d.paths[a].height
                else:
                    if ctrl:
                        if (a, b) in self.sel_multi:
                            self.sel_multi.remove((a, b))
                        else:
                            self.sel_multi.append((a, b))
                        self.sel_profile = a
                        self.sel_pts = [k for p, k in self.sel_multi if p == a]
                        return
                    if (a, b) not in self.sel_multi:
                        self.sel_profile = a
                        self.sel_pts = [b]
                        self.sel_multi = [(a, b)]
                        self.sel_profiles = set()
                        self.sel_paths = set()
                    pt = self.d.profiles[a][b]
                    wx, wz = pt.x, pt.z
                self.begin_drag3d(prev, pos, wx, wz)
                return
            self.orbit = True

    def begin_drag3d(self, prev, pos, wx, wz) -> None:
        w, h = prev.w, prev.h
        m = self.cam.mvp_list(w / max(h, 1))
        p0 = self.cam.project(m, wx, 0.0, wz, w, h)
        px = self.cam.project(m, wx + 0.1, 0.0, wz, w, h)
        pz = self.cam.project(m, wx, 0.0, wz + 0.1, w, h)
        if not (p0 and px and pz):
            return
        j00, j01 = (px[0] - p0[0]) / 0.1, (pz[0] - p0[0]) / 0.1
        j10, j11 = (px[1] - p0[1]) / 0.1, (pz[1] - p0[1]) / 0.1
        det = j00 * j11 - j01 * j10
        if abs(det) < 1e-3:
            self.toast("La cámara mira el corte de canto: girala un poco para mover en 3D")
            return
        self.drag3d_inv = (j11 / det, -j01 / det, -j10 / det, j00 / det)
        self.drag3d_anchor = pos
        self.drag3d = True
        self.drag_mouse = True
        self.start_grab(silent=True)
        self.grab_undo = False

    def handle_dblclick(self, pos) -> bool:
        canv, prev, *_ = self.layout()
        for r, cmd, extra, _tip in reversed(self.buttons):
            if r.collidepoint(pos):
                if cmd == "selProf":
                    self.select_whole_profile(int(extra))
                    self.wrap_dialog()
                    return True
                if cmd == "selPath":
                    self.select_path(int(extra))
                    self.path_dialog()
                    return True
                return False
        if canv.collidepoint(pos):
            ph = self.hit_path(canv, *pos)
            if ph is not None:
                self.select_path(ph)
                self.path_dialog()
                return True
            hit = self.hit_pt(canv, *pos)
            pi = hit[0] if hit else self.hit_profile(canv, *pos)
            if pi is not None:
                self.select_whole_profile(pi)
                self.wrap_dialog()
                return True
        if prev.collidepoint(pos):
            h = self.hit_3d(pos)
            if h and h[0] == "path":
                self.select_path(h[1])
                self.path_dialog()
                return True
            if h and h[0] == "node":
                self.select_whole_profile(h[1])
                self.wrap_dialog()
                return True
        return False

    def request_quit(self) -> bool:
        """True when the window may close (asks about unsaved changes)."""
        if not getattr(self, "modified", False) or self.tk is None:
            return True
        ans = messagebox.askyesnocancel("Cerrar el creador de splines", "Hay cambios sin guardar.\n¿Guardar el .sli antes de cerrar?")
        if ans is None:
            return False
        if ans:
            self.save_sli()
            return not self.modified
        return True

    def end_mouse_drag(self) -> None:
        if self.drag_mouse:
            self.grab = False
            self.drag_mouse = False
        self.drag3d = False

    def cancel_modes(self) -> None:
        if self.grab:
            self.apply_move(0.0, 0.0, snap=False)
            if getattr(self, "grab_undo", False) and self.undo:
                self.undo.pop()
        if self.paste_place:
            self.paste_ghost = []
        self.pencil = self.marquee = self.grab = self.pencil_drag = self.marquee_drag = False
        self.path_place = self.paste_place = self.drag_mouse = self.drag3d = False
        self.path_resize = None

    def handle_key(self, e) -> None:
        ctrl = bool(e.mod & pygame.KMOD_CTRL)
        shift = bool(e.mod & pygame.KMOD_SHIFT)
        if e.key == pygame.K_F1:
            self.show_help = not self.show_help
        elif e.key == pygame.K_ESCAPE:
            if self.show_help:
                self.show_help = False
            else:
                self.cancel_modes()
        elif ctrl and e.key == pygame.K_a:
            self.select_all()
        elif ctrl and e.key == pygame.K_z:
            self.do_undo()
        elif ctrl and e.key == pygame.K_y:
            self.do_redo()
        elif ctrl and e.key == pygame.K_s:
            self.save_sli()
        elif ctrl and e.key == pygame.K_o:
            self.open_sli()
        elif ctrl and e.key == pygame.K_i:
            self.import_dialog()
        elif ctrl and e.key == pygame.K_n:
            self.new_dialog()
        elif ctrl and e.key == pygame.K_c:
            self.clipboard_profiles = []
            for pi in self.mirror_targets():
                if 0 <= pi < len(self.d.profiles):
                    self.clipboard_profiles.append(copy.deepcopy(self.d.profiles[pi]))
            if self.clipboard_profiles:
                self.toast(f"Copiados {len(self.clipboard_profiles)} perfiles (Ctrl+V para pegarlos)")
        elif ctrl and e.key == pygame.K_v:
            if self.clipboard_profiles:
                self.paste_ghost = [copy.deepcopy(s) for s in self.clipboard_profiles]
                xs = [p.x for s in self.paste_ghost for p in s]
                self.paste_anchor_x = sum(xs) / len(xs) if xs else 0.0
                zs = [p.z for s in self.paste_ghost for p in s]
                self.paste_anchor_z = sum(zs) / len(zs) if zs else 0.0
                self.paste_place = True
                self.pencil = self.marquee = self.path_place = False
        elif e.key == pygame.K_a and not ctrl:
            self.cmd("marquee")
        elif e.key == pygame.K_g and not ctrl:
            self.start_grab()
        elif e.key in (pygame.K_DELETE, pygame.K_BACKSPACE):
            self.del_pt()
        elif e.key in (pygame.K_LEFT, pygame.K_RIGHT, pygame.K_UP, pygame.K_DOWN):
            dx, dz = {pygame.K_LEFT: (-1, 0), pygame.K_RIGHT: (1, 0), pygame.K_UP: (0, 1), pygame.K_DOWN: (0, -1)}[e.key]
            self.nudge_selection(dx, dz, new_stroke=True, mult=10.0 if shift else 1.0)

    def step(self) -> bool:
        """One frame: events, then draw. False when the window should close."""
        canv, prev, *_ = self.layout()
        running = True
        drops: list[Path] = []
        for e in pygame.event.get():
            if e.type == pygame.QUIT:
                if self.request_quit():
                    running = False
            elif e.type == pygame.VIDEORESIZE:
                self.screen = pygame.display.get_surface()
                self.dirty3d = True
            elif e.type == pygame.DROPFILE:
                drops.append(Path(e.file))
            elif e.type == pygame.KEYDOWN:
                self.handle_key(e)
            elif e.type == pygame.MOUSEWHEEL:
                pos = pygame.mouse.get_pos()
                _, _, side_r, _ = self.layout()
                if side_r.collidepoint(pos):
                    self.side_scroll = max(0, min(self.side_max_scroll, self.side_scroll - e.y * 28))
                elif canv.collidepoint(pos):
                    wx, wz = self.view.s2w(canv, *pos)
                    self.view.scale *= 1.12 ** e.y
                    self.view.scale = max(2.0, min(4000.0, self.view.scale))
                    nx, nz = self.view.s2w(canv, *pos)  # zoom towards the mouse
                    self.view.pan_x += wx - nx
                    self.view.pan_z += wz - nz
                elif prev.collidepoint(pos):
                    self.cam.radius = max(1.0, min(120.0, self.cam.radius * (0.9 ** e.y)))
                    self.dirty3d = True
            elif e.type == pygame.MOUSEBUTTONDOWN:
                if e.button == 1:
                    now = pygame.time.get_ticks()
                    last_t, last_p = getattr(self, "_last_click", (-9999, (0, 0)))
                    dbl = now - last_t < 400 and abs(e.pos[0] - last_p[0]) < 6 and abs(e.pos[1] - last_p[1]) < 6
                    self._last_click = (now, e.pos)
                    if dbl and not self.grab and self.handle_dblclick(e.pos):
                        self._last_click = (-9999, (0, 0))
                        self.end_mouse_drag()
                        continue
                    self.handle_click(e.pos, canv, prev)
                elif e.button in (2, 3):
                    if canv.collidepoint(e.pos) and e.button == 2:
                        self.panning = True
                    elif prev.collidepoint(e.pos):
                        self.pan3d = True
            elif e.type == pygame.MOUSEBUTTONUP:
                if e.button == 1:
                    if self.pencil_drag:
                        self.pencil_drag = False
                        if abs(self.px1 - self.px0) + abs(self.pz1 - self.pz0) > 1e-4:
                            self.push_undo()
                            self.add_profile_strip(self.px0, self.pz0, self.px1, self.pz1)
                            self.dirty3d = True
                    if self.marquee_drag:
                        self.marquee_drag = False
                        self.finish_marquee(canv, getattr(self, "marquee_additive", False))
                        self.marquee_additive = False
                    self.end_mouse_drag()
                    self.path_resize = None
                    self.path_drag = False
                    self.orbit = False
                    self.nudge_active = None
                if e.button in (2, 3):
                    self.panning = False
                    self.pan3d = False
            elif e.type == pygame.MOUSEMOTION:
                self.last_mouse = e.pos
                self.update_hover(e.pos)
                dx, dy = e.rel
                if self.panning:
                    self.view.pan_x -= dx / self.view.scale
                    self.view.pan_z += dy / self.view.scale
                if self.orbit:
                    self.cam.theta += dx * 0.01
                    self.cam.phi = max(0.05, min(math.pi - 0.05, self.cam.phi - dy * 0.01))
                    self.dirty3d = True
                if self.pan3d:
                    self.cam.pan(dx, dy, prev.h)
                    self.dirty3d = True
                if self.pencil_drag:
                    wx, wz = self.view.s2w(canv, e.pos[0], e.pos[1])
                    self.px1 = self.snap_pencil(wx)
                    self.pz1 = self.snap_pencil(wz)
                if self.marquee_drag:
                    self.mx1, self.my1 = e.pos
                if self.path_resize and self.d.paths:
                    i, _side = self.path_resize
                    if i < len(self.d.paths):
                        wx, _ = self.view.s2w(canv, e.pos[0], e.pos[1])
                        p = self.d.paths[i]
                        p.width = max(0.05, self.snap(2.0 * abs(wx - p.lateral)))
                        self.dirty3d = True
                if self.drag3d and self.grab:
                    if not self.grab_undo:
                        if math.hypot(e.pos[0] - self.drag3d_anchor[0], e.pos[1] - self.drag3d_anchor[1]) < 3:
                            continue
                        self.push_undo()
                        self.grab_undo = True
                    sx = e.pos[0] - self.drag3d_anchor[0]
                    sy = e.pos[1] - self.drag3d_anchor[1]
                    a, b, c, d = self.drag3d_inv
                    self.apply_move(a * sx + b * sy, c * sx + d * sy)
                elif self.grab and canv.collidepoint(e.pos):
                    wx, wz = self.view.s2w(canv, e.pos[0], e.pos[1])
                    if not self.grab_origin:
                        self.grab_ax, self.grab_az = wx, wz
                        self.grab_origin = True
                        self.grab_undo = False
                    if not self.grab_undo:
                        if self.drag_mouse and math.hypot(e.pos[0] - self.drag_from[0], e.pos[1] - self.drag_from[1]) < 3:
                            continue
                        self.push_undo()
                        self.grab_undo = True
                    self.apply_move(wx - self.grab_ax, wz - self.grab_az)
        if drops:
            slis = [p for p in drops if p.suffix.lower() == ".sli"]
            imgs = [p for p in drops if p.suffix.lower() in (".bmp", ".tga", ".png", ".jpg", ".jpeg", ".dds")]
            if slis:
                self.import_sli_files(slis)
            for p in imgs:
                self.add_texture_file(p)
        self.tick_nudge_hold()
        self.draw()
        pygame.display.flip()
        if self.gl_state == "pending":
            self.gl = try_create()
            self.gl_state = "ready" if self.gl else "failed"
            self.dirty3d = True
        return running

    def run(self) -> int:
        while self.step():
            self.clock.tick(60)
        self.save_opts_now()
        pygame.quit()
        return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--omsi", type=Path, default=Path(r"F:\SteamLibrary\steamapps\common\OMSI 2"))
    ap.add_argument("--sli", "--open", dest="sli", type=Path, default=None)
    ap.add_argument("sli_pos", nargs="?", type=Path)
    ap.add_argument("--status-file", type=Path, default=None)
    args = ap.parse_args(argv)
    print("Spline creator Python. Deps: py -3 -m pip install pygame moderngl Pillow")
    return App(args.omsi, args.sli or args.sli_pos, args.status_file).run()


if __name__ == "__main__":
    raise SystemExit(main())

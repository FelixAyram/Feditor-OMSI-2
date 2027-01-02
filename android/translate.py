#!/usr/bin/env python3
"""Writes the strings of the other languages from the English ones, with Google Translate (the author's choice).

    python3 android/translate.py [--all] [language ...]

Only what is new is asked for; --all asks for everything again. A string somebody corrected by hand stays as it is unless
--all is given. English and Spanish are written by hand. Nothing but the texts of the app is sent.
"""
import json, pathlib, re, sys, time, urllib.parse, urllib.request
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

MARK = r"%(?:\d\$[.\d]*[a-z]|%)"
RES = pathlib.Path(__file__).parent / "app/res"
LANGS = {"cs": "cs", "de": "de", "fr": "fr", "hu": "hu", "it": "it", "ja": "ja", "ko": "ko", "lb": "lb", "nl": "nl", "pl": "pl", "pt": "pt", "ro": "ro", "ru": "ru", "tr": "tr", "uk": "uk", "zh": "zh-CN"}
# words that alone say too little
CLEARER = {
    "board": "Dashboard", "doors_release": "Release the doors", "doors_all": "All doors", "gear_d": "Forward", "gear_n": "Neutral", "driver_light": "Driver's light",
    "lights": "Headlights", "ticket": "Bus ticket", "hazards": "Hazard lights", "late": "%1$d min late", "center": "Look ahead", "tab_trip": "Journey", "tab_drive": "Controls", "tab_image": "Image",
    "other_view": "Next camera", "gas": "Accelerate", "horn": "Horn", "drive": "Drive the bus", "tiles": "%1$d map tiles", "look": "View",
    "addon": "Additional content", "up": "Move up", "down": "Move down", "raise": "Make higher", "lower": "Make lower", "smooth": "Smooth out", "level": "Make flat", "copy": "Make a copy",
    "recover": "Restore", "new_stops": "%1$d bus stops", "trip_text": "%1$s → %2$s, %3$d bus stops", "new_number": "Bus line", "new_name_line": "Bus line %1$s %2$s", "gear_up": "Shift up", "gear_down": "Shift down",
    "other_keys": "Other buttons", "search_key": "Search for a button of this bus", "press_engine": "Press the engine button to start", "set_sign": "Destination display", "set_paint": "Paint scheme", "usual": "Standard paint scheme",
    "gear_r": "Reverse gear", "by_quality": "According to the picture quality", "new_tiles": "Maximum number of tiles (300 m each)", "set_fps": "Maximum frames per second", "new_place_text": "The streets around a place, without a bus line.",
    "set_home": "Inside the bus, the camera looks ahead again by itself", "first_stop": "At the first bus stop", "check": "See which files are missing", "donate_title": "Feditor is free, and we make it together, all of us", "draft_text": "Feditor saved them when the app was closed.",
}


def read(path):
    if not path.exists():
        return {}
    return {e.get("name"): "".join(e.itertext()) for e in ET.parse(path).getroot()}


def ask(text, lang):
    u = "https://translate.googleapis.com/translate_a/single?" + urllib.parse.urlencode({"client": "gtx", "sl": "en", "tl": lang, "dt": "t", "q": text})
    for i in range(6):
        try:
            with urllib.request.urlopen(u, timeout=30) as r:
                return "".join(p[0] for p in json.load(r)[0] if p[0])
        except OSError:
            time.sleep(20 * (i + 1))  # (too many questions: it is asked to wait)
    raise RuntimeError("no answer for " + lang)


def marks(s):
    return sorted(re.findall(MARK, s))


def many(texts, lang):
    """Few questions with many lines each: the service is a courtesy. The places of the numbers go as {1} and come back as they were."""
    lines = [(i, j, l) for i, t in enumerate(texts) for j, l in enumerate(t.split("\\n"))]
    done = {(i, j): l for i, j, l in lines if not re.search("[A-Za-z]{2}", re.sub(r"%\d\$\S*", "", l))}
    for form in ("{%d}", "#%d#", "[%d]"):
        left = [x for x in lines if x[:2] not in done]
        while left:
            part, size = [], 0
            while left and size + len(left[0][2]) < 1500 and len(part) < 45:
                size += len(left[0][2]) + 1
                part.append(left.pop(0))
            q = []
            for _, _, l in part:
                for n, k in enumerate(re.findall(MARK, l)):
                    l = l.replace(k, form % (n + 1), 1)
                q.append(l.replace("\\'", "'"))
            r = ask("\n".join(q), lang).split("\n")
            time.sleep(2)
            if len(r) != len(part):
                continue
            for (i, j, l), t in zip(part, r):
                for n, k in enumerate(re.findall(MARK, l)):
                    t = re.sub(re.escape(form % (n + 1)).replace(r"\{", r"\{\s*").replace(r"\}", r"\s*\}"), lambda _: k, t)
                if marks(t) == marks(l):
                    done[i, j] = t.strip().replace("\u200b", "").replace("\\", "").replace("'", "\\'").replace('"', '\\"')
    return [None if any((i, j) not in done for j in range(t.count("\\n") + 1)) else "\\n".join(done[i, j] for j in range(t.count("\\n") + 1)) for i, t in enumerate(texts)]


def main():
    args = sys.argv[1:]
    every = "--all" in args
    want = [a for a in args if a != "--all"] or list(LANGS)
    en = read(RES / "values/strings.xml")
    for folder in want:
        path = RES / f"values-{folder}/strings.xml"
        old = {} if every else read(path)
        new = [k for k in en if k not in old]
        got = dict(zip(new, many([CLEARER.get(k, en[k]) for k in new], LANGS[folder])))
        bad = [k for k, v in got.items() if v is None]
        path.parent.mkdir(exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write('<?xml version="1.0" encoding="utf-8"?>\n<!-- Machine translation (Google Translate) by android/translate.py; corrections are welcome and stay -->\n<resources>\n')
            for k in en:
                v = old.get(k) or got.get(k)
                if v:
                    f.write(f'    <string name="{k}">{escape(v)}</string>\n')
            f.write("</resources>\n")
        print(folder, len(new), "new", "left in English: " + ", ".join(bad) if bad else "")


main()

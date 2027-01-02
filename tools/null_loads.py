#!/usr/bin/env python3
"""Pointers a loader gave (load_sco, load_sli_shared, st_find...) that are used without having been looked at.

A .sco or .sli that is missing, or that cannot be read, gives a null one: reading through it closes the editor (reading
at 0x10 when it is a spline's definition that is copied). Run from the repository:  python3 tools/null_loads.py
Ends with 1 and the lines when there is one.
"""
import pathlib
import re
import sys

CALLS = r"load_sco|peek_sco|load_sli_shared|load_sli|load_mapped|st_find"
# tests, and the game's other converters, made elsewhere
LEFT = ("/test/", "_test.inc.cpp", "/beamng", "/ets2", "/proton")

root = pathlib.Path(__file__).resolve().parent.parent
found = []
for f in sorted((root / "src").rglob("*.cpp")):
    name = "/" + f.relative_to(root).as_posix()
    if any(k in name for k in LEFT):
        continue
    lines = f.read_text(encoding="utf-8", errors="replace").split("\n")
    for i, line in enumerate(lines):
        m = re.search(r"auto\s*[*&]?\s*(\w+)\s*=\s*(?:\w+::)*(?:%s)\(" % CALLS, line)
        if not m or re.search(r"(if|while) \((const )?auto", line):
            continue
        v = m.group(1)
        looked = re.compile(r"!\s*%s\b|\b%s\s*(\?|&&|\)|==|!=)|\(%s \|\|" % (v, v, v))
        used = re.compile(r"\b%s->|\*%s\b" % (v, v))
        for j in range(i, min(i + 12, len(lines))):
            s = lines[j] if j > i else line[m.end():]
            if looked.search(s):
                break
            if used.search(s):
                found.append("%s:%d: %s" % (name[1:], j + 1, s.strip()[:150]))
                break
print("\n".join(found) or "ok: every pointer is looked at before it is used")
sys.exit(1 if found else 0)

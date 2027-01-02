#!/usr/bin/env python3
"""What the app's classes call that the oldest Android it is for does not have.

    python3 android/tests/old_android.py <folder of .class files> <api-versions.xml> <oldest API> [known, known...]

What is used behind a look at the phone's version is listed in KNOWN.
"""
import pathlib, re, subprocess, sys
import xml.etree.ElementTree as ET

KNOWN = """
android/content/Context.checkSelfPermission android/app/Activity.requestPermissions android/os/Environment.isExternalStorageManager
android/widget/TextView.setAutoSizeTextTypeUniformWithConfiguration android/view/WindowInsets.getDisplayCutout android/view/DisplayCutout.
android/provider/MediaStore$Downloads. java/lang/invoke/ java/lang/Throwable.addSuppressed
""".split()


def main():
    classes, versions, least = pathlib.Path(sys.argv[1]), sys.argv[2], int(sys.argv[3])
    api = {}
    for c in ET.parse(versions).getroot().iter("class"):
        since = int(c.get("since", "1").split(".")[0])
        api[c.get("name")] = (since, [e.get("name") for e in c if e.tag in ("extends", "implements")],
                              {e.get("name"): int(e.get("since", str(since)).split(".")[0]) for e in c if e.tag in ("method", "field")})

    def since(cls, member):
        if cls not in api:
            return None
        s, up, own = api[cls]
        if member in own:
            return max(s, own[member])
        v = [x for x in (since(u, member) for u in up) if x]
        return max(s, min(v)) if v else None

    files = [str(f) for f in classes.rglob("*.class")]
    out = subprocess.run(["javap", "-c", "-p", *files], capture_output=True, text=True, check=True).stdout
    mine = {str(f.relative_to(classes))[:-6] for f in classes.rglob("*.class")}
    bad = {}
    now = ""
    for line in out.splitlines():
        m = re.match(r"(?:\w+ )*(?:class|interface) (\S+)", line)
        if m:
            now = m[1]
        m = re.search(r"// (?:Interface)?(?:Method|Field) (?:([\w/$]+)\.)?\"?([\w$<>]+)\"?:(\S+)", line)
        if m and m[1] and m[1] not in mine:
            cls, name, sig = m[1], m[2], m[3]
            s = since(cls, name + sig if sig.startswith("(") else name)
            if s is None and sig.startswith("("): # (a narrower result than the one listed)
                s = None
            if s and s > least and not any(f"{cls}.{name}".startswith(k) for k in KNOWN):
                bad.setdefault(f"{cls}.{name}{sig} (API {s})", set()).add(now.split(".")[-1])
    for k in sorted(bad):
        print(k, "in", ", ".join(sorted(bad[k])))
    print(f"{len(files)} classes, {len(bad)} calls newer than API {least}")
    return bool(bad)


sys.exit(main())

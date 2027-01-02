"""Translates the texts of the interface that have no translation yet with the page of Google Translate.

    python tools/traducir.py            looks for them in the source, translates them and writes them in
    python tools/traducir.py --ver      only lists them
    python tools/traducir.py --otra URL another page that answers like translate.google.com/m

The texts are the Spanish ones of tr_lit("..."). They go through English, which is the key of the other languages
(include/ui/i18n_lit_gen.inc, src/ui/detail/i18n_*.inc). A translation that loses a %d or a line break is asked for again with
English as its source and, if it still does, left out and told. Google turns away most servers (429): run it at home.
"""
import glob, html, os, re, sys, time, urllib.error, urllib.parse, urllib.request

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
LANGS = {k: k for k in "de fr pt ru it pl uk cs tr hu ko ja nl ro lb".split()} | {"zh": "zh-CN"}
PAGE = "https://translate.google.com/m"
STR = r'"((?:[^"\\]|\\.)*)"'
HOLES = re.compile(r"%[-+ #0-9.]*(?:hh|h|ll|l|z)?[a-zA-Z%]|\\n")


def read(p):
    with open(os.path.join(ROOT, p), encoding="utf-8", errors="replace", newline="") as f:
        return f.read()


def missing():
    known = "".join(read(p) for p in ("include/ui/i18n_lit_gen.inc", "src/ui/i18n_lit.cpp", "src/ui/i18n_more.cpp"))
    out = []
    for pat in ("src/**/*.cpp", "src/**/*.inc*", "include/**/*.hpp"):
        for f in sorted(glob.glob(os.path.join(ROOT, pat), recursive=True)):
            for m in re.finditer(r"(?<!\w)tr_lit\(\s*((?:" + STR + r"\s*)+)", read(os.path.relpath(f, ROOT))):
                t = "".join(re.findall(STR, m.group(1)))
                if t and t not in out and '{"' + t + '", ' not in known:
                    out.append(t)
    return out


def ask(text, source, target):
    """One text, as it stands between the quotes of the source."""
    plain = text.replace('\\"', '"').replace("\\n", "\n")
    url = PAGE + "?" + urllib.parse.urlencode({"sl": source, "tl": target, "hl": "en", "q": plain})
    for wait in (0, 5, 20):
        time.sleep(wait + 0.4)
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"}), timeout=30) as r:
                m = re.search(r'class="result-container">(.*?)</div>', r.read().decode("utf-8"), re.S)
            if m:
                got = html.unescape(re.sub(r"<br\s*/?>", "\n", m.group(1))).strip()
                return got.replace("\\", "\\\\").replace('"', '\\"').replace("\r", "").replace("\n", "\\n")
        except urllib.error.HTTPError as e:
            if e.code == 429:
                sys.exit("Google Translate no atiende a esta computadora (429). Probá más tarde o desde otra conexión.")
        except OSError:
            pass
    return None


def whole(a, b):
    return b is not None and b != "" and HOLES.findall(a) == HOLES.findall(b)


def append(path, lines):
    have = read(path)
    nl = "\r\n" if "\r\n" in have else "\n"
    new = "".join(l + nl for l in lines if l.split('", "')[0] + '", ' not in have)
    with open(os.path.join(ROOT, path), "a", encoding="utf-8", newline="") as f:
        f.write(("" if have.endswith("\n") else nl) + new if new else "")


def main():
    global PAGE
    if "--otra" in sys.argv:
        PAGE = sys.argv[sys.argv.index("--otra") + 1]
    texts = missing()
    if "--ver" in sys.argv:
        print("\n".join(texts) or "Nada sin traducir.")
        return
    left = []
    for n, es in enumerate(texts, 1):
        print(f"{n}/{len(texts)} {es[:70]}")
        en = ask(es, "es", "en")
        if not whole(es, en):
            left.append(("en", es))
            continue
        for lang, code in LANGS.items():
            t = ask(es, "es", code)
            if not whole(es, t):
                t = ask(en, "en", code)
            if whole(es, t):
                append(f"src/ui/detail/i18n_{lang}.inc", [f'{{"{en}", "{t}"}},'])
            else:
                left.append((lang, es))
        # (last: a text cut short by a lost connection is looked for again)
        append("include/ui/i18n_lit_gen.inc", [f'{{"{es}", "{es}", "{en}"}},'])
    for lang, es in left:
        print(f"FALTA {lang}: {es}")


if __name__ == "__main__":
    main()

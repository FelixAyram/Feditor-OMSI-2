#!/usr/bin/env python3
"""Writes the strings of the other languages from the English ones, with Google Translate (the author's choice).

    python3 android/translate.py [--all] [language ...]

Only what is new is asked for; --all asks for everything again. A string somebody corrected by hand stays as it is unless
--all is given. English and Spanish are written by hand. Nothing but the texts of the app is sent.
"""
import json, pathlib, re, sys, time, urllib.parse, urllib.request
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

MARK = r"%(?:\d\$[.\d]*[a-z]|%)|Feditor_backup|Download/Feditor|Feditor|Proton Bus|OMSI 2|OpenStreetMap|openOMSI|Android|FelixAyram"  # (the names, too)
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
    "join_type": "Those two ends are of different kinds, for instance a road and a sidewalk.", "join_second": "Now tap the other end: the street between them is made automatically.", "join_aa": "Connect (AA)",
    "keys": "Buttons", "fold": "Minimize", "unfold": "Expand", "layout_reset": "Restore the original layout", "layout_hide": "Hide", "layout_show": "Show", "all_lines": "All lines", "fill": "Fill the gap", "crossings": "Road junctions",
    "cross_plain": "Road junction", "cross_round": "Roundabout", "cross_zebra": "Zebra crossings", "cross_islands": "Traffic islands", "cross_arrows": "Arrows painted on the road", "cross_box": "Yellow grid painted on the road", "cross_raised": "Raised zebra crossings", "cross_slip": "Separate turning lanes",
    "cross_walks": "Sidewalks", "cross_corner": "Corner radius", "cross_lanes": "Traffic lanes", "tab_entries": "Entry points", "snap": "Magnet: join streets and junctions, put objects on the lanes", "keep": "Keep",
    "cross_hint": "Tap the place where streets meet or cross to make a road junction there. Tap a junction made here to change it.", "cross_no_streets": "No streets meet there. Draw at least two streets that cross, or three that end close together.",
    "set_home": "Inside the bus, the camera looks ahead again by itself", "first_stop": "At the first bus stop", "check": "See which files are missing", "donate_title": "Feditor is free, and we make it together, all of us", "draft_text": "Feditor saved them when the app was closed.",
}


# and those a machine keeps getting wrong, by hand: cs de fr hu it ja ko lb nl pl pt ro ru tr uk zh
HAND = {
    "horn": "Klakson|Hupe|Klaxon|Kürt|Clacson|クラクション|경적|Hup|Claxon|Klakson|Buzina|Claxon|Сигнал|Korna|Сигнал|喇叭",
    "blink_left": "Vlevo|Links|Gauche|Balra|Sinistra|左|왼쪽|Lénks|Links|W lewo|Esquerda|Stânga|Влево|Sol|Ліворуч|左",
    "blink_right": "Vpravo|Rechts|Droite|Jobbra|Destra|右|오른쪽|Riets|Rechts|W prawo|Direita|Dreapta|Вправо|Sağ|Праворуч|右",
    "steer_left": "Zatočit vlevo|Nach links lenken|Tourner à gauche|Kormányzás balra|Sterza a sinistra|左にハンドルを切る|왼쪽으로 조향|No lénks lenken|Naar links sturen|Skręć w lewo|Virar à esquerda|Virează la stânga|Повернуть влево|Sola dön|Повернути ліворуч|向左转",
    "steer_right": "Zatočit vpravo|Nach rechts lenken|Tourner à droite|Kormányzás jobbra|Sterza a destra|右にハンドルを切る|오른쪽으로 조향|No riets lenken|Naar rechts sturen|Skręć w prawo|Virar à direita|Virează la dreapta|Повернуть вправо|Sağa dön|Повернути праворуч|向右转",
    "back": "Zpět|Zurück|Retour|Vissza|Indietro|戻る|뒤로|Zréck|Terug|Wstecz|Voltar|Înapoi|Назад|Geri|Назад|返回",
    "cancel": "Zrušit|Abbrechen|Annuler|Mégse|Annulla|キャンセル|취소|Ofbriechen|Annuleren|Anuluj|Cancelar|Anulare|Отмена|İptal|Скасувати|取消",
    "go_on": "Pokračovat|Weiter|Continuer|Folytatás|Continua|続ける|계속|Weider|Doorgaan|Kontynuuj|Continuar|Continuă|Продолжить|Devam et|Продовжити|继续",
    "change": "Změnit|Ändern|Changer|Módosítás|Cambia|変更|변경|Änneren|Wijzigen|Zmień|Alterar|Schimbă|Изменить|Değiştir|Змінити|更改",
    "more": "Více|Mehr|Plus|Több|Altro|その他|더 보기|Méi|Meer|Więcej|Mais|Mai mult|Ещё|Daha fazla|Більше|更多",
    "up": "Zvednout|Anheben|Monter|Emelés|Alza|上げる|올리기|Hiewen|Omhoog|Podnieś|Subir|Ridică|Поднять|Yükselt|Підняти|升高",
    "down": "Snížit|Absenken|Baisser|Süllyesztés|Abbassa|下げる|내리기|Erofsetzen|Omlaag|Obniż|Baixar|Coboară|Опустить|Alçalt|Опустити|降低",
    "raise": "Zvednout|Anheben|Monter|Emelés|Alza|上げる|올리기|Hiewen|Omhoog|Podnieś|Subir|Ridică|Поднять|Yükselt|Підняти|升高",
    "lower": "Snížit|Absenken|Baisser|Süllyesztés|Abbassa|下げる|내리기|Erofsetzen|Omlaag|Obniż|Baixar|Coboară|Опустить|Alçalt|Опустити|降低",
    "level": "Srovnat|Ebnen|Aplanir|Egyengetés|Livella|平らにする|평평하게|Aplangen|Vlak maken|Wyrównaj|Nivelar|Nivelează|Выровнять|Düzle|Вирівняти|整平",
    "smooth": "Vyhladit|Glätten|Lisser|Simítás|Smussa|なめらかにする|부드럽게|Glätten|Gladmaken|Wygładź|Suavizar|Netezește|Сгладить|Yumuşat|Згладити|平滑",
    "copy": "Duplikovat|Duplizieren|Dupliquer|Másolat|Duplica|複製|복제|Duplizéieren|Dupliceren|Duplikuj|Duplicar|Duplică|Дублировать|Çoğalt|Дублювати|复制",
    "turn": "Otočit|Drehen|Tourner|Forgatás|Ruota|回転|회전|Dréien|Draaien|Obróć|Girar|Rotește|Повернуть|Döndür|Повернути|旋转",
    "go_to": "Vystředit|Zentrieren|Centrer|Középre|Centra|中央に表示|가운데로|Zentréieren|Centreren|Wyśrodkuj|Centralizar|Centrează|В центр|Ortala|До центру|居中",
    "gear_up": "Vyšší stupeň|Hochschalten|Rapport +|Felváltás|Marcia su|シフトアップ|기어 올림|Eropschalten|Opschakelen|Wyższy bieg|Subir marcha|Treaptă sus|Передача +|Vites artır|Передача +|升档",
    "gear_down": "Nižší stupeň|Herunterschalten|Rapport −|Visszaváltás|Marcia giù|シフトダウン|기어 내림|Erofschalten|Terugschakelen|Niższy bieg|Reduzir marcha|Treaptă jos|Передача −|Vites düşür|Передача −|降档",
    "doors_release": "Uvolnit dveře|Türfreigabe|Libérer portes|Ajtóengedély|Sblocca porte|ドア解放|문 개방 허용|Dieren fräi|Deurvrijgave|Zwolnij drzwi|Liberar portas|Eliberare uși|Разблок. двери|Kapı serbest|Розблок. двері|释放车门",
    "driver_light": "Světlo řidiče|Fahrerlicht|Lumière chauffeur|Vezetőfény|Luce autista|運転席灯|운전석 조명|Chaufferluucht|Bestuurderslicht|Światło kierowcy|Luz do motorista|Lumină șofer|Свет водителя|Şoför ışığı|Світло водія|驾驶室灯",
    "high_beam": "Dálková|Fernlicht|Feux de route|Távfény|Abbaglianti|ハイビーム|상향등|Fernliicht|Grootlicht|Światła drogowe|Farol alto|Fază lungă|Дальний свет|Uzun far|Дальнє світло|远光灯",
    "side_lights": "Obrysová|Standlicht|Feux de position|Helyzetfény|Luci di posizione|車幅灯|차폭등|Standliicht|Stadslicht|Pozycyjne|Luzes de posição|Lumini de poziție|Габариты|Park lambası|Габарити|示宽灯",
    "hazards": "Výstražná|Warnblinker|Feux de détresse|Vészvillogó|Quattro frecce|ハザード|비상등|Warnblénker|Alarmlichten|Awaryjne|Pisca-alerta|Avarie|Аварийка|Dörtlüler|Аварійка|双闪",
    "center": "Dopředu|Nach vorn|Devant|Előre|Avanti|正面|정면|No vir|Vooruit|Na wprost|Em frente|Înainte|Прямо|İleri bak|Прямо|看前方",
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
                print(lang, len(part), "sent,", len(r), "came back", flush=True)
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
        old.update({k: v.split("|")[sorted(LANGS).index(folder)] for k, v in HAND.items()})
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

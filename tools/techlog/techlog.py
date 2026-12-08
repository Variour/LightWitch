#!/usr/bin/env python3
"""Forecast per use case from the hub's technical log (docs/techlog.md).

Reads the hub's /technik/*.csv files and prints per device the mean
battery current per mode, the learned capacity, and for each use case how
much of a full charge it takes with the store and the event charge target.

    python3 tools/techlog/techlog.py /Volumes/HUB/technik/*.csv
"""
import csv
import sys
from collections import defaultdict

# Modes as the forecast uses them, from the log's "Modus" words.
MODES = {
    "runde": "Sitzung, Runde offen",
    "sitzung": "Sitzung, zwischen Runden",
    "sitzung_gedimmt": "Sitzung, gedimmt",
    "aussen": "ohne Sitzung",
    "aussen_gedimmt": "ohne Sitzung, gedimmt",
    "ruhe": "Ruhe (Standby)",
}

# mA until the log has a value, at 4 % brightness (analysis 2026-12-08,
# data sheets, not measured). Between rounds counts like an open round.
DEFAULT_MA = {
    "runde": 167.5,
    "sitzung": 167.5,
    "sitzung_gedimmt": 147.1,
    "aussen": 114.6,
    "aussen_gedimmt": 107.8,
    "ruhe": 58.8,
}
SLEEP_MA = 0.26  # deep sleep, sends no reports
DEFAULT_CAP_MAH = 4500  # src/display/HubEnergy.h kDefaultCapMah
STORE_SHARE = 0.80  # store target (4.05 V) against event (4.20 V)
MIN_SPAN_S = 600  # a device's mode mean counts from this many seconds on

CASES = [
    ("Quizabend: 1 h Vorlauf, 4 h Quiz", [("aussen", 1), ("runde", 4)]),
    ("Workshop-Tag: 3 h Runden, 6 h gedimmt", [("runde", 3), ("sitzung_gedimmt", 6)]),
    (
        "Zwei Workshop-Tage ohne Laden, Nacht an",
        [("runde", 3), ("sitzung_gedimmt", 6), ("aussen_gedimmt", 8), ("schlaf", 4),
         ("runde", 3), ("sitzung_gedimmt", 6)],
    ),
]


def mode_of(words):
    w = set(words.split())
    if "USB" in w or "USB-Daten" in w:
        return None  # the charger feeds the device
    if "Ruhe" in w:
        return "ruhe"
    session = "Runde" in w or "Sitzung" in w
    if "Runde" in w:
        return "runde"
    if session:
        return "sitzung_gedimmt" if "gedimmt" in w else "sitzung"
    return "aussen_gedimmt" if "gedimmt" in w else "aussen"


def num(s):
    try:
        return float(s.replace(",", "."))
    except (AttributeError, ValueError):
        return None


def read(paths):
    # per device: mode -> [mA * s, s]; capacity; name
    dev = defaultdict(lambda: {"sum": defaultdict(lambda: [0.0, 0.0]), "cap": None,
                               "name": "", "levels": set()})
    for path in paths:
        with open(path, encoding="utf-8-sig", newline="") as f:
            for row in csv.DictReader(f, delimiter=";"):
                if row.get("Art") != "messung":
                    continue
                mac = row.get("MAC") or ""
                if not mac:
                    continue
                d = dev[mac]
                d["name"] = row.get("Gerät") or d["name"]
                cap = num(row.get("Kapazität mAh"))
                if cap:
                    d["cap"] = cap
                ma, span = num(row.get("Strom mA")), num(row.get("Spanne s"))
                mode = mode_of(row.get("Modus") or "")
                if mode is None or ma is None or not span or ma > 0:
                    continue
                d["sum"][mode][0] += -ma * span
                d["sum"][mode][1] += span
                lvl = num(row.get("Helligkeit"))
                if lvl is not None:
                    d["levels"].add(int(lvl))
    return dev


def means(dev):
    fleet = defaultdict(lambda: [0.0, 0.0])
    for d in dev.values():
        d["ma"] = {}
        for mode, (mas, s) in d["sum"].items():
            fleet[mode][0] += mas
            fleet[mode][1] += s
            if s >= MIN_SPAN_S:
                d["ma"][mode] = mas / s
    return {m: v[0] / v[1] for m, v in fleet.items() if v[1] >= MIN_SPAN_S}


def need_mah(parts, ma):
    return sum((SLEEP_MA if m == "schlaf" else ma[m]) * h for m, h in parts)


def verdict(mah, cap):
    event, store = cap, cap * STORE_SHARE
    if mah <= store:
        return f"store reicht ({100 * mah / store:.0f} % der Ladung)"
    if mah <= event:
        return f"event nötig ({100 * mah / event:.0f} % der Ladung)"
    return f"reicht nicht ({100 * mah / event:.0f} % einer vollen Ladung)"


def main(paths):
    if not paths:
        print(__doc__.strip())
        return 1
    dev = read(paths)
    fleet = means(dev)
    print("Flotte, mittlerer Strom je Modus (mA):")
    for m, label in MODES.items():
        src = f"{fleet[m]:.0f}" if m in fleet else f"{DEFAULT_MA[m]:.0f} (Annahme)"
        print(f"  {label:28s} {src}")
    for mac, d in sorted(dev.items(), key=lambda kv: kv[1]["name"]):
        ma = {m: d["ma"].get(m, fleet.get(m, DEFAULT_MA[m])) for m in MODES}
        cap = d["cap"] or DEFAULT_CAP_MAH
        print()
        print(f"{d['name'] or mac} ({mac})")
        print(f"  Kapazität {cap:.0f} mAh" + ("" if d["cap"] else " (noch nicht gelernt)"))
        if d["levels"]:
            print(f"  Helligkeit im Log: {', '.join(str(x) for x in sorted(d['levels']))} von 255")
        for m, label in MODES.items():
            own = d["ma"].get(m)
            if own is not None:
                print(f"  {label:28s} {own:.0f} mA")
        for name, parts in CASES:
            mah = need_mah(parts, ma)
            print(f"  {name}: {mah:.0f} mAh, {verdict(mah, cap)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

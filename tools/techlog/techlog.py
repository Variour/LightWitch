#!/usr/bin/env python3
"""Forecast per use case from the hub's technical log (docs/techlog.md).

Reads the hub's /technik/*.csv files and prints per device the mean
battery current per mode, the learned capacity, and for each use case how
much of a full charge it takes with the store and the event charge target,
and how often it lost its way to the hub, restarted and called for help.
With --ereignisse it prints every event in the order it happened, the
buzzers' own event memories among them.

    python3 tools/techlog/techlog.py /Volumes/HUB/technik/*.csv
    python3 tools/techlog/techlog.py --ereignisse /Volumes/HUB/technik/*.csv
"""
import csv
import os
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


# The columns at the end of the minute rows (firmware with an event memory).
RADIO = ("Verloren", "Wegwechsel")
# The events counted per device, and how the overview names them.
COUNTED = {"neustart": "Neustarts", "absturz": "Abstürze", "problem": "Hilfe-Taste"}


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


def rows(path):
    with open(path, encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f, delimiter=";"):
            # A file begun by an older firmware lacks these two in its header.
            extra = row.pop(None, None) or []
            for name, value in zip(RADIO, extra):
                row[name] = value
            yield row


def read(paths):
    # per device: mode -> [mA * s, s]; capacity; name; radio: lost sends,
    # parent changes and the minutes with both
    dev = defaultdict(lambda: {"sum": defaultdict(lambda: [0.0, 0.0]), "cap": None,
                               "name": "", "levels": set(), "radio": [0, 0, 0]})
    for path in paths:
        for row in rows(path):
            if row.get("Art") != "messung":
                continue
            mac = row.get("MAC") or ""
            if not mac:
                continue
            d = dev[mac]
            d["name"] = row.get("Gerät") or d["name"]
            lost, moved = (num(row.get(name)) for name in RADIO)
            if lost is not None and moved is not None:
                d["radio"][0] += int(lost)
                d["radio"][1] += int(moved)
                d["radio"][2] += 1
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


def events(paths):
    """The event rows of all files in the order they happened: the hub writes
    the entries of a buzzer's event memory once it has them, with the time of
    each. An entry that came twice (with a help mark and fetched later) counts
    once. Each is (when, kind, MAC, device, text)."""
    out = []
    run = 0  # a hub start begins a new count of Laufzeit s
    seen = {}
    for path in paths:
        day = os.path.splitext(os.path.basename(path))[0]
        for i, row in enumerate(rows(path)):
            art = row.get("Art") or ""
            if art == "hub":
                run += 1
            if art in ("", "messung", "latenz"):
                continue
            at = num(row.get("Laufzeit s")) or 0
            text = row.get("Text") or ""
            if art in ("verlauf", "absturz"):
                key = (run, row.get("MAC"), art, text)
                if any(abs(at - t) <= 2 for t in seen.get(key, ())):
                    continue
                seen.setdefault(key, []).append(at)
            time = row.get("Uhrzeit") or f"{at:.0f} s"
            when = time if len(time) > 8 else f"{day} {time}"
            who = row.get("Gerät") or row.get("MAC") or "Hub"
            if row.get("Nr"):
                who += f" (Nr. {row['Nr']})"
            out.append(((run, at, len(out)), when, art, row.get("MAC") or "", who, text))
    return [e[1:] for e in sorted(out)]


def main(args):
    timeline = "--ereignisse" in args
    paths = [a for a in args if a != "--ereignisse"]
    if not paths:
        print(__doc__.strip())
        return 1
    if timeline:
        for when, art, _, who, text in events(paths):
            print(f"{when}  {art:9s} {who}: {text}")
        return 0
    dev = read(paths)
    counts = defaultdict(int)
    for _, art, mac, _, text in events(paths):
        if art in COUNTED and not text.startswith("Backtrace"):
            counts[mac, art] += 1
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
        lost, moved, minutes = d["radio"]
        if minutes:
            print(f"  Funk in {minutes / 60:.1f} h: {lost} Sendungen verloren, {moved} Wegwechsel")
        counted = [f"{label}: {counts[mac, a]}" for a, label in COUNTED.items() if counts[mac, a]]
        if counted:
            print("  " + ", ".join(counted))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

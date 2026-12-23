"""Tests of techlog.py on made-up rows of the hub's technical log."""
import io
import os
import tempfile
import unittest
from contextlib import redirect_stdout

import techlog

OLD = ("Uhrzeit;Laufzeit s;Art;Gerät;Nr;MAC;Zustand;Akku %;Spannung mV;Strom mA;Spanne s;"
       "Verbraucht mAh;Kapazität mAh;Restlaufzeit min;Helligkeit;Modus;Empfang dBm;Sprünge;Über;"
       "Latenz mittel ms;Latenz max ms;Drucke;Firmware;Text")
NEW = OLD + ";Verloren;Wegwechsel"
MAC = "02:00:00:00:00:07"


def minute(t, lost="", moved="", tail=True):
    row = f"20:{t:02d}:00;{60 * t};messung;koi;7;{MAC};dabei;80;3900;-150;60;;;;10;Runde;-60;1;Hub;;;;f00d0001;"
    return row + (f";{lost};{moved}" if tail else "")


def event(time, run, art, text, dev=True, tail=";;"):
    who = f"koi;7;{MAC}" if dev else ";;"
    return f"{time};{run};{art};{who};" + ";" * 16 + ";" + text + tail


class TechlogTest(unittest.TestCase):
    def file(self, name, head, *lines):
        path = os.path.join(self.dir.name, name)
        with open(path, "w", encoding="utf-8-sig", newline="") as f:
            f.write("\r\n".join((head, *lines)) + "\r\n")
        return path

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def test_event_row_has_the_columns(self):
        self.assertEqual(event("", 0, "x", "t").count(";"), NEW.count(";"))
        self.assertEqual(minute(1, 0, 0).count(";"), NEW.count(";"))

    def test_radio_and_events_per_device(self):
        path = self.file("2026-01-02.csv", NEW, minute(1), minute(2, 3, 1), minute(3, 4, 0),
                         event("20:03:10", 190, "absturz", "Load access fault, PC 0x42001234"),
                         event("20:03:10", 190, "absturz", "Backtrace 0x42001234"),
                         event("20:03:11", 191, "absturz", "Load access fault, PC 0x42001234"),
                         event("20:03:20", 200, "problem", "Hilfe-Taste gedrückt (Nr. 2)"))
        d = techlog.read([path])[MAC]
        self.assertEqual(d["radio"], [7, 1, 2])
        self.assertEqual(d["sum"]["runde"], [150.0 * 180, 180.0])
        out = io.StringIO()
        with redirect_stdout(out):
            techlog.main([path])
        self.assertIn("7 Sendungen verloren, 1 Wegwechsel", out.getvalue())
        self.assertIn("Abstürze: 1, Hilfe-Taste: 1", out.getvalue())

    def test_file_begun_by_an_older_firmware(self):
        path = self.file("2026-01-02.csv", OLD, minute(1, tail=False), minute(2, 5, 2))
        self.assertEqual(techlog.read([path])[MAC]["radio"], [5, 2, 1])
        old = self.file("2026-01-01.csv", OLD, minute(1, tail=False))
        self.assertEqual(techlog.read([old])[MAC]["radio"], [0, 0, 0])

    def test_events_in_the_order_they_happened(self):
        path = self.file("2026-01-02.csv", NEW,
                         event("20:00:00", 0, "hub", "Hub gestartet, Grund USB", dev=False),
                         event("20:10:00", 600, "problem", "Hilfe-Taste gedrückt (Nr. 2)"),
                         event("20:09:30", 570, "verlauf", "Kein Weg zum Hub"),
                         event("2026-01-01 23:59:00", -72060, "verlauf", "Eingeschaltet"),
                         event("20:09:31", 571, "verlauf", "Kein Weg zum Hub"),
                         event("20:10:05", 605, "marke", "Marke Nr. 1 vom Programm", dev=False))
        got = [(when, text) for when, _, _, _, text in techlog.events([path])]
        self.assertEqual(got, [
            ("2026-01-01 23:59:00", "Eingeschaltet"),
            ("2026-01-02 20:00:00", "Hub gestartet, Grund USB"),
            ("2026-01-02 20:09:30", "Kein Weg zum Hub"),
            ("2026-01-02 20:10:00", "Hilfe-Taste gedrückt (Nr. 2)"),
            ("2026-01-02 20:10:05", "Marke Nr. 1 vom Programm"),
        ])


if __name__ == "__main__":
    unittest.main()

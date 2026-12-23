#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "HubBattery.h"
#include "HubStore.h"
#include "HubTrace.h"
#include "HubView.h"
#include "TraceText.h"

namespace display {

// Einstellungen > Mehr > Diagnose speichern (docs/techlog.md "Diagnosis"):
// one text file on the card's public part, for whoever looks after the kit.
// It holds the versions and ids of the hub and its devices, the settings,
// the last panic, the event memories the hub has and the last days of the
// technical log. It takes nothing from the session logs and writes no
// answers, no names of groups, networks or programs, and no password or key:
// the parts below name each field they write.
namespace diag {

static constexpr uint8_t kDays = 3;                  // days of the technical log
static constexpr uint32_t kDayBytes = 256UL * 1024;  // of each, its end
static constexpr size_t kChunk = 8 * 1024;           // read per step
static constexpr size_t kOut = 16 * 1024;            // written per step
static constexpr size_t kLine = 512;                 // the technical log's longest row

// HubView::diag.
enum class State : uint8_t { Idle, Busy, Done, Failed };

// Lines for the file; one that does not fit any more is left out.
class Sink {
   public:
    __attribute__((format(printf, 2, 3))) void line(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        const size_t room = kOut - _len;
        const int n = vsnprintf(_buf + _len, room, fmt, ap);
        va_end(ap);
        if (n < 0 || (size_t)n + 2 >= room) return;
        _len += (size_t)n;
        _buf[_len++] = '\r';
        _buf[_len++] = '\n';
    }
    const char* data() const { return _buf; }
    size_t size() const { return _len; }
    size_t room() const { return kOut - _len; }
    void clear() { _len = 0; }

   private:
    char _buf[kOut];
    size_t _len = 0;
};

// The last panic of the hub, kept in NVS until the next one.
struct Crash {
    static constexpr uint8_t kDepth = 24;
    char when[20];  // local time of the start after it, "" without a clock
    char fw[24];
    char reason[48];
    int32_t core;
    uint32_t pc;
    uint8_t depth;
    uint32_t bt[kDepth];
};

// What the hub knows of itself beyond the view.
struct Facts {
    char when[24] = "";  // local time, "" without a clock
    const char* clock = "";
    char fw[40] = "";
    const char* board = "";
    uint8_t mac[6] = {};
    uint32_t uptimeS = 0;
    uint8_t resetReason = 0;
    uint32_t heapKb = 0, heapLowKb = 0, psramKb = 0;
    HubBattery::State battery;
    uint32_t cardMb = 0, cardFreeMb = 0;
    bool cardSplit = false;
    const char* zone = "";
    uint8_t brightness = 0;  // of the display, %
    bool landscape = false;
    uint8_t wlanCount = 0;
    bool autoUpdate = false;
    const Crash* crash = nullptr;
};

inline const char* stateWord(HubDev::State s) {
    switch (s) {
        case HubDev::State::Playing:
            return "dabei";
        case HubDev::State::Away:
            return "nicht erreichbar";
        case HubDev::State::Nearby:
            return "bereit";
        case HubDev::State::Charging:
            return "lädt";
        case HubDev::State::Standby:
            return "Ruhe";
        case HubDev::State::Parked:
            return "geparkt";
        case HubDev::State::Updating:
            return "Update läuft";
        case HubDev::State::Elsewhere:
            return "spielt woanders";
        default:
            return "weg";
    }
}

inline void macText(const uint8_t* m, char (&out)[18]) {
    snprintf(out, sizeof(out), "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

inline void hubPart(const HubView& v, const Facts& f, Sink& out) {
    char mac[18];
    macText(f.mac, mac);
    out.line(
        "\xEF\xBB\xBF"
        "Diagnose des Hubs %s",
        mac);
    out.line("Erstellt: %s", f.when[0] ? f.when : "Uhrzeit unbekannt");
    out.line("Ohne Antworten, Protokolle, Gruppen, WLAN-Namen, Passwörter und Schlüssel.");
    out.line("%s", "");
    out.line("== Hub ==");
    out.line("Firmware: %s", f.fw);
    out.line("Board: %s", f.board);
    out.line("Läuft seit: %lu min, Grund des Starts: %s", (unsigned long)(f.uptimeS / 60),
             resetWord(f.resetReason));
    out.line("Speicher frei: %lu KB intern (am wenigsten %lu KB), %lu KB PSRAM",
             (unsigned long)f.heapKb, (unsigned long)f.heapLowKb, (unsigned long)f.psramKb);
    if (!f.battery.known)
        out.line("Akku: unbekannt");
    else if (!f.battery.r.present)
        out.line("Akku: keiner");
    else
        out.line("Akku: %u %%, %u mV%s%s", f.battery.r.percent, f.battery.r.mv,
                 f.battery.r.usb ? ", am Kabel" : "", f.battery.r.charging ? ", lädt" : "");
    out.line("SD-Karte: %lu MB, frei %lu MB, %s", (unsigned long)f.cardMb,
             (unsigned long)f.cardFreeMb, f.cardSplit ? "zwei Teile" : "ein Teil");
    out.line("Uhr: %s, Zeitzone %s", f.clock, f.zone);
    if (v.joinKeyed)
        out.line("Funknetz: %02x%02x, Kanal %u", v.netId[0], v.netId[1], v.channel);
    else
        out.line("Funknetz: keins, Kanal %u", v.channel);
    out.line("%s", "");
    out.line("== Einstellungen ==");
    out.line("Rolle: %s%s", v.role == game::kHubRoleTutor ? "Tutor-Hub" : "Haupt-Hub",
             v.ownRoom ? ", eigener Raum" : "");
    out.line("Bildschirm: Helligkeit %u %%, %s", f.brightness,
             f.landscape ? "Querformat" : "Hochformat");
    out.line("Geräte: Lautstärke %u, Helligkeit Stufe %u, Ladeziel %s", v.allVolume, v.allBright,
             v.allCharge == 0   ? "80 %"
             : v.allCharge == 1 ? "voll"
                                : "nach Einsatzzeit");
    out.line("Figuren: %s", v.avatarsPick ? "wählen" : "fest");
    out.line("Runden: Anonym %u, Zeit %u, Auflösung %u, Töne %u", v.anonLevel, v.timeIdx, v.share,
             v.tones);
    out.line("WLAN: %u Netze gespeichert, automatisches Update %s", f.wlanCount,
             f.autoUpdate ? "an" : "aus");
    out.line("%s", "");
    out.line("== Letzter Absturz des Hubs ==");
    if (!f.crash) {
        out.line("keiner bekannt");
        return;
    }
    const Crash& c = *f.crash;
    out.line("%s, Firmware %s", c.when[0] ? c.when : "Uhrzeit unbekannt", c.fw);
    out.line("%s, Kern %ld, PC 0x%08lx", c.reason, (long)c.core, (unsigned long)c.pc);
    char bt[Crash::kDepth * 11 + 1] = "";
    size_t n = 0;
    for (uint8_t i = 0; i < c.depth && i < Crash::kDepth; i++)
        n += (size_t)snprintf(bt + n, sizeof(bt) - n, " 0x%08lx", (unsigned long)c.bt[i]);
    if (n) out.line("Backtrace%s", bt);
}

// A device as its own row: a name a player's device carries stays out while
// it plays anonymously, as in the technical log.
inline void deviceLine(const HubDev& d, Sink& out) {
    char mac[18], fw[40];
    macText(d.mac, mac);
    if (d.reported)
        fwver::format(d.ident.fw, fw, sizeof(fw));
    else
        snprintf(fw, sizeof(fw), "Build %08lx", (unsigned long)d.fw);
    char akku[24] = "unbekannt";
    if (d.battery != fleet::kNoBattery) snprintf(akku, sizeof(akku), "%u %%", d.battery);
    out.line(
        "Nr. %u %s, %s, %s, Firmware %s%s, %s, Akku %s%s, Empfang %d dBm, Fehler 0x%04x, "
        "Update-Fehler %u",
        d.n,
        d.anonymous ? "anonym"
        : d.isHub() ? "Hub"
                    : d.name,
        mac, caps::boardName(d.ident.board), fw, d.outdated ? " (veraltet)" : "",
        stateWord(d.state), akku, d.onUsb() ? " am Kabel" : "", d.rssi, d.errors, d.updErr);
    if (d.detailsKnown)
        out.line(
            "    läuft seit %lu min, Grund des Starts: %s, Speicher %u KB, Sprünge %u, "
            "Kapazität %u mAh",
            (unsigned long)(d.uptimeS / 60), resetWord(d.resetReason), d.heapKb, d.hops, d.capMah);
}

inline void devicesPart(const HubView& v, Sink& out) {
    out.line("%s", "");
    out.line("== Geräte, die der Hub kennt: %u ==", v.allCount());
    for (uint8_t i = 0; i < v.allCount(); i++) deviceLine(v.all(i), out);
    out.line("Bekannte Buzzer: %u", v.known);
}

// The event memory of one device (HubTrace), oldest first.
inline void tracePart(const HubTrace::Answer& a, uint32_t now, Sink& out) {
    char mac[18], text[120], ago[24];
    macText(a.mac, mac);
    out.line("%s", "");
    out.line("== Ereignisse von Nr. %u, %s%s ==", a.number, mac,
             a.complete() ? "" : ", unvollständig");
    if (a.crash) {
        agoText(a.ageDs(a.crashAt, now), ago, sizeof(ago));
        out.line("%s: %s, PC 0x%08lx", ago, a.reason, (unsigned long)a.crashPc);
        char bt[fleet::kTraceCrashDepth * 11 + 1] = "";
        size_t n = 0;
        for (uint8_t i = 0; i < a.depth && i < fleet::kTraceCrashDepth; i++)
            n += (size_t)snprintf(bt + n, sizeof(bt) - n, " 0x%08lx", (unsigned long)a.bt[i]);
        if (n) out.line("Backtrace%s", bt);
    }
    for (uint16_t i = 0; i < a.entries(); i++) {
        const fleet::TraceEntry* e = a.entry(i);
        if (!e) break;
        traceText(*e, nullptr, true, text, sizeof(text));
        agoText(a.ageDs(e->at(), now), ago, sizeof(ago));
        out.line("%s: %s", ago, text);
    }
}

// A row of the technical log for the file, in place. What a program wrote
// beside its marker (`hub mark`) can be anything: only the number stays.
inline void techRow(char* row) {
    const char* art = strchr(row, ';');
    art = art ? strchr(art + 1, ';') : nullptr;
    if (!art || strncmp(art, ";marke;", 7) != 0) return;
    static const char kMark[] = "Marke Nr. ", kBy[] = " vom Programm";
    char* text = strstr(row, kMark);
    char* end = text ? strstr(text, kBy) : nullptr;
    if (!end) {
        row[0] = 0;
        return;
    }
    end += sizeof(kBy) - 1;
    // The rest of the text goes, and with it Verloren and Wegwechsel.
    if (text[-1] == '"') memmove(text - 1, text, (size_t)(end - text)), end--;
    strcpy(end, ";;");
}

// "2026-12-21.csv"
inline bool isDay(const char* name) {
    if (strlen(name) != 14 || strcmp(name + 10, ".csv") != 0) return false;
    for (uint8_t i = 0; i < 10; i++)
        if (i == 4 || i == 7 ? name[i] != '-' : name[i] < '0' || name[i] > '9') return false;
    return true;
}

}  // namespace diag

// Writes the file, a step per call, so the hub goes on in between; no file
// stays open from one step to the next. `Fs` is fs::FS, a stand-in in the
// host tests (hub_diag_test.cpp).
template <class Fs>
class HubDiag {
   public:
    using State = diag::State;
    // Fills the head's part 0, 1, ...; false when there is none.
    using PartFn = bool (*)(uint8_t part, diag::Sink& out);

    // pub gets the file, logs holds /technik (the private part, or pub).
    bool start(Fs* pub, Fs* logs, PartFn part) {
        if (busy() || !pub || !logs) return false;
        _pub = pub;
        _logs = logs;
        _part = part;
        _partAt = _dayAt = _days = 0;
        _row = 0;
        _total = _read = 0;
        _out.clear();
        _state = State::Busy;
        _open = false;
        if (_pub->exists(store::kDiagnosis) && !_pub->remove(store::kDiagnosis)) _fail();
        return busy();
    }
    // The card went away.
    void stop() {
        if (busy()) _state = State::Failed;
    }

    State state() const { return _state; }
    bool busy() const { return _state == State::Busy; }
    uint8_t percent() const {
        if (_state == State::Done) return 100;
        return _total ? (uint8_t)(5 + (uint64_t)_read * 94 / _total) : 0;
    }

    // One step; false when nothing is left to do.
    bool step() {
        if (!busy()) return false;
        if (_part) {
            if (_part(_partAt, _out)) {
                _partAt++;
                return _write();
            }
            _part = nullptr;
            _out.clear();
            _list();
            return true;
        }
        if (_dayAt < _days) return _day();
        _out.line("%s", "");
        _out.line("== Ende ==");
        if (_write()) _state = State::Done;
        return false;
    }

   private:
    struct Day {
        char name[16];
        uint32_t from, size;  // the bytes taken: from..size
    };
    Fs* _pub = nullptr;
    Fs* _logs = nullptr;
    PartFn _part = nullptr;
    uint8_t _partAt = 0;
    State _state = State::Idle;
    Day _day_[diag::kDays + 1] = {};  // the last one: ohne-datum.csv
    uint8_t _days = 0, _dayAt = 0;
    bool _open = false;  // _dayAt was begun
    bool _skip = false;  // up to the next line break: the cut row, a row too long
    uint32_t _at = 0;    // its next byte
    uint32_t _total = 0, _read = 0;
    char _line[diag::kLine];
    size_t _row = 0;  // filled of _line
    uint8_t _in[diag::kChunk];
    diag::Sink _out;

    bool _fail() {
        _pub->remove(store::kDiagnosis);
        _state = State::Failed;
        return false;
    }

    bool _write() {
        if (!_out.size()) return true;
        auto f = _pub->open(store::kDiagnosis, "a", true);
        const bool ok = f && f.write((const uint8_t*)_out.data(), _out.size()) == _out.size();
        if (f) f.close();
        _out.clear();
        return ok || _fail();
    }

    static void _path(const char* name, char (&out)[40]) {
        snprintf(out, sizeof(out), "%s/%s", store::kTech, name);
    }

    // The newest days, the oldest of them first, then the rows without a date.
    void _list() {
        char names[diag::kDays][16] = {};
        bool undated = false;
        auto d = _logs->open(store::kTech, "r");
        if (d && d.isDirectory()) {
            for (;;) {
                bool dir = false;
                const auto full = d.getNextFileName(&dir);
                const char* n = store::leaf(full.c_str());
                if (!n[0]) break;
                if (dir) continue;
                if (strcmp(n, "ohne-datum.csv") == 0) undated = true;
                if (!diag::isDay(n)) continue;
                for (uint8_t i = 0; i < diag::kDays; i++) {
                    if (strcmp(n, names[i]) <= 0) continue;
                    memmove(names[i + 1 < diag::kDays ? i + 1 : i], names[i],
                            sizeof(names[0]) * (size_t)(diag::kDays - 1 - i));
                    strcpy(names[i], n);
                    break;
                }
            }
            d.close();
        }
        for (uint8_t i = diag::kDays; i-- > 0;)
            if (names[i][0]) _add(names[i]);
        if (undated) _add("ohne-datum.csv");
    }
    void _add(const char* name) {
        char path[40];
        _path(name, path);
        auto f = _logs->open(path, "r");
        if (!f) return;
        Day& d = _day_[_days++];
        strcpy(d.name, name);
        d.size = (uint32_t)f.size();
        d.from = d.size > diag::kDayBytes ? d.size - diag::kDayBytes : 0;
        _total += d.size - d.from;
        f.close();
    }

    void _takeRow() {
        _line[_row] = 0;
        if (_row && _line[_row - 1] == '\r') _line[_row - 1] = 0;
        _row = 0;
        diag::techRow(_line);
        const char* s = strncmp(_line, "\xEF\xBB\xBF", 3) == 0 ? _line + 3 : _line;
        if (s[0]) _out.line("%s", s);
    }
    void _take(uint8_t c) {
        if (c == '\n') {
            if (!_skip) _takeRow();
            _skip = false;
            _row = 0;
        } else if (_row + 1 < sizeof(_line)) {
            _line[_row++] = (char)c;
        } else {
            _skip = true;
        }
    }

    // The next piece of the day; its head first.
    bool _day() {
        const Day& d = _day_[_dayAt];
        char path[40];
        _path(d.name, path);
        auto f = _logs->open(path, "r");
        if (!f) return _nextDay();
        size_t want = diag::kChunk;
        if (!_open) {
            _open = true;
            _row = 0;
            _skip = false;
            _at = 0;
            _out.line("%s", "");
            _out.line("== Technisches Protokoll %.10s%s ==", d.name, d.from ? ", das Ende" : "");
            // Of a long day the row with the columns, then its end.
            if (d.from) want = diag::kLine;
        }
        if (_at && !f.seek(_at)) {
            f.close();
            return _nextDay();
        }
        if (_at + want > d.size) want = d.size - _at;
        const size_t n = want ? f.read(_in, want) : 0;
        f.close();
        if (!n || n > want) return _nextDay();
        if (_at == 0 && d.from) {
            for (size_t i = 0; i < n && (i == 0 || _in[i - 1] != '\n'); i++) _take(_in[i]);
            _row = 0;
            _skip = true;
            _at = d.from;
        } else {
            for (size_t i = 0; i < n; i++) _take(_in[i]);
            _at += n;
            _read += n;
        }
        if (_at >= d.size) return _nextDay();
        return _write();
    }
    bool _nextDay() {
        _dayAt++;
        _open = false;
        return _write();
    }
};

}  // namespace display

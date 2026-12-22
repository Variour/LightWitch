#pragma once
#include <Arduino.h>
#include <FS.h>
#include <esp_system.h>
#include <stdarg.h>
#include <time.h>

#include "../config/CapWords.h"
#include "../config/Identity.h"
#include "../fleet/FleetTypes.h"
#include "../logging/Logger.h"
#include "../mesh/MeshRoute.h"
#include "../timesync/TimeSync.h"
#include "../update/Version.h"
#include "HubCrash.h"
#include "HubEnergy.h"
#include "HubGroups.h"
#include "HubView.h"

namespace display {

// The hub's technical log on the SD card (owner, 2026-12-08: learn the
// devices, forecast their runtime per use case; one log for all technical
// events): one file per day, /technik/JJJJ-MM-TT.csv (/technik/ohne-datum.csv
// without a clock), written in every role and with a console on the cable.
// Each minute a row per heard device (battery, current, consumption,
// reception, mesh way) and a row per mesh depth with the latency of the
// presses; at once a row per event (device new, gone, back, state, restart,
// update, error bits, help key, hub start, session, console). It holds no answers and
// names no device in the latency rows. docs/techlog.md lists the columns;
// tools/techlog reads the files.
class HubTechLog {
   public:
    using FsFn = fs::FS* (*)();

    static constexpr uint32_t kRowMs = 60000;    // device rows
    static constexpr uint32_t kCheckMs = 1000;   // events
    static constexpr uint32_t kFlushMs = 10000;  // buffer to the card
    static constexpr size_t kBuf = 12 * 1024;    // flushed early past kBuf / 2
    static constexpr uint8_t kMaxSeen = 64;
    static constexpr uint8_t kDepths = 6;  // latency rows: 1-5 hops, the last for "unknown"

    void begin(FsFn fs, const meshnet::Router* mesh) {
        _fs = fs;
        _mesh = mesh;
    }

    // Every loop, after the view is filled.
    void tick(const HubView& v, HubEnergy& en, uint32_t now) {
        if (!_started) {
            _started = true;
            _startMs = now;
            _rowAt = now;
            char fw[24];
            _event(now, "hub", nullptr, "Hub gestartet, Grund %s, Firmware %s",
                   _reason((uint8_t)esp_reset_reason()),
                   fwver::format(caps::own().fw, fw, sizeof(fw)));
            if (const HubCrash* c = hubCrashTake()) {
                _crashEvents(now, *c);
                _crashPending = true;
                _flush(now);
            }
        }
        if (now - _checkAt >= kCheckMs) {
            _checkAt = now;
            _hubEvents(v, now);
            _deviceEvents(v, now);
        }
        if (now - _rowAt >= kRowMs) {
            _rowAt = now;
            _rows(v, en, now);
        }
        if (_len && (now - _flushAt >= kFlushMs || _len > kBuf / 2)) _flush(now);
    }

    // The logs on the card were deleted (HubWipe): the rows still waiting go
    // too.
    void clear() { _len = 0; }

   private:
    struct Seen {
        bool used;
        uint8_t mac[6];
        HubDev::State state;
        uint32_t fw;
        uint16_t errors;
        uint8_t updErr;
        uint32_t uptimeS;
        bool detailsKnown;
        uint8_t help;  // running number of the last help mark logged
    };

    FsFn _fs = nullptr;
    const meshnet::Router* _mesh = nullptr;
    bool _started = false;
    uint32_t _startMs = 0, _checkAt = 0, _rowAt = 0, _flushAt = 0;
    Seen _seen[kMaxSeen] = {};
    bool _session = false;
    uint16_t _sessionId = 0;
    bool _console = false;
    uint8_t _channel = 0;
    char _buf[kBuf];
    size_t _len = 0;
    bool _cardWarned = false;
    bool _crashPending = false;  // the panic record waits for the card

    // ── Events ───────────────────────────────────────────────────────────────
    void _hubEvents(const HubView& v, uint32_t now) {
        if (v.session != _session || (v.session && v.sessionId != _sessionId)) {
            if (_session) _event(now, "sitzung", nullptr, "Sitzung %u beendet", _sessionId);
            if (v.session)
                _event(now, "sitzung", nullptr, "Sitzung %u gestartet%s", v.sessionId,
                       v.console ? ", Konsole" : "");
            _session = v.session;
            _sessionId = v.session ? v.sessionId : 0;
        }
        if (v.console != _console) {
            _console = v.console;
            _event(now, "konsole", nullptr, _console ? "Konsole verbunden" : "Konsole getrennt");
        }
        if (v.session && v.channel && v.channel != _channel) {
            _event(now, "funk", nullptr, "Kanal %u", v.channel);
            _channel = v.channel;
        }
    }

    // The devices and the other hubs.
    void _deviceEvents(const HubView& v, uint32_t now) {
        for (uint8_t i = 0; i < v.allCount(); i++) {
            const HubDev& d = v.all(i);
            Seen* s = _find(d.mac);
            if (!s) {
                if (d.state == HubDev::State::Gone) continue;
                s = _add(d.mac);
                if (!s) return;
                _event(now, "neu", &d, "%s", _stateText(d.state));
                _helpEvent(now, *s, d);
                _remember(*s, d);
                continue;
            }
            if (d.state != s->state) {
                if (d.state == HubDev::State::Gone)
                    _event(now, "weg", &d, "zuletzt %s", _stateText(s->state));
                else if (s->state == HubDev::State::Gone)
                    _event(now, "zurück", &d, "%s", _stateText(d.state));
                else
                    _event(now, "zustand", &d, "%s → %s", _stateText(s->state),
                           _stateText(d.state));
            }
            if (d.fw && s->fw && d.fw != s->fw)
                _event(now, "update", &d, "Firmware %08lx → %08lx", (unsigned long)s->fw,
                       (unsigned long)d.fw);
            if (d.updErr != s->updErr && d.updErr != 0)
                _event(now, "update", &d, "Fehler %s",
                       d.updErr < fleet::kUpdateErrorCount ? fleet::kUpdateErrorNames[d.updErr]
                                                           : "unbekannt");
            if (d.errors != s->errors)
                _event(now, "fehler", &d, "Fehlerbits 0x%04x (vorher 0x%04x)", d.errors, s->errors);
            // Uptime from the device's FleetInfo: less than before = restarted.
            if (d.detailsKnown && s->detailsKnown && d.uptimeS + 30 < s->uptimeS)
                _event(now, "neustart", &d, "Grund %s, lief %lu min", _reason(d.resetReason),
                       (unsigned long)(s->uptimeS / 60));
            _helpEvent(now, *s, d);
            _remember(*s, d);
        }
    }

    // ── Rows ─────────────────────────────────────────────────────────────────
    void _rows(const HubView& v, HubEnergy& en, uint32_t now) {
        uint32_t latSum[kDepths] = {};
        uint16_t latCount[kDepths] = {}, latMax[kDepths] = {};
        for (uint8_t i = 0; i < v.allCount(); i++) {
            const HubDev& d = v.all(i);
            HubEnergy::Minute m = en.takeMinute(d.mac);
            uint8_t hops = 0xFF;
            const uint8_t* parent = nullptr;
            _way(d, now, hops, parent);
            if (m.latCount) {
                uint8_t k = hops >= 1 && hops < kDepths ? hops - 1 : kDepths - 1;
                latSum[k] += (uint32_t)m.latMeanMs * m.latCount;
                latCount[k] += m.latCount;
                if (m.latMaxMs > latMax[k]) latMax[k] = m.latMaxMs;
            }
            if (d.state == HubDev::State::Gone) continue;
            const HubEnergy::Entry* e = en.find(d.mac);
            if (!_begin(now, "messung", &d, _stateText(d.state))) continue;
            _num(d.battery != fleet::kNoBattery, d.battery);
            _num(e && e->last.vbatMv, e ? e->last.vbatMv : 0);
            _num(m.hasCurrent, m.meanMa);
            _num(m.hasCurrent, m.spanS);
            _num(e && e->last.usedMah != energy::kNoUsed, e ? e->last.usedMah : 0);
            _num(d.capMah, d.capMah);
            _num(d.runtimeMin, d.runtimeMin);
            _num(e != nullptr, e ? e->last.level : 0);
            _mode(e ? e->last.mode : 0, e ? e->last.save : 0, e != nullptr, d);
            _num(d.rssi != 0, d.rssi);
            _num(hops != 0xFF, hops);
            const HubDev* p = parent ? v.anyByMac(parent) : nullptr;
            char via[24] = "";
            if (parent && _mesh && memcmp(parent, _mesh->mac(), 6) == 0)
                strlcpy(via, "Hub", sizeof(via));
            else if (p)
                _name(*p, via, sizeof(via));
            _field(via);
            _field("");  // latency: only in the latency rows
            _field("");
            _field("");
            char fw[12];
            snprintf(fw, sizeof(fw), "%08lx", (unsigned long)d.fw);
            _field(d.fw ? fw : "");
            _field("", true);
        }
        for (uint8_t k = 0; k < kDepths; k++) {
            if (!latCount[k]) continue;
            char what[24];
            if (k < kDepths - 1)
                snprintf(what, sizeof(what), "%u %s", k + 1, k == 0 ? "Sprung" : "Sprünge");
            else
                strlcpy(what, "Weg unbekannt", sizeof(what));
            if (!_begin(now, "latenz", nullptr, what)) continue;
            for (uint8_t c = 0; c < 10; c++) _field("");  // up to Empfang dBm
            _num(k < kDepths - 1, k + 1);
            _field("");
            _num(true, (long)(latSum[k] / latCount[k]));
            _num(true, latMax[k]);
            _num(true, latCount[k]);
            _field("");
            _field("", true);
        }
    }

    // Hops to the hub and the parent, from the mesh tree while this hub is
    // its root, else from the device's FleetInfo (hops only).
    void _way(const HubDev& d, uint32_t now, uint8_t& hops, const uint8_t*& parent) const {
        if (_mesh && _mesh->isRoot()) {
            for (uint8_t i = 0; i < meshnet::kMaxNodes; i++) {
                const meshnet::Router::Node& n = _mesh->nodes()[i];
                if (!n.used || memcmp(n.mac, d.mac, 6) != 0) continue;
                if (_mesh->nodeLost(n, now) || n.hops == meshnet::kNoHops) return;
                hops = n.hops;
                parent = n.parent;
                return;
            }
        }
        if (d.detailsKnown && d.hops != 0xFF) hops = d.hops;
    }

    // ── Lines ────────────────────────────────────────────────────────────────
    void _event(uint32_t now, const char* kind, const HubDev* d, const char* fmt, ...) {
        char text[120];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text, sizeof(text), fmt, ap);
        va_end(ap);
        if (!_begin(now, kind, d, d ? _stateText(d->state) : "")) return;
        for (uint8_t c = 0; c < 15; c++) _field("");  // up to Drucke
        char fw[12];
        snprintf(fw, sizeof(fw), "%08lx", d ? (unsigned long)d->fw : 0ul);
        _field(d && d->fw ? fw : "");
        _field(text, true);
    }

    // The panic before this start (HubCrash): reason, core and PC, then the
    // backtrace, 8 addresses a row (decode with addr2line and the build's ELF).
    void _crashEvents(uint32_t now, const HubCrash& c) {
        _event(now, "absturz", nullptr, "%s, Kern %ld, PC 0x%08lx%s", c.reason, (long)c.core,
               (unsigned long)c.pc, c.corrupt ? ", Stapel unvollständig" : "");
        for (uint8_t i = 0; i < c.depth; i += 8) {
            char bt[100];
            size_t l = 0;
            for (uint8_t k = i; k < c.depth && k < i + 8 && l < sizeof(bt); k++)
                l += snprintf(bt + l, sizeof(bt) - l, "%s0x%08lx", k > i ? " " : "",
                              (unsigned long)c.bt[k]);
            _event(now, "absturz", nullptr, "Backtrace %s", bt);
        }
    }

    // Uhrzeit;Laufzeit s;Art;Gerät;Nr;MAC;Zustand; false while the buffer
    // has no room for a whole line (until the next flush).
    bool _begin(uint32_t now, const char* kind, const HubDev* d, const char* state) {
        if (_len > kBuf - 512) return false;
        char t[12] = "";
        struct tm tm;
        if (TimeSync::getLocalTime(tm)) strftime(t, sizeof(t), "%H:%M:%S", &tm);
        _field(t);
        _num(true, (long)((now - _startMs) / 1000));
        _field(kind);
        char name[24] = "", nr[8] = "", mac[18] = "";
        if (d) {
            _name(*d, name, sizeof(name));
            if (d->n) snprintf(nr, sizeof(nr), "%u", d->n);
            snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", d->mac[0], d->mac[1],
                     d->mac[2], d->mac[3], d->mac[4], d->mac[5]);
        }
        _field(name);
        _field(nr);
        _field(mac);
        _field(state);
        return true;
    }

    void _mode(uint8_t mode, uint8_t save, bool known, const HubDev& d) {
        char m[64] = "";
        size_t n = 0;
        auto add = [&](const char* w) {
            n += snprintf(m + n, sizeof(m) - n, "%s%s", n ? " " : "", w);
            if (n >= sizeof(m)) n = sizeof(m) - 1;
        };
        if (known) {
            if (mode & energy::kModeRound)
                add("Runde");
            else if (mode & energy::kModeSession)
                add("Sitzung");
            if (mode & energy::kModeDimmed) add("gedimmt");
            if (mode & energy::kModeStandby)
                add("Ruhe");
            else if (mode & energy::kModeRailOff)
                add("LEDs-aus");
            if (mode & energy::kModeHost)
                add("USB-Daten");
            else if (mode & energy::kModeUsb)
                add("USB");
            add(mode & energy::kModeEvent ? "Ziel-voll" : "Ziel-80");
            if (save) add(save == 1 ? "Sparen-1" : "Sparen-2");
        } else if (d.usbData) {
            add("USB-Daten");
        } else if (d.usb) {
            add("USB");
        }
        _field(m);
    }

    void _num(bool present, long v) {
        char b[12] = "";
        if (present) snprintf(b, sizeof(b), "%ld", v);
        _field(b);
    }

    // One field: quoted when it holds the separator, a quote or a line break.
    void _field(const char* s, bool last = false) {
        bool quote = strpbrk(s, ";\"\r\n") != nullptr;
        if (quote) _raw("\"", 1);
        for (const char* p = s; *p; p++) {
            if (*p == '"') _raw("\"", 1);
            char c = *p == '\r' || *p == '\n' ? ' ' : *p;
            _raw(&c, 1);
        }
        if (quote) _raw("\"", 1);
        if (last)
            _raw("\r\n", 2);
        else
            _raw(";", 1);
    }

    void _raw(const char* s, size_t n) {
        if (_len + n >= kBuf) return;
        memcpy(_buf + _len, s, n);
        _len += n;
    }

    void _flush(uint32_t now) {
        _flushAt = now;
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs) {
            if (!_cardWarned) Logger::w("[techlog] no SD card: the technical log waits");
            _cardWarned = true;
            if (_len > kBuf / 2) _len = 0;  // keep the newest minutes only
            return;
        }
        _cardWarned = false;
        char path[40];
        struct tm tm;
        if (TimeSync::getLocalTime(tm))
            strftime(path, sizeof(path), "/technik/%Y-%m-%d.csv", &tm);
        else
            strlcpy(path, "/technik/ohne-datum.csv", sizeof(path));
        HubGroups::makeDirs(*fs, path);
        bool fresh = !fs->exists(path);
        File f = fs->open(path, FILE_APPEND);
        if (!f) {
            Logger::w("[techlog] %s not writable", path);
            return;
        }
        if (fresh) {
            static const char kHead[] =
                "\xEF\xBB\xBF"
                "Uhrzeit;Laufzeit s;Art;Gerät;Nr;MAC;Zustand;Akku %;Spannung mV;Strom mA;"
                "Spanne s;Verbraucht mAh;Kapazität mAh;Restlaufzeit min;Helligkeit;Modus;"
                "Empfang dBm;Sprünge;Über;Latenz mittel ms;Latenz max ms;Drucke;Firmware;Text\r\n";
            f.write((const uint8_t*)kHead, sizeof(kHead) - 1);
        }
        f.write((const uint8_t*)_buf, _len);
        f.close();
        _len = 0;
        if (_crashPending) hubCrashDone();
        _crashPending = false;
    }

    // ── Devices ──────────────────────────────────────────────────────────────
    Seen* _find(const uint8_t* mac) {
        for (Seen& s : _seen)
            if (s.used && memcmp(s.mac, mac, 6) == 0) return &s;
        return nullptr;
    }

    Seen* _add(const uint8_t* mac) {
        for (Seen& s : _seen)
            if (!s.used) {
                s = Seen{};
                s.used = true;
                memcpy(s.mac, mac, 6);
                return &s;
            }
        return nullptr;
    }

    // The device's help key (owner, 2026-12-15, #603): each new mark once.
    void _helpEvent(uint32_t now, Seen& s, const HubDev& d) {
        if (!d.help || d.help == s.help) return;
        s.help = d.help;
        _event(now, "problem", &d, "Hilfe-Taste gedrückt (Nr. %u)", d.help);
    }

    static void _remember(Seen& s, const HubDev& d) {
        s.state = d.state;
        if (d.fw) s.fw = d.fw;
        s.errors = d.errors;
        s.updErr = d.updErr;
        if (d.detailsKnown) {
            s.uptimeS = d.uptimeS;
            s.detailsKnown = true;
        }
    }

    // The name a person knows the device by; "anonym" for an anonymous one.
    static void _name(const HubDev& d, char* out, size_t len) {
        if (d.anonymous)
            strlcpy(out, "anonym", len);
        else if (d.name[0])
            strlcpy(out, d.name, len);
        else if (d.n)
            snprintf(out, len, "Nr. %u", d.n);
        else
            out[0] = 0;
    }

    static const char* _stateText(HubDev::State s) {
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

    // esp_reset_reason_t in words.
    static const char* _reason(uint8_t r) {
        static const char* const kNames[] = {
            "unbekannt", "eingeschaltet", "Reset-Pin", "Software",   "Absturz",
            "Watchdog",  "Task-Watchdog", "Watchdog",  "Tiefschlaf", "Spannungseinbruch",
            "SDIO",      "USB",           "JTAG",      "eFuse",      "Spannungsspitze",
            "CPU-Sperre"};
        return r < sizeof(kNames) / sizeof(kNames[0]) ? kNames[r] : "unbekannt";
    }
};

}  // namespace display

#pragma once
#include <stdint.h>
#include <stdio.h>

#include "../fleet/Trace.h"
#include "../game/Lage.h"
#include "HubTrace.h"

// The entries of a buzzer's event memory (src/fleet/Trace.h) in German, for
// the device's Ereignisse on the hub and the technical log. Plain C++.
namespace display {

// esp_reset_reason_t in words, as the technical log has them.
inline const char* resetWord(uint8_t r) {
    static const char* const kNames[] = {
        "unbekannt", "eingeschaltet", "Reset-Pin", "Software",   "Absturz",
        "Watchdog",  "Task-Watchdog", "Watchdog",  "Tiefschlaf", "Spannungseinbruch",
        "SDIO",      "USB",           "JTAG",      "eFuse",      "Spannungsspitze",
        "CPU-Sperre"};
    return r < sizeof(kNames) / sizeof(kNames[0]) ? kNames[r] : "unbekannt";
}

// fleet::Rest in words (provisional, #601).
inline const char* restWord(uint8_t r) {
    static const char* const kNames[fleet::kRestCount] = {
        "unbekannt",   "liegt still",   "liegt unruhig",
        "in der Hand", "wird getragen", "liegt auf der Vorderseite"};
    return r < fleet::kRestCount ? kNames[r] : "unbekannt";
}

// One entry as a line, cut to len. via: the name of the device in a Parent
// entry, "" for the hub itself, nullptr when unknown. all: every number of
// the entry, for the technical log.
inline void traceText(const fleet::TraceEntry& e, const char* via, bool all, char* out,
                      size_t len) {
    const uint32_t v = e.v;
    switch (e.kind()) {
        case fleet::TraceKind::Start:
            if (v == 1)
                snprintf(out, len, "Eingeschaltet");
            else
                snprintf(out, len, "Neu gestartet, Grund: %s", resetWord((uint8_t)v));
            return;
        case fleet::TraceKind::Crash:
            snprintf(out, len, "Absturz, PC 0x%08lx", (unsigned long)v);
            return;
        case fleet::TraceKind::Battery: {
            const uint8_t pct = (uint8_t)(v >> 16);
            const char* usb = v >> 24 & 1 ? ", am Kabel" : "";
            if (pct <= 100)
                snprintf(out, len, "Akku %u %%, %u mV%s", pct, (unsigned)(v & 0xFFFF), usb);
            else
                snprintf(out, len, "Akku %u mV%s", (unsigned)(v & 0xFFFF), usb);
            return;
        }
        case fleet::TraceKind::Parent:
            if (v == 0)
                snprintf(out, len, "Kein Weg zum Hub");
            else if (via && !via[0])
                snprintf(out, len, "Weg direkt zum Hub, %d dBm", (int8_t)(v >> 24));
            else if (via)
                snprintf(out, len, "Weg zum Hub über %s, %d dBm", via, (int8_t)(v >> 24));
            else
                snprintf(out, len, "Weg zum Hub über %02x:%02x:%02x, %d dBm",
                         (unsigned)(v >> 16 & 0xFF), (unsigned)(v >> 8 & 0xFF),
                         (unsigned)(v & 0xFF), (int8_t)(v >> 24));
            return;
        case fleet::TraceKind::Radio: {
            const unsigned lost = v & 0xFF, again = v >> 8 & 0xFF;
            const int8_t rssi = (int8_t)(v >> 16);
            size_t n = rssi ? snprintf(out, len, "Empfang %d dBm", rssi)
                            : snprintf(out, len, "Ohne Weg zum Hub");
            if (all && n < len) n += snprintf(out + n, len - n, ", Kanal %u", (unsigned)(v >> 24));
            if (lost && n < len) n += snprintf(out + n, len - n, ", %u verloren", lost);
            if (all && again && n < len) snprintf(out + n, len - n, ", %u wiederholt", again);
            return;
        }
        case fleet::TraceKind::Keys: {
            unsigned sum = 0, s = v >> 28;
            if (s > fleet::kTraceKeySeconds) s = fleet::kTraceKeySeconds;
            for (unsigned i = 0; i < s; i++) sum += v >> (4 * i) & 0xF;
            if (sum == 1) {
                snprintf(out, len, "1 Tastendruck");
                return;
            }
            size_t n = snprintf(out, len, "%u Tastendrücke in %u s", sum, s);
            if (!all || s < 2) return;
            for (unsigned i = 0; i < s && n < len; i++)
                n += snprintf(out + n, len - n, i ? " %u" : ": %u", (unsigned)(v >> (4 * i) & 0xF));
            return;
        }
        case fleet::TraceKind::Lage: {
            static const char* const kNames[game::kLageCount] = {"unbekannt", "Hochkant", "Quer",
                                                                 "Quer links", "Liegend"};
            snprintf(out, len, "Lage: %s", v < game::kLageCount ? kNames[v] : kNames[0]);
            return;
        }
        case fleet::TraceKind::Rest:
            snprintf(out, len, "Gerät %s", restWord((uint8_t)v));
            return;
        case fleet::TraceKind::Mark:
            snprintf(out, len, "Hilfe-Taste gedrückt (Nr. %u)", (unsigned)v);
            return;
        default:
            snprintf(out, len, "Eintrag %u: %lu", (unsigned)e.kind(), (unsigned long)v);
    }
}

// How long ago, ds in 0.1 s.
inline void agoText(uint32_t ds, char* out, size_t len) {
    const unsigned long s = ds / 10;
    if (s < 60)
        snprintf(out, len, "vor %lu s", s);
    else if (s < 3600)
        snprintf(out, len, "vor %lu min", s / 60);
    else if (s < 48 * 3600ul)
        snprintf(out, len, "vor %lu h", s / 3600);
    else
        snprintf(out, len, "vor %lu Tagen", s / 86400);
}

// The state of a device's answer on its sheet Ereignisse, ageDs: how old it
// is. In buf or a fixed text.
inline const char* traceState(HubTrace::State s, uint32_t ageDs, char* buf, size_t len) {
    char ago[24];
    switch (s) {
        case HubTrace::State::Asked:
        case HubTrace::State::Coming:
            return "wird geholt …";
        case HubTrace::State::Here:
            agoText(ageDs, ago, sizeof(ago));
            snprintf(buf, len, "geholt %s", ago);
            return buf;
        case HubTrace::State::Partly:
            return "unvollständig";
        case HubTrace::State::Silent:
            return "keine Antwort";
        default:
            return "";
    }
}

}  // namespace display

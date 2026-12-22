#pragma once
// The hub's sheet WLAN (LightWitch #585, docs/hub.md, "WLAN for updates"): what
// it shows (HubWlanView, filled by HubWlanJob.h), the networks of a scan as a
// list, whether the internet answers behind a WiFi, which device still needs
// the hub's list, and the words for all of it. No Arduino dependencies: the
// host tests in test/host run it.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../fleet/FleetTypes.h"

namespace display {

// What HubCmd Wlan does (a).
enum class WlanAct : uint8_t {
    Look,     // the sheet opened: look whether the internet answers
    Scan,     // lists the networks in reach
    Try,      // the network and password typed (HubUi::takeWlan), stored if it works
    Use,      // b: index of a stored network, connects to it
    Keep,     // stores the network of the last trial though it was not found
    Forget,   // b: index of a stored network
    Give,     // the list to every device of the network
    Discard,  // drops the last trial and its password
};

struct WlanSeen {
    // Old: only WEP or WPA, which the devices do not take. Login: a company
    // network that asks for a user name.
    enum class Lock : uint8_t { Open, Locked, Old, Login };
    char ssid[33];
    int8_t rssi;
    Lock lock;
    bool usable() const { return lock == Lock::Open || lock == Lock::Locked; }
    // 1 to 4 bars.
    uint8_t bars() const { return rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1; }
};

struct HubWlanView {
    static constexpr uint8_t kNets = 5;   // as MAX_WIFI_NETWORKS
    static constexpr uint8_t kSeen = 24;  // the strongest of a scan

    enum class Link : uint8_t { Off, Trying, On };
    // Behind the WiFi: Portal answers with a page of its own (a login in the
    // browser), None nothing.
    enum class Net : uint8_t { Unknown, Checking, Yes, Portal, None };
    enum class Scan : uint8_t { Idle, Running, Done, Failed };
    // The last network typed or picked. Stopped: a session or an update took
    // the radio.
    enum class Trial : uint8_t {
        None,
        Running,
        Works,
        NotFound,
        NoAnswer,
        Refused,
        Stopped,
    };

    uint8_t stored = 0;
    char names[kNets][33] = {};
    Link link = Link::Off;
    char now[33] = {};   // the network connected to
    bool moved = false;  // the connection just put the hub on another channel
    uint8_t channel = 0;
    Net net = Net::Unknown;
    uint8_t last = 0;  // fleet::WifiState of the last round over the stored networks

    Scan scan = Scan::Idle;
    uint8_t seenCount = 0;
    WlanSeen seen[kSeen] = {};

    Trial trial = Trial::None;
    char trialName[33] = {};

    uint8_t tag = 0;       // of the hub's list (core/WifiShare.h), 0 = none
    bool shared = false;   // the list is the one handed out last
    bool giving = false;   // it goes out right now
    bool follows = false;  // the hub stands on another hub's channel, WiFi off
    bool session = false;  // WiFi is off in a session

    int8_t indexOf(const char* ssid) const {
        for (uint8_t i = 0; i < stored; i++)
            if (strcmp(names[i], ssid) == 0) return (int8_t)i;
        return -1;
    }
};

// One network of a scan into the list: once per name with its strongest
// access point, the strongest first, the weakest out when it is full.
inline void wlanAdd(HubWlanView& v, const char* ssid, int8_t rssi, WlanSeen::Lock lock) {
    if (!ssid[0] || strlen(ssid) >= sizeof(v.seen[0].ssid)) return;
    uint8_t at = 0;
    while (at < v.seenCount && strcmp(v.seen[at].ssid, ssid) != 0) at++;
    if (at < v.seenCount) {
        if (v.seen[at].rssi >= rssi) return;
        for (; at + 1 < v.seenCount; at++) v.seen[at] = v.seen[at + 1];
        v.seenCount--;
    }
    uint8_t to = 0;
    while (to < v.seenCount && v.seen[to].rssi >= rssi) to++;
    if (to >= HubWlanView::kSeen) return;
    if (v.seenCount < HubWlanView::kSeen) v.seenCount++;
    for (uint8_t i = (uint8_t)(v.seenCount - 1); i > to; i--) v.seen[i] = v.seen[i - 1];
    WlanSeen& s = v.seen[to];
    memset(&s, 0, sizeof(s));
    strcpy(s.ssid, ssid);
    s.rssi = rssi;
    s.lock = lock;
}

// The answer of http://api.github.com, where the updates are looked up:
// GitHub itself sends every plain request on to https. Any other page comes
// from the WiFi's own login. status 0: no answer; httpsOpen: port 443 takes a
// connection (some networks let only that through).
inline HubWlanView::Net wlanNet(int status, const char* location, bool httpsOpen) {
    using Net = HubWlanView::Net;
    if (status <= 0) return httpsOpen ? Net::Yes : Net::None;
    static const char kHome[] = "https://api.github.com";
    const size_t n = sizeof(kHome) - 1;
    const bool on = location && strncasecmp(location, kHome, n) == 0 &&
                    (location[n] == '\0' || location[n] == '/' || location[n] == ':');
    return status >= 301 && status <= 308 && on ? Net::Yes : Net::Portal;
}

// Status and Location out of the head of an HTTP answer, 0 when it is none.
inline int wlanHttpHead(const char* head, char* location, size_t len) {
    location[0] = '\0';
    int status = 0;
    if (sscanf(head, "HTTP/%*d.%*d %d", &status) != 1) return 0;
    for (const char* p = strchr(head, '\n'); p; p = strchr(p, '\n')) {
        p++;
        if (strncasecmp(p, "location:", 9) != 0) continue;
        p += 9;
        while (*p == ' ') p++;
        size_t n = strcspn(p, "\r\n");
        if (n >= len) n = len - 1;
        memcpy(location, p, n);
        location[n] = '\0';
        break;
    }
    return status;
}

// A password the devices can use: none (an open network), or 8 to 63 bytes.
inline bool wlanPassOk(const char* pass) {
    size_t n = strlen(pass);
    return n == 0 || (n >= 8 && n <= 63);
}

// ── Devices that were off ────────────────────────────────────────────────────
// The hub sends its list again when it hears a device whose FleetStatus names
// another one: at the first status after a pause that grows with every try.
// A device in another hub's session or out of reach for our frames costs one
// short burst every ten minutes at most.
class WlanAgain {
   public:
    static constexpr uint8_t kMax = 48;
    static constexpr uint32_t kGapMs[5] = {15000, 30000, 60000, 300000, 600000};

    // The list changed: every device starts over.
    void reset() { _count = 0; }

    // A device heard at heardMs that reports another list (or none). True
    // when the list should go out for it; note it with sent().
    bool due(const uint8_t* mac, uint32_t heardMs, uint32_t now) {
        Rec* r = _find(mac);
        if (!r) return true;
        // Heard again since the last burst: before that it had no chance.
        if ((int32_t)(heardMs - r->at) <= 0) return false;
        return now - r->at >= kGapMs[r->step];
    }
    void sent(const uint8_t* mac, uint32_t now) {
        Rec* r = _find(mac);
        if (r) {
            if (r->step + 1 < 5) r->step++;
        } else {
            r = _slot(now);
            memcpy(r->mac, mac, 6);
            r->step = 0;
        }
        r->at = now;
    }

   private:
    struct Rec {
        uint8_t mac[6];
        uint8_t step;
        uint32_t at;
    };
    Rec _rec[kMax] = {};
    uint8_t _count = 0;

    Rec* _find(const uint8_t* mac) {
        for (uint8_t i = 0; i < _count; i++)
            if (memcmp(_rec[i].mac, mac, 6) == 0) return &_rec[i];
        return nullptr;
    }
    Rec* _slot(uint32_t now) {
        if (_count < kMax) return &_rec[_count++];
        Rec* old = &_rec[0];
        for (Rec& r : _rec)
            if (now - r.at > now - old->at) old = &r;
        return old;
    }
};

// ── Words ────────────────────────────────────────────────────────────────────
// The row WLAN in Einstellungen: the network and its state.
inline void wlanRow(const HubWlanView& w, char* out, size_t len) {
    using T = HubWlanView::Trial;
    if (w.link == HubWlanView::Link::On)
        snprintf(out, len, "%s%s", w.now,
                 w.net == HubWlanView::Net::None     ? ", ohne Internet"
                 : w.net == HubWlanView::Net::Portal ? ", Anmeldung fehlt"
                                                     : ", verbunden");
    else if (w.trial == T::Running)
        snprintf(out, len, "%s, verbindet …", w.trialName);
    else if (!w.stored)
        snprintf(out, len, "noch keins");
    else if (w.session)
        snprintf(out, len, "%s, gemerkt", w.names[0]);
    else if (w.link == HubWlanView::Link::Trying)
        snprintf(out, len, "%s, verbindet …", w.names[0]);
    else
        snprintf(out, len, "%s%s", w.names[0],
                 w.last == (uint8_t)fleet::WifiState::Refused    ? ", kommt nicht hinein"
                 : w.last == (uint8_t)fleet::WifiState::NotFound ? ", nicht gefunden"
                                                                 : ", nicht verbunden");
}

// The state on the sheet: a line (head) and what it means (text). warn: the
// line in the accent colour.
struct WlanWords {
    char head[72];
    char text[176];
    bool warn;
};
inline void wlanWords(const HubWlanView& w, WlanWords& out) {
    using T = HubWlanView::Trial;
    using N = HubWlanView::Net;
    out.head[0] = out.text[0] = '\0';
    out.warn = false;
    // The name stands last in the head, where a long one may be cut short.
    auto put = [&out](bool warn, const char* head, const char* text, const char* name) {
        snprintf(out.head, sizeof(out.head), head, name);
        snprintf(out.text, sizeof(out.text), text, name);
        out.warn = warn;
    };
    const char* first = w.stored ? w.names[0] : "";
    switch (w.trial) {
        case T::Running:
            return put(false, "Verbinde mit %s", "Das dauert bis zu 30 Sekunden.", w.trialName);
        case T::NotFound:
            return put(true, "WLAN nicht gefunden",
                       "%s ist nicht in Reichweite oder sendet nur auf 5 GHz. Nötig sind 2,4 GHz.",
                       w.trialName);
        case T::NoAnswer:
            return put(true, "WLAN antwortet nicht",
                       "Geh näher an den Router von %s oder versuch es noch einmal.", w.trialName);
        case T::Refused:
            return put(true, "Passwort passt nicht", "%s lässt den Hub nicht hinein.", w.trialName);
        case T::Stopped:
            return put(true, "WLAN nicht geprüft",
                       "Bei %s kam eine Sitzung oder ein Update dazwischen.", w.trialName);
        default:
            break;
    }
    if (w.link == HubWlanView::Link::On) {
        const char* text = w.net == N::Yes        ? "Das Internet geht."
                           : w.net == N::Portal   ? "Das WLAN verlangt eine Anmeldung im Browser. "
                                                    "Damit klappen keine Updates."
                           : w.net == N::None     ? "Das Internet fehlt. Updates klappen so nicht."
                           : w.net == N::Checking ? "Internet wird geprüft …"
                                                  : "";
        put(w.net == N::Portal || w.net == N::None, "Verbunden mit %s", "", w.now);
        snprintf(
            out.text, sizeof(out.text), "Kanal %u. %s%s", w.channel, text,
            w.moved && !out.warn ? " Die Geräte finden den Hub in etwa einer Minute wieder." : "");
        return;
    }
    if (!w.stored) return put(false, "Noch kein WLAN", "Such dein WLAN und tippe es an.", "");
    if (w.session) return put(false, "Gemerkt: %s", "In einer Sitzung ist das WLAN aus.", first);
    if (w.follows)
        return put(false, "Gemerkt: %s",
                   "Dieser Hub steht auf dem Kanal eines anderen Hubs. Ins WLAN geht er nur für "
                   "Updates.",
                   first);
    if (w.link == HubWlanView::Link::Trying) return put(false, "Verbinde mit %s", "", first);
    if (w.last == (uint8_t)fleet::WifiState::Refused)
        return put(true, "Passwort passt nicht", "%s lässt den Hub nicht hinein.", first);
    if (w.last == (uint8_t)fleet::WifiState::NotFound)
        return put(false, "WLAN nicht gefunden",
                   "Der Hub sucht %s weiter. Es muss auf 2,4 GHz senden.", first);
    put(false, "Gemerkt: %s", "Gerade nicht verbunden.", first);
}

}  // namespace display

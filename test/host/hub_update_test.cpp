// Host test of the hub's updates for the whole kit (src/display/HubUpdate.h):
// when it looks for a new version and what it takes for one, and the queue:
// three at a time, the hub last, lost commands, devices that vanish, broken
// downloads, low batteries, a session in between, the hub's own restart.
#include <assert.h>
#include <stdio.h>

#include <initializer_list>

#include "display/HubUpdate.h"

using namespace display;
using fleet::Update;
using fleet::UpdateError;
using State = HubUpdateQueue::State;

namespace {

fwver::Version ver(const char* s) {
    fwver::Version v;
    assert(fwver::parse(s, v));
    return v;
}

// ── The look ─────────────────────────────────────────────────────────────────
void onlyNewerOfTheSameSource() {
    fwver::Version f;
    char tag[16];
    const fwver::Version rel = ver("1.2.0"), pr = ver("1.0.0-pr.618.507"), dev = ver("1.0.0-dev");
    assert(!strcmp(updSource(rel, tag, sizeof(tag)), ""));
    assert(!strcmp(updSource(pr, tag, sizeof(tag)), "pr-618"));
    assert(!updSource(dev, tag, sizeof(tag)));
    assert(!updSource(ver("2026.06.22.0"), tag, sizeof(tag)));

    assert(updFound(rel, "1.3.0", f) == UpdLook::New && f.minor == 3);
    assert(updFound(rel, "v2.0.0", f) == UpdLook::New);
    assert(updFound(rel, "1.2.0", f) == UpdLook::Current);
    assert(updFound(rel, "1.1.9", f) == UpdLook::Current);  // never back
    assert(updFound(rel, "1.3.0-pr.618.9", f) == UpdLook::NoAnswer);
    assert(updFound(pr, "1.0.0-pr.618.508", f) == UpdLook::New);
    assert(updFound(pr, "1.0.0-pr.618.507", f) == UpdLook::Current);
    assert(updFound(pr, "1.0.0-pr.618.90", f) == UpdLook::Current);
    assert(updFound(pr, "1.0.0-pr.700.900", f) == UpdLook::NoAnswer);
    assert(updFound(pr, "1.0.0", f) == UpdLook::NoAnswer);
    assert(updFound(rel, "<!DOCTYPE html>", f) == UpdLook::NoAnswer);
    assert(updFound(rel, "", f) == UpdLook::NoAnswer);
}

void looksOnceADay() {
    UpdLookTimer t;
    uint32_t now = 0xFFFFFFFFu - 60000;  // across the wrap of millis()
    assert(!t.due(false, true, now));
    assert(!t.due(true, true, now += 1000));
    assert(!t.due(true, true, now += 10000));
    assert(!t.due(true, false, now += 10000));  // a session
    assert(t.due(true, true, now += 1000));
    t.done(false, now);
    assert(!t.due(true, true, now += UpdLookTimer::kAgainMs - 1));
    assert(t.due(true, true, now += 1));
    t.done(true, now);
    assert(!t.due(true, true, now += UpdLookTimer::kAgainMs));
    assert(t.due(true, true, now += UpdLookTimer::kDayMs));
    // A connection that just came back settles first.
    assert(!t.due(false, true, now));
    assert(!t.due(true, true, now += 1));
    assert(t.due(true, true, now += UpdLookTimer::kSettleMs));
}

// ── The queue ────────────────────────────────────────────────────────────────
struct Dev {
    uint8_t mac[6];
    UpdSeen s;
    bool deaf = false;   // gets no commands
    bool off = false;    // sends nothing
    uint8_t breaks = 0;  // downloads that break off
    UpdateError with = UpdateError::Download;
    uint32_t started = 0, step = 0, sentAt = 0;
    int got = 0;            // `update` commands
    bool uiBreaks = false;  // the filesystem does not make it the first time
    uint32_t infoAt = 0;    // when the hub knows the version of the new firmware
    bool rolls = false;     // the new firmware does not hold
};

struct World {
    HubUpdateQueue q;
    Dev d[16];
    uint8_t n = 0;
    uint32_t now = 1000;
    int selfStarts = 0, most = 0, sends = 0;
    bool selfOk = true, held = false, full = false;
    uint8_t self[6] = {9, 9, 9, 9, 9, 9};
    UpdSeen me;

    void dev(uint8_t count) {
        for (uint8_t i = 0; i < count; i++, n++) {
            const uint8_t m[6] = {1, 2, 3, 4, 5, (uint8_t)(n + 1)};
            memcpy(d[n].mac, m, 6);
            status(d[n]);
            d[n].s.version = true;
        }
        me.known = me.version = true;
    }
    void status(Dev& x) {
        if (x.off) return;
        x.s.known = true;
        x.s.heardMs = now;
        x.sentAt = now;
    }
    void begin(bool withSelf = true) {
        q.start(ver("1.1.0"), now);
        if (withSelf) q.add(self, true, false, now);
        for (uint8_t i = 0; i < n; i++) q.add(d[i].mac, false, false, now);
    }
    void command(Dev& x) {
        x.got++;
        if (x.deaf || x.off || x.started) return;
        if (x.s.lowBattery) {
            x.s.update = (uint8_t)Update::Failed;
            x.s.error = (uint8_t)UpdateError::LowBattery;
            return status(x);
        }
        x.started = now;
        x.step = 0;
        x.s.update = (uint8_t)Update::Checking;
        x.s.error = 0;
        x.s.pct = 0;
        status(x);
    }
    // What a device does in 500 ms: 5 s lookup, 60 s download, 10 s restart.
    void live(Dev& x) {
        if (x.off) return;
        if (x.started) {
            const uint32_t t = now - x.started;
            const bool ui = x.s.newest;
            if (x.step == 0 && t >= 5000) {
                x.step = 1;
                x.s.update = (uint8_t)Update::Downloading;
                status(x);
            } else if (x.step == 1 && t >= 35000 && x.breaks && !ui) {
                x.breaks--;
                x.started = 0;
                x.s.update = (uint8_t)Update::Failed;
                x.s.error = (uint8_t)x.with;
                status(x);
            } else if (x.step == 1 && t >= 65000) {
                x.step = 2;
                x.s.update = (uint8_t)Update::Installing;
                status(x);
            } else if (x.step == 2 && t >= 75000) {
                x.started = 0;
                x.s.update = (uint8_t)Update::Idle;
                x.s.error = x.uiBreaks ? (uint8_t)UpdateError::Download : 0;
                x.uiBreaks = false;
                if (!ui) x.s.version = false, x.infoAt = now + 6000;
                status(x);
            } else if (x.step == 1 && now - x.sentAt >= 3000) {
                x.s.pct = (uint8_t)((t - 5000) * 100 / 60000);
                status(x);
            }
        }
        if (x.infoAt && now >= x.infoAt) {
            x.infoAt = 0;
            x.s.version = x.s.newest = true;
            if (x.rolls) x.step = now;
        }
        if (x.rolls && x.s.newest && now - x.step >= 15000) {
            x.s.newest = false;
            x.s.update = (uint8_t)Update::Failed;
            x.s.error = (uint8_t)UpdateError::RolledBack;
            status(x);
        }
        if (now - x.sentAt >= 30000) status(x);
    }
    void run(uint32_t ms) {
        // The hub's own update restarts it: the clock stands then.
        const int starts = selfStarts;
        for (uint32_t end = now + ms; now < end && selfStarts == starts;) {
            now += 500;
            int busy = 0;
            for (uint8_t i = 0; i < n; i++) {
                live(d[i]);
                busy += d[i].started && d[i].step < 2;
            }
            if (busy > most) most = busy;
            me.heardMs = now - now % 30000;
            q.tick(
                held,
                [this](const uint8_t* mac, UpdSeen& s) {
                    if (!memcmp(mac, self, 6)) s = me;
                    for (uint8_t i = 0; i < n; i++)
                        if (!memcmp(mac, d[i].mac, 6)) s = d[i].s;
                },
                [this](const uint8_t(*macs)[6], uint8_t count) {
                    if (full) return false;
                    assert(count <= HubUpdateQueue::kSlots);
                    sends++;
                    for (uint8_t k = 0; k < count; k++)
                        for (uint8_t i = 0; i < n; i++)
                            if (!memcmp(macs[k], d[i].mac, 6)) command(d[i]);
                    return true;
                },
                [this]() {
                    // The devices first.
                    for (uint8_t i = 0; i < n; i++) {
                        const UpdStep k = q.find(d[i].mac)->step;
                        assert(k == UpdStep::Done || k == UpdStep::Failed);
                    }
                    selfStarts++;
                    return selfOk;
                },
                now);
        }
    }
    const UpdItem& of(uint8_t i) { return *q.find(d[i].mac); }
};

void threeAtATimeTheHubLast() {
    World w;
    w.dev(11);
    w.begin();
    assert(w.q.count() == 12 && w.q.item(11).self);
    assert(!w.q.add(w.d[0].mac, false, false, w.now));  // once
    w.run(20000);
    HubUpdateQueue::Sum s = w.q.sum();
    assert(s.all == 12 && s.load == 3 && s.wait == 9 && !s.done);
    char t[96];
    updProgress(s, t, sizeof(t));
    assert(!strcmp(t, "0 von 12 fertig, 3 laden, 9 warten"));
    w.run(900000);
    assert(w.most == 3);
    for (uint8_t i = 0; i < 11; i++) assert(w.d[i].got == 1 && w.of(i).step == UpdStep::Done);
    assert(w.selfStarts == 1 && w.q.active());
    assert(w.q.item(11).step == UpdStep::Sent);
}

void aFullSenderWaits() {
    World w;
    w.dev(2);
    w.full = true;
    w.begin(false);
    w.run(10000);
    assert(w.of(0).step == UpdStep::Wait && w.d[0].got == 0);
    w.full = false;
    w.run(200000);
    assert(w.q.state() == State::Over && w.q.sum().done == 2);
}

void lostCommandsGoAgain() {
    World w;
    w.dev(1);
    w.d[0].deaf = true;
    w.begin(false);
    w.run(5000);
    assert(w.d[0].got == 1);
    w.run(35000);  // its next status shows that nothing began
    assert(w.d[0].got == 2);
    w.d[0].deaf = false;
    w.run(300000);
    assert(w.of(0).step == UpdStep::Done && w.of(0).tries == 0);

    // Never hears it: three sends a try, three tries, then the reason.
    World x;
    x.dev(1);
    x.d[0].deaf = true;
    x.begin(false);
    x.run(1500000);
    assert(x.of(0).step == UpdStep::Failed && x.of(0).why == kUpdSilent);
    assert(x.d[0].got == 9 && x.q.state() == State::Over);
}

void brokenDownloadsComeAgain() {
    {
        World w;
        w.dev(1);
        w.d[0].breaks = 2;
        w.begin(false);
        w.run(40000);
        assert(w.of(0).step == UpdStep::Pause && w.of(0).tries == 1);
        char t[64];
        updItemText(w.of(0), t, sizeof(t));
        assert(!strcmp(t, "gleich noch einmal"));
        w.run(700000);
        assert(w.d[0].got == 3 && w.of(0).step == UpdStep::Done);
    }
    World w;
    w.dev(4);
    w.d[1].breaks = 9;
    w.begin(false);
    w.run(1200000);
    assert(w.q.state() == State::Over && w.q.sum().failed == 1 && w.q.sum().done == 3);
    assert(w.d[1].got == 3 && w.of(1).why == (uint8_t)UpdateError::Download);
    // Noch einmal: only that one.
    w.d[1].breaks = 0;
    assert(w.q.again(w.now));
    assert(!w.q.again(w.now));
    w.run(300000);
    assert(w.d[1].got == 4 && w.d[0].got == 1 && w.q.sum().done == 4);
}

void someReasonsEndIt() {
    for (UpdateError e : {UpdateError::NoWifi, UpdateError::NoFile}) {
        World w;
        w.dev(1);
        w.d[0].breaks = 1;
        w.d[0].with = e;
        w.begin(false);
        w.run(60000);
        assert(w.of(0).step == UpdStep::Failed && w.of(0).why == (uint8_t)e);
        assert(w.d[0].got == 1);
    }
}

void lowBatteryWaitsForPower() {
    World w;
    w.dev(5);
    w.d[0].s.lowBattery = true;
    w.begin(false);
    w.run(20000);
    assert(w.of(0).step == UpdStep::Failed && w.d[0].got == 0);
    char t[64];
    updItemText(w.of(0), t, sizeof(t));
    assert(!strcmp(t, "Akku zu schwach, erst laden"));
    assert(w.q.sum().load == 3);  // it takes no place
    w.d[0].s.lowBattery = false;  // on the charger, while the others load
    w.run(600000);
    assert(w.of(0).step == UpdStep::Done && w.q.sum().done == 5);
}

void aDeviceThatVanishes() {
    World w;
    w.dev(4);
    w.d[0].off = true;  // out of reach from the start
    w.begin(false);
    w.run(3000);
    // It vanished while it downloaded.
    w.run(30000);
    w.d[1].off = true;
    w.run(800000);
    assert(w.of(2).step == UpdStep::Done && w.of(3).step == UpdStep::Done);
    w.run(1500000);
    assert(w.of(0).step == UpdStep::Failed && w.of(0).why == kUpdAway);
    assert(w.of(1).step == UpdStep::Failed && w.of(1).why == kUpdAway);
    assert(w.q.state() == State::Over);

    // Back while the others still load: it gets its turn.
    World x;
    x.dev(8);
    x.d[0].off = true;
    x.d[0].s.heardMs = x.now - HubUpdateQueue::kAwayMs;
    x.d[2].breaks = 2;
    x.begin(false);
    x.run(HubUpdateQueue::kGiveUpMs + 2000);
    assert(x.of(0).step == UpdStep::Failed && x.of(0).why == kUpdAway && x.q.active());
    x.d[0].off = false;
    x.run(900000);
    assert(x.of(0).step == UpdStep::Done && x.q.sum().done == 8);
}

void theOldVersionCameBack() {
    World w;
    w.dev(1);
    w.d[0].rolls = true;
    w.begin(false);
    w.run(90000);
    assert(w.of(0).step == UpdStep::Trial);
    w.run(60000);
    assert(w.of(0).step == UpdStep::Failed);
    assert(w.of(0).why == (uint8_t)UpdateError::RolledBack && w.d[0].got == 1);
}

void aSessionHoldsIt() {
    World w;
    w.dev(6);
    w.begin();
    w.run(20000);
    assert(w.sends > 0);
    w.held = true;
    w.run(1000);
    const int sends = w.sends;
    // In the session nobody is heard; the three that loaded end by themselves.
    w.run(3600000);
    assert(w.q.state() == State::Held && w.sends == sends && w.selfStarts == 0);
    w.held = false;
    w.run(50000);
    assert(w.sends == sends);  // the devices come back first
    w.run(700000);
    for (uint8_t i = 0; i < 6; i++) assert(w.of(i).step == UpdStep::Done);
    assert(w.selfStarts == 1);
}

void theFilesystemComesLater() {
    World w;
    w.dev(1);
    w.d[0].uiBreaks = true;
    w.begin(false);
    w.run(130000);
    assert(w.d[0].got == 2);  // the same command brings the rest
    w.run(200000);
    assert(w.of(0).step == UpdStep::Done && !w.of(0).uiMissing);
    // One that runs the new version already and lacks only that.
    World x;
    x.dev(1);
    x.d[0].s.newest = true;
    x.d[0].s.error = (uint8_t)UpdateError::Download;
    x.d[0].deaf = true;
    x.q.start(ver("1.1.0"), x.now);
    x.q.add(x.d[0].mac, false, true, x.now);
    x.run(200000);
    assert(x.of(0).step == UpdStep::Done && x.of(0).uiMissing && x.d[0].got == 1);
    char t[64];
    updItemText(x.of(0), t, sizeof(t));
    assert(!strcmp(t, "fertig, Weboberfläche fehlt"));
}

void anUpdateOfItsOwnCounts() {
    World w;
    w.dev(4);
    w.command(w.d[3]);
    w.begin(false);
    w.run(10000);
    assert(w.of(3).step == UpdStep::Load && w.q.sum().load == 3);
    w.run(400000);
    assert(w.q.sum().done == 4 && w.most == 3);
}

void latecomersJoin() {
    World w;
    w.dev(2);
    w.begin();
    w.run(30000);
    w.dev(1);
    assert(w.q.add(w.d[2].mac, false, false, w.now));
    assert(w.q.item(w.q.count() - 1).self);
    w.run(400000);
    assert(w.of(2).step == UpdStep::Done && w.selfStarts == 1);
}

// The hub restarts for its own update and for other reasons.
void theHubRestarts() {
    uint8_t mem[HubUpdateQueue::kStoreMax];
    World w;
    w.dev(5);
    w.d[4].breaks = 1;
    w.begin();
    w.run(100000);
    const size_t n = w.q.store(mem);
    assert(n <= sizeof(mem));
    {
        // A crash: it goes on by itself.
        World x = w;
        x.q = HubUpdateQueue();
        assert(x.q.load(mem, n, false, x.now) && x.q.state() == State::Run);
        x.run(900000);
        assert(x.q.sum().done == 5 && x.selfStarts == 1);
        for (uint8_t i = 0; i < 4; i++) assert(x.d[i].got == 1);
        assert(x.d[4].got == 2);
    }
    {
        // Switched off: it waits for the button.
        World x = w;
        x.q = HubUpdateQueue();
        assert(x.q.load(mem, n, true, x.now) && x.q.state() == State::Broken);
        const int sends = x.sends;
        x.run(60000);
        assert(x.sends == sends);
        x.q.resume(x.now);
        x.run(900000);
        assert(x.q.sum().done == 5);
    }
    // Its own update.
    w.run(900000);
    assert(w.selfStarts == 1);
    const size_t m = w.q.store(mem);
    {
        World x = w;
        x.q = HubUpdateQueue();
        assert(x.q.load(mem, m, false, x.now));
        x.me.newest = true;
        x.run(120000);
        assert(x.q.state() == State::Over && x.q.sum().done == 6 && x.selfStarts == 1);
        // The result stays over a restart, not over switching off.
        const size_t o = x.q.store(mem);
        HubUpdateQueue y;
        assert(y.load(mem, o, false, 0) && y.state() == State::Over);
        assert(!y.load(mem, o, true, 0));
    }
    {
        // It did not work: two more tries, each stored before the restart.
        const size_t k = w.q.store(mem);
        World x = w;
        size_t len = k;
        for (int i = 0; i < 6; i++) {
            x.q = HubUpdateQueue();
            assert(x.q.load(mem, len, false, x.now));
            x.me.update = (uint8_t)Update::Failed;
            x.me.error = (uint8_t)UpdateError::Lookup;
            const int was = x.selfStarts;
            for (int s = 0; s < 1200 && x.selfStarts == was; s++) x.run(500);
            len = x.q.store(mem);
        }
        assert(x.selfStarts == 3);
        assert(x.q.item(5).step == UpdStep::Failed);
        assert(x.q.item(5).why == (uint8_t)UpdateError::Lookup);
    }
    // Something else in the memory.
    HubUpdateQueue z;
    assert(!z.load(mem, 5, false, 0));
    mem[0] = 77;
    assert(!z.load(mem, m, false, 0));
}

void stopEndsIt() {
    World w;
    w.dev(5);
    w.begin();
    w.run(20000);
    w.q.stop();
    const int sends = w.sends;
    w.run(400000);
    assert(w.sends == sends && w.q.state() == State::Off && w.q.count() == 0);
}

// ── Words ────────────────────────────────────────────────────────────────────
void wordsFit() {
    HubUpdateQueue::Sum s;
    s.all = s.done = s.load = s.trial = s.wait = s.failed = 40;
    char t[96];
    updProgress(s, t, sizeof(t));
    assert(strlen(t) < sizeof(t) - 1);
    s = {};
    s.all = 5, s.done = 1, s.load = 1, s.trial = 1, s.wait = 1, s.failed = 1;
    updProgress(s, t, sizeof(t));
    assert(!strcmp(t, "1 von 5 fertig, 1 lädt, 1 startet neu, 1 wartet, 1 nicht geklappt"));
    HubUpdView u;
    for (uint8_t l = 0; l <= (uint8_t)UpdLook::Gone; l++) {
        u.look = (UpdLook)l;
        u.found = ver("255.255.255-pr.65535.4294967");
        UpdLookWords w;
        updLookWords(u, w);
        assert(w.head[0] && strlen(w.head) < sizeof(w.head) - 1);
        assert(strlen(w.text) < sizeof(w.text) - 1);
    }
    for (int why = 0; why < 80; why++) {
        UpdItem d = {};
        d.step = UpdStep::Pause;
        d.why = (uint8_t)why;
        updItemText(d, t, 64);
        assert(strlen(t) < 63);
    }
}

}  // namespace

int main() {
    onlyNewerOfTheSameSource();
    looksOnceADay();
    threeAtATimeTheHubLast();
    aFullSenderWaits();
    lostCommandsGoAgain();
    brokenDownloadsComeAgain();
    someReasonsEndIt();
    lowBatteryWaitsForPower();
    aDeviceThatVanishes();
    theOldVersionCameBack();
    aSessionHoldsIt();
    theFilesystemComesLater();
    anUpdateOfItsOwnCounts();
    latecomersJoin();
    theHubRestarts();
    stopEndsIt();
    wordsFit();
    printf("hub_update_test ok\n");
    return 0;
}

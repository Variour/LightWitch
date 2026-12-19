#pragma once
#include <stdint.h>

// Which sounds a device plays (docs/sound.md, "Regeln"). Pure logic: the
// SoundPlayer asks it for every sound, the host checks test it.
namespace sound {

enum class Source : uint8_t {
    Game,    // the device's own game sounds (src/game/GameSounds.h)
    Api,     // sent by the console or a game (link `game sound`, Buzzer API `sound.play`)
    Locate,  // the hub shows the device (fleet identify)
};

struct Context {
    bool sounder = false;   // the board has a piezo (PiezoPins.h)
    uint8_t volume = 0;     // 0-10, 0 = silent
    bool bridge = false;    // the console's gateway: it plays no game sounds
    bool dimmed = false;    // the fleet's dimmed mode (src/fleet/FleetConfig.h kDimMs)
    bool charging = false;  // charging mode
};

// Whether a sound from src may play now. Anonymity is the game's part: it
// sends no personal cue for an anonymous round or player (GameSounds.h).
inline bool mayPlay(Source src, const Context& c) {
    if (!c.sounder || c.volume == 0) return false;
    if (src == Source::Locate) return true;
    if (c.charging || c.bridge) return false;
    // Dimmed: only what the console or the game sends on purpose.
    if (src == Source::Game && c.dimmed) return false;
    return true;
}

// The Buzzer API's sounds per device: at most kApiBurst at once, refilled at
// kApiPerSecond. Keeps a runaway game from beeping without pause.
class ApiLimit {
   public:
    static constexpr uint8_t kApiBurst = 4;
    static constexpr uint8_t kApiPerSecond = 4;

    bool take(uint32_t now) {
        _refill(now);
        if (_tokens == 0) return false;
        _tokens--;
        return true;
    }

   private:
    uint8_t _tokens = kApiBurst;
    uint32_t _last = 0;
    bool _started = false;

    void _refill(uint32_t now) {
        if (!_started) {
            _started = true;
            _last = now;
            return;
        }
        uint32_t per = 1000 / kApiPerSecond;
        uint32_t n = (now - _last) / per;
        if (n == 0) return;
        _last += n * per;
        uint32_t t = _tokens + n;
        _tokens = t > kApiBurst ? kApiBurst : (uint8_t)t;
    }
};

}  // namespace sound

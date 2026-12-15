#pragma once
#include <stdint.h>

namespace fleet {

// USB power as the firmware acts on it: the charger's power-good bit, taken
// once it has held kUsbSettleMs (#580: a loose plug toggled it every
// 200-600 ms and the LEDs jumped between the charging and battery views).
// The first reading counts at once, so a device that starts on the cable
// starts in the charging view.
static constexpr uint32_t kUsbSettleMs = 1500;

class UsbSettle {
   public:
    // Feeds the raw power-good bit; returns the settled value.
    bool feed(bool raw, uint32_t now) {
        if (!_started) {
            _started = true;
            _settled = _pending = raw;
            _pendingMs = now;
            return _settled;
        }
        if (raw != _pending) {
            _pending = raw;
            _pendingMs = now;
        }
        if (_settled != _pending && now - _pendingMs >= kUsbSettleMs) _settled = _pending;
        return _settled;
    }

    bool settled() const { return _settled; }

   private:
    bool _started = false;
    bool _settled = false;
    bool _pending = false;
    uint32_t _pendingMs = 0;
};

}  // namespace fleet

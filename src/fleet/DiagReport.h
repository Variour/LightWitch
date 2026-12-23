#pragma once
#include <stdint.h>

#include "Rest.h"

// What a device adds to its status for the logs (LightWitch #601, #602): the
// rest state and its radio counters since the start. The last field of
// FleetStatus (outside a session) and QuizStatus (in one). A device on an
// earlier firmware sends the frame without it: state is 0 then.
namespace fleet {

static constexpr uint8_t kDiagRest = 0x0F;      // DiagReport::state: Rest, 0 = unknown
static constexpr uint8_t kDiagKnown = 1u << 7;  // the report is there

struct __attribute__((packed)) DiagReport {
    uint8_t state;     // kDiagKnown | Rest (provisional)
    uint8_t switches;  // parent changes since the start, 255 is followed by 0
    uint16_t failed;   // unicasts without an ACK since the start, 65535 is followed by 0
};
static_assert(sizeof(DiagReport) == 4, "DiagReport layout");

inline bool diagKnown(const DiagReport& r) { return (r.state & kDiagKnown) != 0; }
inline uint8_t diagRest(const DiagReport& r) { return diagKnown(r) ? r.state & kDiagRest : 0; }

// How far a counter of the report moved since `before`. A smaller value is a
// restarted device: it counts from 0 again.
inline uint16_t diagDelta(uint16_t before, uint16_t now) {
    return now >= before ? (uint16_t)(now - before) : now;
}

}  // namespace fleet

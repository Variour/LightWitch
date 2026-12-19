#pragma once
#include <stdint.h>

// The piezo sounder's drive pins. Only Buzzerboard rev 2 has one (owner,
// 2026-12-08: rev 1 never gets sound): BZ1 Murata PKLCS1212E4001 between
// GPIO19 (P) and GPIO20 (N), each through 1 kOhm (board repo 729aae0). The
// second footprint BZ2 (GPIO18 / GPIO21) is not fitted and not driven.
namespace sound {

#if defined(BOARD_BUZZERBOARD) && defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
static constexpr int8_t kPiezoPinP = 19;
static constexpr int8_t kPiezoPinN = 20;
#else
static constexpr int8_t kPiezoPinP = -1;
static constexpr int8_t kPiezoPinN = -1;
#endif

constexpr bool hasPiezo() { return kPiezoPinP >= 0 && kPiezoPinN >= 0; }

}  // namespace sound

#pragma once
#include <stdint.h>

#include "ButtonRoles.h"

// The Hall keys of the board this build targets. Buzzerboard rev 2 (board
// repo 729aae0): L1 = U6 TMAG5273B2 at 0x22 (top left), L2 = U7 TMAG5273D2
// at 0x44 (bottom left), on the board's I2C bus, INT on GND. No other board
// has Hall keys.
namespace hall {

static constexpr uint8_t kKeyCount = 2;

#if defined(BOARD_BUZZERBOARD) && defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
static constexpr bool kBoardHasHall = true;
#else
static constexpr bool kBoardHasHall = false;
#endif

static constexpr uint8_t kAddress[kKeyCount] = {0x22, 0x44};
static constexpr const char* kRole[kKeyCount] = {ButtonRole::L1, ButtonRole::L2};
static constexpr const char* kName[kKeyCount] = {"L1", "L2"};

}  // namespace hall

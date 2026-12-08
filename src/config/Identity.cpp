#include "Identity.h"

#include <Preferences.h>

#include "../version.h"
#include "BoardProfile.h"

namespace caps {

namespace {
const char* const kNs = "equip";
const char* const kKeySide = "side";

bool gLoaded = false;
bool gTouch = false;
Equipment gEquip;
Ident gIdent{};
bool gIdentValid = false;

void load() {
    if (gLoaded) return;
    gLoaded = true;
    Preferences p;
    if (p.begin(kNs, true)) {
        gEquip.side = p.getBool(kKeySide, false);
        p.end();
    }
}
}  // namespace

uint8_t ownBoard() {
#if defined(BOARD_HUB_C5_LCD35)
    return kBoardHubC5;
#elif defined(BOARD_HUB_S3_LCD35)
    return kBoardHubS3;
#elif defined(BOARD_BUZZERBOARD)
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV == 2
    return boardDetected() ? kBoardBuzzerRev2 : kBoardUnknown;
#else
    return boardDetected() ? kBoardBuzzerRev1 : kBoardUnknown;
#endif
#else
    return kBoardUnknown;
#endif
}

const Equipment& ownEquipment() {
    load();
    return gEquip;
}

bool storeEquipment(uint8_t entry, uint16_t value) {
    load();
    if (entry != kEquipSide) return false;
    bool on = value != 0;
    Preferences p;
    bool ok = p.begin(kNs, false) && p.putBool(kKeySide, on) > 0;
    p.end();
    if (!ok) return false;
    gEquip.side = on;
    gIdentValid = false;
    return true;
}

void setTouch(bool ok) {
    gTouch = ok;
    gIdentValid = false;
}

const Ident& own() {
    if (!gIdentValid) {
        load();
        Ident i{};
        fwver::parse(FW_VERSION, i.fw);
        i.board = ownBoard();
        i.caps = maskFor(i.board, gEquip, gTouch);
        gIdent = i;
        gIdentValid = true;
    }
    return gIdent;
}

}  // namespace caps

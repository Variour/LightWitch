#include "Identity.h"

#ifdef BOARD_BUZZERBOARD
#include <Preferences.h>
#endif

#include "../version.h"
#include "BoardProfile.h"

namespace caps {

namespace {
bool gTouch = false;
bool gVibration = false;
Equipment gEquip;
Ident gIdent{};
bool gIdentValid = false;

// Equipment in NVS: Buzzerboard builds only.
#ifdef BOARD_BUZZERBOARD
const char* const kNs = "equip";
const char* const kKeySide = "side";
bool gLoaded = false;

void load() {
    if (gLoaded) return;
    gLoaded = true;
    Preferences p;
    if (p.begin(kNs, true)) {
        gEquip.side = p.getBool(kKeySide, false);
        p.end();
    }
}
#else
void load() {}
#endif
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
#ifdef BOARD_BUZZERBOARD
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
#else
    (void)entry;
    (void)value;
    return false;
#endif
}

void setTouch(bool ok) {
    gTouch = ok;
    gIdentValid = false;
}

void setVibration(bool ok) {
    gVibration = ok;
    gIdentValid = false;
}

const Ident& own() {
    if (!gIdentValid) {
        load();
        Ident i{};
        fwver::parse(FW_VERSION, i.fw);
        i.board = ownBoard();
        i.caps = maskFor(i.board, gEquip, gTouch);
        if (gVibration && i.board == kBoardBuzzerRev2) i.caps |= kVibration;
        gIdent = i;
        gIdentValid = true;
    }
    return gIdent;
}

}  // namespace caps

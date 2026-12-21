#pragma once
#include "CapWords.h"

// This device's identity: firmware version, board, equipment and the
// capabilities that follow from them (docs/protocol.md, "Capabilities and
// equipment"). Equipment lives in NVS and survives updates.
namespace caps {

// The identity to report. The board is known once detectBoard() ran.
const Ident& own();

uint8_t ownBoard();
const Equipment& ownEquipment();

// Stores one equipment entry (kEquip*). Buzzerboard builds only; false
// elsewhere, for an unknown entry or when NVS fails.
bool storeEquipment(uint8_t entry, uint16_t value);

// Hub builds: whether the touch chip answered.
void setTouch(bool ok);

// Buzzerboard rev 2: whether the vibration motor's driver chip answered
// (docs/vibration.md); it adds `vibration`.
void setVibration(bool ok);

}  // namespace caps

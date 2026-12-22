#pragma once
#include <stdint.h>

namespace display {

// "Mitnehmen" (owner, 2026-12-21, docs/glossary.md): one step that brings a
// session's result to a laptop. It releases the result, then the S3 hub gives
// the SD card to the laptop on its cable, the C5 hub says how to read it;
// back at the hub it asks "Behalten oder löschen?". Pure: the screen shows
// the step and does what it names.
enum class TakeStep : uint8_t {
    NoCard,   // no SD card in the hub
    Release,  // the result goes to the released ones
    Failed,   // it could not
    Ask,      // a card with one part: the laptop sees every log; asks once
    Plug,     // waits for a laptop on the cable
    Give,     // the laptop gets the SD card
    There,    // it has it: where the file is
    Reader,   // no USB drive on this hub: card reader
    Back,     // the hub has it again: keep or delete?
};

struct TakeIn {
    bool drive;     // this hub is a USB drive (S3)
    bool card;      // the hub has the SD card (HubView::groupCard)
    bool atLaptop;  // the laptop has it (HubView::cardAtLaptop)
    bool offer;     // a laptop is there to get it (HubView::cardOffer)
    bool allLogs;   // it would see every log (HubView::cardLogs)
    bool told;      // that was said and agreed to
    bool released;  // the result is released, as the log stands
    bool failed;    // releasing took too long
    bool away;      // the card was at the laptop since the sheet opened
};

inline TakeStep takeStep(const TakeIn& t) {
    if (t.atLaptop) return TakeStep::There;
    if (!t.card) return TakeStep::NoCard;
    if (t.away) return TakeStep::Back;
    if (!t.released) return t.failed ? TakeStep::Failed : TakeStep::Release;
    if (!t.drive) return TakeStep::Reader;
    if (t.allLogs && !t.told) return TakeStep::Ask;
    return t.offer ? TakeStep::Give : TakeStep::Plug;
}

}  // namespace display

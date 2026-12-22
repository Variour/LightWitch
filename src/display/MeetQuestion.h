#pragma once
#include <stdint.h>

namespace display {

// One question of the quiz mode (src/display/HubQuiz.h), as the catalog has
// it: answers numbered 1-count, correct the catalog's answer number, 0 = it
// has none (a Kennenlernfrage; of a Skala the answers are its two poles).
struct QuizQuestion {
    uint8_t cat;
    char id[48];  // round.id
    char category[32];
    char question[204];
    char answers[4][84];
    uint8_t count;
    uint8_t correct;
    char solution[128];
};

// The Proberunde's question (owner, 2026-12-21): harmless, the same on every
// hub, without a card.
inline constexpr QuizQuestion kPracticeQ = {
    0, "", "Proberunde", "Leuchtet dein Buzzer?", {"Ja", "Nein"}, 2, 0, ""};

// A Kennenlernfrage (MeetCatalog.h, docs/glossary.md).
struct MeetQuestion {
    QuizQuestion q;
    bool scale;  // min to max; q.answers its poles, if it has any
    uint8_t min, max;
    bool anonymous;  // runs Anonym, whatever the settings line says
    uint32_t after;  // the Ja / Nein question that follows, 0 = none
};
static constexpr uint8_t kMeetCats = 24;
static constexpr uint8_t kMeetScaleMax = 24;  // HubView::kMaxValue

// Anlass: what the group is here for, in the order of the switch; the file's
// "anlass" names them.
static constexpr uint8_t kMeetWhens = 3;
static constexpr const char* kMeetWhenKey[kMeetWhens] = {"arbeit", "jugend", "freizeit"};
static constexpr const char* kMeetWhenName[kMeetWhens] = {"Arbeit", "Jugend", "Freizeit"};

}  // namespace display

// Host test: firmware versions, capability words and the identity frames.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/version_caps_test.cpp -o /tmp/vct
//   /tmp/vct
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/config/CapWords.h"
#include "../../src/fleet/FleetFrames.h"
#include "../../src/game/GameFrames.h"
#include "../../src/update/Version.h"

static fwver::Version v(const char* s) {
    fwver::Version out;
    bool ok = fwver::parse(s, out);
    if (!ok) {
        fprintf(stderr, "parse failed: %s\n", s);
        assert(false);
    }
    return out;
}

static int cmp(const char* a, const char* b) { return fwver::compare(v(a), v(b)); }

int main() {
    // Parsing and text.
    char buf[40];
    assert(strcmp(fwver::format(v("1.2.3"), buf, sizeof(buf)), "1.2.3") == 0);
    assert(strcmp(fwver::format(v("v1.2.3"), buf, sizeof(buf)), "1.2.3") == 0);
    assert(strcmp(fwver::format(v("1.0.0-pr.522.1234"), buf, sizeof(buf)), "1.0.0-pr.522.1234") ==
           0);
    assert(strcmp(fwver::format(v("1.0.0-dev"), buf, sizeof(buf)), "1.0.0-dev") == 0);
    assert(fwver::channelOf(v("2026.06.22.0")) == fwver::Channel::Legacy);
    assert(fwver::channelOf(v("v2026.07.25.312")) == fwver::Channel::Legacy);
    fwver::Version bad;
    assert(!fwver::parse("1.2", bad));
    assert(!fwver::parse("1.2.3-beta", bad));
    assert(!fwver::parse("256.0.0", bad));
    assert(!fwver::parse("1.0.0-pr.522", bad));
    assert(!fwver::parse("", bad));

    // Order.
    assert(cmp("1.0.0", "1.0.0") == 0);
    assert(cmp("1.0.1", "1.0.0") > 0);
    assert(cmp("1.1.0", "1.0.9") > 0);
    assert(cmp("2.0.0", "1.9.9") > 0);
    assert(cmp("1.0.0-pr.522.10", "1.0.0") < 0);
    assert(cmp("1.0.0-dev", "1.0.0-pr.522.10") < 0);
    assert(cmp("1.0.0-pr.530.11", "1.0.0-pr.522.10") > 0);
    assert(cmp("1.0.0-pr.522.10", "0.9.0") > 0);
    assert(cmp("2026.12.07.300", "0.0.1") < 0);
    assert(cmp("0.0.1", "2026.12.07.300") > 0);
    assert(cmp("2026.12.07.300", "2026.06.22.0") == 0);

    // Capability words and boards.
    assert(caps::bitOf("keys") == 0 && caps::bitOf("motor") == 13 && caps::bitOf("nope") == -1);
    for (uint8_t b = 0; b < caps::kWordCount; b++) assert(caps::bitOf(caps::word(b)) == b);
    assert(strcmp(caps::boardName(caps::kBoardBuzzerRev1), "buzzerboard-rev1") == 0);
    assert(strcmp(caps::boardName(200), "unknown") == 0);
    caps::Equipment none, side;
    side.side = true;
    uint32_t r1 = caps::maskFor(caps::kBoardBuzzerRev1, none, false);
    assert(!(r1 & caps::kSide) && !(r1 & caps::kSound) && (r1 & caps::kKeys) && (r1 & caps::kTilt));
    assert(caps::maskFor(caps::kBoardBuzzerRev1, side, false) & caps::kSide);
    uint32_t r2 = caps::maskFor(caps::kBoardBuzzerRev2, none, false);
    assert((r2 & caps::kSide) && (r2 & caps::kHall) && (r2 & caps::kSound));
    // Every buzzer has the help key (rev 2: R1; rev 1: Up + Down held).
    assert((r1 & caps::kHelp) && (r2 & caps::kHelp) && caps::bitOf("help") == 14);
    assert(caps::maskFor(caps::kBoardHubC5, none, true) == (caps::kDisplay | caps::kTouch));
    assert(caps::maskFor(caps::kBoardHubS3, none, false) == (caps::kDisplay | caps::kBattery));
    assert(caps::maskFor(caps::kBoardUnknown, side, true) == 0);
    caps::Ident zero{};
    assert(!caps::known(zero));
    caps::Ident id{};
    id.fw = v("1.0.0");
    assert(caps::known(id));

    // Frames from 1.0 on: QuizStatus always carries the identity, longer
    // frames of later versions are read up to the known fields.
    game::QuizStatusMsg st{};
    st.h.type = game::kMsgQuizStatus;
    st.h.proto = game::kProto;
    st.ident = id;
    uint8_t raw[sizeof(st) + 4] = {};
    memcpy(raw, &st, sizeof(st));
    assert(game::quizFrameLenOk(raw, sizeof(st)));
    assert(game::quizFrameLenOk(raw, sizeof(st) + 4));
    // Without the power report (firmware before 2026-12-08): still read.
    assert(game::quizFrameLenOk(raw, game::kStatusLenNoPower));
    assert(!game::quizFrameLenOk(raw, game::kStatusLenNoPower - 1));
    game::QuizStatusMsg back{};
    assert(game::decodeFrame(raw, sizeof(st) + 4, game::kMsgQuizStatus, back));
    assert(caps::known(back.ident) && fwver::compare(back.ident.fw, id.fw) == 0);

    // FleetInfo of pre-1.0 firmware (device lists): without the identity,
    // read with a zero identity.
    fleet::FleetInfoMsg info{};
    info.type = fleet::kMsgFleetInfo;
    info.proto = fleet::kProto;
    info.ident = id;
    uint8_t rawInfo[sizeof(info)];
    memcpy(rawInfo, &info, sizeof(info));
    fleet::FleetInfoMsg infoBack{};
    assert(
        fleet::decodeFleetFrame(rawInfo, fleet::kInfoLenNoIdent, fleet::kMsgFleetInfo, infoBack));
    assert(!caps::known(infoBack.ident));
    assert(fleet::decodeFleetFrame(rawInfo, sizeof(info), fleet::kMsgFleetInfo, infoBack));
    assert(caps::known(infoBack.ident));
    assert(!fleet::decodeFleetFrame(rawInfo, sizeof(info) - 1, fleet::kMsgFleetInfo, infoBack));

    printf("version_caps_test: ok\n");
    return 0;
}

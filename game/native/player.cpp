// player.cpp - one fixed player named "Player1", no intro cinematic, no credits.
//
// The game keeps up to six player profiles in dfvplr.sav (0x00a146e8, 0x655c
// bytes each); 0x00a34828 points at the current one. A profile holds the
// player's name (+0x04, 16 bytes), controls, options, campaign progress and
// stats. The main menu's Player Info screen and the current-player line are
// gone (see video_options.cpp), so whichever profile was last chosen stays in
// use for good and is named "Player1". Multiplayer would show that name too.
//
// Two flags in the profile were toggled by the Options Credits tab, which is
// gone too: +0x23ec "Play Intro Cinematic" (-1 on a new profile, meaning play
// once) and +0x23f0 "Play Credits". Both are cleared where the game reads them:
// - 0x004da560 loads the player profiles; startup (0x004d7620) checks +0x23ec
//   right after it to decide whether to play dfbhdi.bik. The prolog movie
//   before it still plays.
// - 0x004e1220 sets up the mission screen and plays the credits and
//   dfbhdo.bik when the campaign has just been finished and +0x23f0 is set.
#include "dfbhd_native.h"
#include "guest.h"
#include "memory.h"

extern "C" void raw_004da560(X86 *c);
extern "C" void raw_004e1220(X86 *c);

namespace {
constexpr uint32_t kPlayer = 0x00a34828u;
constexpr uint32_t kName = 0x04u, kNameSize = 16;
constexpr uint32_t kPlayIntro = 0x23ecu;
constexpr uint32_t kPlayCredits = 0x23f0u;
const char kPlayerName[] = "Player1";

void fix_player(bool rename) {
    const uint32_t player = rd32(kPlayer);
    if (!player)
        return;
    if (rename)
        for (uint32_t i = 0; i < kNameSize; ++i)
            wr8(player + kName + i, i < sizeof kPlayerName ? uint8_t(kPlayerName[i]) : 0);
    wr32(player + kPlayIntro, 0);
    wr32(player + kPlayCredits, 0);
}
} // namespace

extern "C" void dfbhd_load_profiles(X86 *c) {
    raw_004da560(c);
    fix_player(true);
}

extern "C" void dfbhd_mission_screen(X86 *c) {
    fix_player(false);
    raw_004e1220(c);
}

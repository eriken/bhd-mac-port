// disc.cpp - the game's disc check, answered from the launcher's own check, and
// the intro and ending movies, which the port does not play.
//
// CD check: 0x004699d0 sets 0x0095b8cc only if <cd>\dfbhd\dfbhdi.BIK is at
// least 300 MB and <cd>\ is a CDFS volume labelled DFBHD (<cd> is the two
// bytes in assets.cd). Without it the main menu greys out Single Player and
// Multiplayer. The port installs no movies, so the 300 MB file is never there.
// The launcher has already checked every game file against the disc's known
// checksums (game/assets.sha256) before it builds, so the flag is set from that.
// The game still reads <cd>\dfbhd\CC.BIN from the player's disc files.
//
// Movies: 0x004e6890(name) plays a .BIK from the game folder, or else from
// <cd>\dfbhd. Its callers are startup (prolog.BIK, then dfbhdi.BIK, the intro),
// a campaign mission flagged PLAY_BINK in MisList.txt (dfbhdm.BIK mid-campaign
// and dfbhdo.BIK, the ending), and the end-of-campaign credits (dfbhdo.BIK).
// The intro and the ending are skipped by name; a movie that is missing is
// skipped by the player (bink: cannot resolve video filename).
#include "dfbhd_native.h"
#include "guest.h"
#include "memory.h"
#include <cctype>
#include <cstring>

extern "C" void raw_004e6890(X86 *c);

namespace {
constexpr uint32_t kDiscOk = 0x0095b8ccu;
const char *const kSkipped[] = {"dfbhdi.bik", "dfbhdo.bik"};

bool skipped(uint32_t name) {
    if (!name)
        return false;
    char text[64] = {};
    for (uint32_t i = 0; i + 1 < sizeof text; ++i) {
        const char ch = char(rd8(name + i));
        if (!ch)
            break;
        text[i] = char(std::tolower(uint8_t(ch)));
    }
    for (const char *s : kSkipped)
        if (!strcmp(text, s))
            return true;
    return false;
}

// A replaced cdecl function returns like RET: the caller removes the arguments.
void guest_ret(X86 *c) {
    c->eip = rd32(c->r[R_ESP]);
    c->r[R_ESP] += 4;
    recomp_return(c);
}
} // namespace

extern "C" void dfbhd_disc_check(X86 *c) {
    wr32(kDiscOk, 1);
    guest_ret(c);
}

extern "C" void dfbhd_play_movie(X86 *c) {
    if (skipped(rd32(c->r[R_ESP] + 4))) {
        guest_ret(c);
        return;
    }
    raw_004e6890(c);
}

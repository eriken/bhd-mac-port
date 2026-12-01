// video_options.cpp - a shorter Video options screen with the detail settings at their best.
//
// Terrain detail, object detail, texture quality, particle density and shadows
// are fixed at their highest values, water quality at 1, bit depth at 32 and
// antialiasing off (the renderer has no multisampling). Their rows are removed
// from the Video options screen (dfvmenus.mnu, OPT_VIDEO); Gamma and Difficulty
// move up so the screen keeps no gaps. The Audio screen loses its "WDM Sound
// (5.1)" checkbox: the host mixes stereo, so audio_channels stays at 2. The
// Controls screen loses its Keyboard/Mouse tabs and Game Defaults button, and
// its help text moves up into the tabs' place (see controls.cpp). The Options
// tabs lose Credits (see player.cpp) and Update Game, and the NVIDIA logo
// in the corner is blanked. The main menu loses Player Info and the
// current-player line, and Options and Exit Game move up (see player.cpp).
//
// Resolution offers four sizes, all shaped like the display: Original (800
// wide, windowed), Enhanced (55% of the display, windowed), Enhanced 2x (85%,
// windowed) and Native (the whole display, fullscreen). They reuse the game's
// resolution slots 3-6. 0x004dbc10 marks which slots the device offers and
// validates the saved choice against them; afterwards only slots 3-6 are
// marked and a saved choice among them is kept.
//
// Gamma: the slider (0x004e6e40) and its arrows (0x004e6ee0) are disabled
// unless 0x00a342a8 says the device can set gamma; the host applies the ramp
// the game sends, so the flag is set before either runs.
// 0x0046aa10(slot) maps a slot to a size and builds the device through
// 0x005a8a70(..., width, height, ...); a slot it does not know gets
// width = height = slot, so the width goes in as the slot and the height is
// patched into the device call and the globals that keep it. The labels come
// from 0x00577760(list, slot), which returns a text record whose +0x24 is the
// string; for OPT_TEXTRES slots 3-6 it returns records of our own. The screen
// is measured once: in fullscreen macOS reports the area below the camera
// housing, which would change the windowed sizes after a visit to Native.
//
// Values: 0x00a342cc..0x00a342e0 hold the settings that dfv.cfg stores. The
// clamp 0x004d8830 runs after dfv.cfg loads and when the screen is confirmed,
// so the values are set just before it. Texture quality counts down (0 is the
// sharpest) and is already 0. Water 2 and 3 draw with renderer features the
// toolkit lacks (fog with DESTBLEND=SRCALPHA; a four-texture XYZRHW format).
//
// Menu: 0x00577fe0(text, size, callback) parses a .mnu text that the game has
// already read into guest memory. Before the original runs, the hidden blocks
// are overwritten with spaces and the two moved rows get new Y values; the
// text keeps its length, and no game code looks these controls up by name.
#include "dfbhd_native.h"
#include "guest.h"
#include "memory.h"
#include "native_seam.h"
#include "display_seam.h"
#include <cmath>
#include <cstring>
#include <string>

extern "C" void raw_00577fe0(X86 *c);
extern "C" void raw_004d8830(X86 *c);
extern "C" void raw_004dbc10(X86 *c);
extern "C" void raw_0046aa10(X86 *c);
extern "C" void raw_005a8a70(X86 *c);
extern "C" void raw_00577760(X86 *c);
extern "C" void raw_004e6e40(X86 *c);
extern "C" void raw_004e6ee0(X86 *c);

namespace {
constexpr uint32_t kTerrainDetail = 0x00a342ccu;
constexpr uint32_t kObjectDetail = 0x00a342d0u;
constexpr uint32_t kWaterQuality = 0x00a342d8u;
constexpr uint32_t kShadowQuality = 0x00a342dcu;
constexpr uint32_t kParticleDensity = 0x00a342e0u;
constexpr uint32_t kAntialias = 0x00a342e4u;
constexpr uint32_t kResolution = 0x00a3421cu;
constexpr uint32_t kBitDepth = 0x00a34220u;
constexpr uint32_t kSlotOffered = 0x0095b858u;
constexpr uint32_t kGammaSupported = 0x00a342a8u;
constexpr uint32_t kHeights[] = {0x0095b8b0u, 0x00f65524u, 0x009f72c4u};
constexpr uint32_t kFirstSlot = 3, kLastSlot = 6, kSlotCount = 12;
const char *const kLabels[] = {"Original", "Enhanced", "Enhanced 2x", "Native"};
uint32_t g_height = 0;
uint32_t g_labels[4] = {};

const char *const kHidden[] = {
    "TEXT tTrnDetail",       "TEXT tObjDetail",       "TEXT tTextureQuality",
    "TEXT tWaterQuality",    "TEXT tParticles",       "BUTTON bOPT_TRND",
    "BUTTON bOPT_TRNDr",     "BUTTON bOPT_TRNDl",     "BUTTON bOPT_TRNS",
    "BUTTON bOPT_TRNSr",     "BUTTON bOPT_TRNSl",     "BUTTON bOPT_TEXQ",
    "BUTTON bOPT_TEXQr",     "BUTTON bOPT_TEXQl",     "BUTTON bOPT_WATER",
    "BUTTON bOPT_WATERr",    "BUTTON bOPT_WATERl",    "BUTTON bOPT_PART",
    "BUTTON bOPT_PARTr",     "BUTTON bOPT_PARTl",     "TEXT tShadowQuality",
    "BUTTON bOPT_SHADOW",    "BUTTON bOPT_SHADOWr",   "BUTTON bOPT_SHADOWl",
    "TEXT tBitDepth",        "BUTTON bOPT_BITD",      "BUTTON bOPT_BITDr",
    "BUTTON bOPT_BITDl",     "TEXT tFSAntiAlias",     "BUTTON bOPT_FSAA",
    "BUTTON bOPT_FSAAr",     "BUTTON bOPT_FSAAl",     "BUTTON bTargDev_WDMSound",
    // Controls screen (controls.cpp): no Keyboard/Mouse tabs, no Game Defaults.
    "BUTTON bControl1",      "BUTTON bControl2",      "BUTTON bKeyDFLT",
    // Options tabs: no Credits tab (player.cpp turns its two options off) and
    // no Update Game tab (the online updater has nothing to fetch).
    "BUTTON bOPT_Credits",   "BUTTON bOPT_Update",
    // Main menu: no Player Info button, no current-player line (player.cpp).
    "BUTTON bMAIN_PILOT",    "TEXT tCOMP_Pilot",
};

struct Move {
    const char *block, *from, *to;
};
const Move kMoves[] = {
    {"TEXT tGamma", "Y=65;", "Y=25;"},
    {"BUTTON bOPT_GAMMAu", "Y=60;", "Y=20;"},
    {"BUTTON bOPT_GAMMAd", "Y=60;", "Y=20;"},
    {"WND OPT_SLIDERPIP", "Y=185;", "Y=145;"},
    {"TEXT tDifficulty", "Y=305;", "Y=65; "},
    {"BUTTON bOPT_Difficulty", "Y=300;", "Y=60; "},
    {"BUTTON bOPT_DifficultyR", "Y=300;", "Y=60; "},
    {"BUTTON bOPT_DifficultyL", "Y=300;", "Y=60; "},
    {"WND wOPT_REMAP_HELP", "Y=145;", "Y=105;"},
    // The NVIDIA logo on the Options screens: the window stays (the screens
    // name it) but shows no image.
    {"WND winVidia", "IMAGE=inVidia;", "              "},
    // Options and Exit Game move up into Player Info's place.
    {"BUTTON bMAIN_OPTIONS", "Y=180;", "Y=130;"},
    {"BUTTON bMAIN_EXIT", "Y=230;", "Y=180;"},
};

bool find_block(const std::string &text, const char *header, size_t *begin, size_t *end) {
    const size_t len = strlen(header);
    for (size_t at = text.find(header); at != std::string::npos; at = text.find(header, at + 1)) {
        const char next = at + len < text.size() ? text[at + len] : '\0';
        if ((at > 0 && text[at - 1] != '\n') || !(next == '\r' || next == '\n' || next == ' '))
            continue;
        const size_t close = text.find("\n}", at);
        if (close == std::string::npos)
            return false;
        *begin = at;
        *end = close + 2;
        return true;
    }
    return false;
}

void rework(std::string &text) {
    size_t begin, end;
    for (const char *header : kHidden)
        if (find_block(text, header, &begin, &end))
            for (size_t i = begin; i < end; ++i)
                if (text[i] != '\r' && text[i] != '\n')
                    text[i] = ' ';
    for (const Move &m : kMoves)
        if (find_block(text, m.block, &begin, &end)) {
            const size_t at = text.find(m.from, begin);
            if (at != std::string::npos && at < end && strlen(m.to) == strlen(m.from))
                text.replace(at, strlen(m.to), m.to);
        }
}
int even(double v) { return int(std::lround(v / 2.0)) * 2; }

void slot_size(uint32_t slot, int *w, int *h) {
    static int screen_w = 0, screen_h = 0;
    if (screen_w <= 0 || screen_h <= 0)
        host_display_screen_size(&screen_w, &screen_h);
    const bool known = screen_w > 0 && screen_h > 0;
    const int sw = known ? screen_w : 1024, sh = known ? screen_h : 768;
    if (slot == kFirstSlot) {
        *w = 800;
        *h = even(800.0 * sh / sw);
    } else if (slot == kLastSlot) {
        *w = sw;
        *h = sh;
    } else {
        const double scale = slot == kFirstSlot + 1 ? 0.55 : 0.85;
        *w = even(sw * scale);
        *h = even(sh * scale);
    }
}

uint32_t label_record(uint32_t i) {
    if (!g_labels[i]) {
        const size_t len = strlen(kLabels[i]) + 1;
        const uint32_t rec = heap_alloc(0x28 + uint32_t(len), true);
        for (size_t k = 0; k < len; ++k)
            wr8(rec + 0x28 + uint32_t(k), uint8_t(kLabels[i][k]));
        wr32(rec + 0x24, rec + 0x28);
        g_labels[i] = rec;
    }
    return g_labels[i];
}
} // namespace

extern "C" void dfbhd_parse_menu(X86 *c) {
    const uint32_t text = rd32(c->r[R_ESP] + 4);
    const uint32_t size = rd32(c->r[R_ESP] + 8);
    if (text && size && size < (1u << 24)) {
        std::string s(size, '\0');
        for (uint32_t i = 0; i < size; ++i)
            s[i] = char(rd8(text + i));
        if (s.find("CALLBACK=CB_TerrainDetail;") != std::string::npos ||
            s.find("CALLBACK=select_control;") != std::string::npos) {
            rework(s);
            for (uint32_t i = 0; i < size; ++i)
                wr8(text + i, uint8_t(s[i]));
        }
    }
    raw_00577fe0(c);
}

extern "C" void dfbhd_clamp_video_settings(X86 *c) {
    wr32(kTerrainDetail, 3);
    wr32(kObjectDetail, 2);
    wr32(kWaterQuality, 1);
    wr32(kParticleDensity, 2);
    wr32(kShadowQuality, 3);
    wr32(kAntialias, 0);
    wr32(kBitDepth, 3);
    raw_004d8830(c);
}

extern "C" void dfbhd_offer_resolutions(X86 *c) {
    const uint32_t slot = rd32(kResolution);
    raw_004dbc10(c);
    for (uint32_t i = 0; i < kSlotCount; ++i)
        wr32(kSlotOffered + i * 4, i >= kFirstSlot && i <= kLastSlot);
    wr32(kResolution, slot >= kFirstSlot && slot <= kLastSlot ? slot : kFirstSlot + 1);
}

extern "C" void dfbhd_set_resolution(X86 *c) {
    const uint32_t arg = c->r[R_ESP] + 4;
    const uint32_t slot = rd32(arg);
    if (slot >= kFirstSlot && slot <= kLastSlot) {
        int w, h;
        slot_size(slot, &w, &h);
        wr32(arg, uint32_t(w));
        g_height = uint32_t(h);
        host_display_request_window(slot == kLastSlot ? 2 : 0);
    }
    raw_0046aa10(c);
    if (g_height)
        for (uint32_t at : kHeights)
            wr32(at, g_height);
    g_height = 0;
    wr32(arg, slot);
}

extern "C" void dfbhd_create_display(X86 *c) {
    if (g_height)
        wr32(c->r[R_ESP] + 4 + 16, g_height);
    raw_005a8a70(c);
}

extern "C" void dfbhd_resolution_label(X86 *c) {
    const uint32_t list = rd32(c->r[R_ESP] + 4);
    const uint32_t slot = rd32(c->r[R_ESP] + 8);
    raw_00577760(c);
    if (!list || slot < kFirstSlot || slot > kLastSlot)
        return;
    const char *name = "OPT_TEXTRES";
    for (uint32_t i = 0;; ++i) {
        if (uint8_t(rd8(list + i)) != uint8_t(name[i]))
            return;
        if (!name[i])
            break;
    }
    c->r[R_EAX] = label_record(slot - kFirstSlot);
}

extern "C" void dfbhd_gamma_slider(X86 *c) {
    wr32(kGammaSupported, 1);
    raw_004e6e40(c);
}

extern "C" void dfbhd_gamma_arrow(X86 *c) {
    wr32(kGammaSupported, 1);
    raw_004e6ee0(c);
}

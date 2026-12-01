// controls.cpp - the Options "Remap" tab becomes "Controls": one list, keys and mouse together.
//
// The remap screen (dfvmenus.mnu, SCREEN OPT_Remap) normally has Keyboard and
// Mouse tabs; the mode (0x00a78fb4) picks which binding the Control column
// shows and which device a click waits for. The tabs and the "Game Defaults"
// button are removed from the menu text (video_options.cpp edits it), so the
// mode stays at keyboard, and these wrappers add the mouse to it:
//
// - Input_remap (0x004e4a70, PARAM 1) starts a wait. In keyboard mode it
//   waits for a key only; it is run in mouse mode instead (which also hooks
//   the mouse-button callback 0x004e3370) and the keyboard wait flag is set
//   as well, so the row waits for either.
// - pumpctrlremap (0x004e2a40) handles one device per call, keyboard first.
//   With both flags set it is given the mouse when a button was pressed
//   (0x00a78fbc), otherwise the keyboard. A new binding clears the action's
//   binding on the other device, so each action has one control.
// - The list (0x004e34e0) and label refresh (0x004e37e0) label a row with its
//   key, its mouse button, or both ("Enter, Mouse 1") when the defaults
//   give it both.
//
// Removed actions are left out of the list and unbound: their keys and
// buttons are cleared in the player's table (player +0x35dc, 0x40 per
// action) when the list is built and before 0x004e29c0 copies the player's
// table into the game's action table (0x00627bf0, 100 bytes per action),
// which is what play reads. They are matched by internal name (+0x1e).
//
// Strings: 0x00577840(table, name) looks a name up; in the string table
// 0x00f663c0 the node's +0x24 is a text record (name, id at +0x20, text at
// +0x24, hotkey letter index at +0x28; the loader turns "{hot}" into that
// index). Looking up the tab, the invert checkbox, the column heading or the help text returns a
// copy of the node and record with our text.
#include "dfbhd_native.h"
#include "guest.h"
#include "memory.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>

extern "C" void raw_004e34e0(X86 *c);
extern "C" void raw_004e37e0(X86 *c);
extern "C" void raw_004e4a70(X86 *c);
extern "C" void raw_004e2a40(X86 *c);
extern "C" void raw_004e29c0(X86 *c);
extern "C" void raw_00577840(X86 *c);

namespace {
constexpr uint32_t kPlayer = 0x00a34828u;       // current player record
constexpr uint32_t kBindCount = 0x35d8u, kBinds = 0x35dcu, kBindSize = 0x40u;
constexpr uint32_t kList = 0x00a790f0u, kRow = 300u, kListEnd = 0x00a86f98u;
constexpr uint32_t kListCount = 0x00a87038u;
constexpr uint32_t kMode = 0x00a78fb4u, kWaiting = 0x00a78fb8u;
constexpr uint32_t kMouseButton = 0x00a78fbcu, kWaitRow = 0x00a78fccu;
constexpr uint32_t kWaitBind = 0x00a78fb0u;
constexpr uint32_t kStrings = 0x00f663c0u;
// list row fields
constexpr uint32_t kRowKey = 0x10, kRowMouse = 0x14, kRowBind = 0x20, kRowName = 0x24,
                   kRowLabel = 0xa4, kRowWaitKey = 0x124, kRowWaitMouse = 0x125;
// binding fields
constexpr uint32_t kKey = 0x14, kModKey = 0x16, kMouse = 0x18, kModMouse = 0x1a, kJoy = 0x1c,
                   kModJoy = 0x1d, kName = 0x1e;

const char *const kRemoved[] = {
    "alt_move_forward", "alt_move_back", "strafe_left_alt", "strafe_right_alt",
    "look_up",          "look_down",     "turn_left",       "turn_right",
    "Prone_alt",        "Crouch_alt",    "Stand_alt",       "dotsize",
    "view1st",          "viewcockpit",   "viewchase",       "CameraUp",
    "CameraDown",       "CameraLeft",    "CameraRight",     "CameraZoomIn",
    "CameraZoomOut",    "CameraRestore", "radarin",         "radarout",
    "NextWaypoint",     "nextflag",      "hudonoff",        "teammatemenu",
    "AutoTakedown",     "OldMessages",   "talk",            "stalk",
    "playerlist_alt",   "ShowFriendly",  "AudioEmote",      "command",
    "pause2",           "help",          "helpmap",         "cycleweaponN",
    "cycleweaponP",     "ScopeZeroInc",  "ScopeZeroDec",    "LeanRoll_left",
    "LeanRoll_right",
};

// hot: index of the underlined hotkey letter, -1 for none.
struct Text {
    const char *name, *text;
    int32_t hot;
    uint32_t record, node;
};
Text g_texts[] = {
    {"OPT_Remap", "Controls", 0, 0, 0},
    {"OPT_Inv_Y_Mouse", "Invert Mouse", -1, 0, 0},
    {"OPT_Control", "Bind", -1, 0, 0},
    {"REMAP_Keyboard",
     "To change a control, left-click on its button, then press the key or mouse button "
     "you would like to use. To cancel, press the Esc key.",
     -1, 0, 0},
};

enum Device { kNone, kKeyboard, kMouseDevice };
Device g_binding = kNone;

bool debug() {
    static const int on = getenv("DFBHD_CONTROLS_DEBUG") ? 1 : 0;
    return on;
}

std::string read_str(uint32_t at, uint32_t max) {
    std::string s;
    for (uint32_t i = 0; i < max; ++i) {
        const char ch = char(rd8(at + i));
        if (!ch)
            break;
        s += ch;
    }
    return s;
}

void write_str(uint32_t at, const std::string &s, uint32_t max) {
    const uint32_t n = uint32_t(s.size()) < max - 1 ? uint32_t(s.size()) : max - 1;
    for (uint32_t i = 0; i < n; ++i)
        wr8(at + i, uint8_t(s[i]));
    wr8(at + n, 0);
}

bool removed(const std::string &name) {
    for (const char *r : kRemoved)
        if (name == r)
            return true;
    return false;
}

uint32_t binding(uint32_t index) { return rd32(kPlayer) + kBinds + index * kBindSize; }

void unbind_removed() {
    const uint32_t player = rd32(kPlayer);
    if (!player)
        return;
    const uint32_t count = rd32(player + kBindCount);
    for (uint32_t i = 0; i < count && i < 0x300; ++i) {
        const uint32_t b = binding(i);
        if (!removed(read_str(b + kName, 0x22)))
            continue;
        wr16(b + kKey, 0);
        wr16(b + kModKey, 0);
        wr16(b + kMouse, 0);
        wr16(b + kModMouse, 0);
        wr8(b + kJoy, 0);
        wr8(b + kModJoy, 0);
    }
}

const char *mouse_name(uint32_t mask) {
    switch (mask) {
    case 0x1: return "Mouse 1";
    case 0x2: return "Mouse 2";
    case 0x10: return "Mouse 3";
    case 0x400: return "Wheel Up";
    case 0x800: return "Wheel Down";
    default: return "Mouse";
    }
}

// The keyboard label (already in the row when it has a key), then the mouse button.
void label_row(uint32_t row) {
    std::string label = rd16(row + kRowKey) ? read_str(row + kRowLabel, 0x80) : std::string();
    const uint32_t mouse = rd16(row + kRowMouse);
    if (mouse)
        label = label.empty() ? mouse_name(mouse) : label + ", " + mouse_name(mouse);
    write_str(row + kRowLabel, label, 0x80);
}

void label_rows() {
    const uint32_t count = rd32(kListCount);
    for (uint32_t i = 0; i < count && kList + (i + 1) * kRow <= kListEnd; ++i)
        label_row(kList + i * kRow);
}

// Copies of the game's lookup node and text record (name, id, text, hotkey
// index, ...) with our text. The game's own table is left alone: it frees its
// records into its own pool when a screen unloads.
uint32_t copy_of(uint32_t from, uint32_t size, uint32_t extra) {
    const uint32_t to = heap_alloc(size + extra, true);
    for (uint32_t k = 0; k < size; ++k)
        wr8(to + k, rd8(from + k));
    return to;
}

uint32_t lookup_node(Text &t, uint32_t node) {
    if (!t.node) {
        constexpr uint32_t kRecord = 0x30;
        const uint32_t len = uint32_t(strlen(t.text)) + 1;
        t.record = copy_of(rd32(node + 0x24), kRecord, len);
        for (uint32_t k = 0; k < len; ++k)
            wr8(t.record + kRecord + k, uint8_t(t.text[k]));
        wr32(t.record + 0x24, t.record + kRecord);
        wr32(t.record + 0x28, uint32_t(t.hot));
        t.node = copy_of(node, 0x28, 0);
        wr32(t.node + 0x24, t.record);
    }
    return t.node;
}
} // namespace

// Build the action list: unbind and drop the removed actions, then label the rows.
extern "C" void dfbhd_controls_list(X86 *c) {
    unbind_removed();
    raw_004e34e0(c);
    const uint32_t count = c->r[R_EAX];
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count && kList + (i + 1) * kRow <= kListEnd; ++i) {
        const uint32_t row = kList + i * kRow;
        const std::string name = read_str(binding(rd32(row + kRowBind)) + kName, 0x22);
        if (debug())
            fprintf(stderr, "[controls] row %u: %s \"%s\" key %#x mouse %#x%s\n", i, name.c_str(),
                    read_str(row + kRowName, 0x80).c_str(), rd16(row + kRowKey),
                    rd16(row + kRowMouse), removed(name) ? " (removed)" : "");
        if (removed(name))
            continue;
        if (kept != i)
            for (uint32_t k = 0; k < kRow; ++k)
                wr8(kList + kept * kRow + k, rd8(row + k));
        ++kept;
    }
    for (uint32_t at = kList + kept * kRow; at < kList + count * kRow && at < kListEnd; ++at)
        wr8(at, 0);
    c->r[R_EAX] = kept;
    wr32(kListCount, kept);
    label_rows();
}

// Refresh the labels after a change; a new binding first clears the other device.
extern "C" void dfbhd_controls_relabel(X86 *c) {
    if (g_binding != kNone && rd32(kPlayer)) {
        const uint32_t b = binding(rd32(kWaitBind));
        if (g_binding == kKeyboard) {
            wr16(b + kMouse, 0);
            wr16(b + kModMouse, 0);
        } else {
            wr16(b + kKey, 0);
            wr16(b + kModKey, 0);
        }
        g_binding = kNone;
    }
    raw_004e37e0(c);
    label_rows();
}

// Start a wait for either a key or a mouse button.
extern "C" void dfbhd_controls_start(X86 *c) {
    const uint32_t param = rd32(c->r[R_ESP] + 8);
    if (param != 1 || rd32(kMode) != 0 || !rd32(c->r[R_ESP] + 4)) {
        raw_004e4a70(c);
        return;
    }
    wr32(kMode, 1);
    raw_004e4a70(c);
    wr32(kMode, 0);
    if (rd32(kWaiting))
        wr8(kList + rd32(kWaitRow) * kRow + kRowWaitKey, 1);
}

// Each frame while waiting: give the pump the mouse if a button was pressed, else the keyboard.
extern "C" void dfbhd_controls_pump(X86 *c) {
    const uint32_t row = kList + rd32(kWaitRow) * kRow;
    if (!rd32(kWaiting) || !rd8(row + kRowWaitKey) || !rd8(row + kRowWaitMouse)) {
        raw_004e2a40(c);
        return;
    }
    const bool mouse = rd32(kMouseButton) != 0;
    wr8(row + (mouse ? kRowWaitKey : kRowWaitMouse), 0);
    g_binding = mouse ? kMouseDevice : kKeyboard;
    raw_004e2a40(c);
    g_binding = kNone;
    if (rd32(kWaiting)) {
        wr8(row + kRowWaitKey, 1);
        wr8(row + kRowWaitMouse, 1);
    }
}

// Before the player's bindings are copied into the action table play reads.
extern "C" void dfbhd_controls_apply(X86 *c) {
    unbind_removed();
    raw_004e29c0(c);
}

extern "C" void dfbhd_lookup_name(X86 *c) {
    const uint32_t table = rd32(c->r[R_ESP] + 4);
    const uint32_t name = rd32(c->r[R_ESP] + 8);
    raw_00577840(c);
    const uint32_t node = c->r[R_EAX];
    if (table != kStrings || !node || !name)
        return;
    const std::string s = read_str(name, 0x40);
    for (Text &t : g_texts)
        if (strcasecmp(s.c_str(), t.name) == 0 && rd32(node + 0x24))
            c->r[R_EAX] = lookup_node(t, node);
}

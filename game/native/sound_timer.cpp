// sound_timer.cpp - native port of the game's 25 ms multimedia timer (0x00568f60).
//
// Background play: the original does nothing while its window is in the
// background (WM_KILLFOCUS clears 0x00f65504; with 0x00f6553c also clear it
// skips both the game clock and the music feeder 0x0056dfb0). Windows silences
// the buffer meanwhile; here it would loop its last lap. This keeps the feeder
// running and leaves the clock rule as it was.
//
// Restart: the game rebuilds its sound engine on focus gain (0x00605b31) and
// plays a fresh, empty 128 KB ring with its write offset (0x00f644e0) at 0.
// The feeder tops the ring up to a lead measured from the play cursor; on
// Windows its first look finds the cursor still at 0. Here the timer runs once
// per message poll, so the cursor has already moved, the feeder reads a full
// ring and the first lap plays silent. A cursor in the first half of the ring
// with the write offset still at 0 can only be that fresh start (a wrapped
// write offset leaves the cursor in the last part of the ring), so it is put
// back to 0 before the feeder looks.
#include "dfbhd_native.h"
#include "guest.h"

namespace {
constexpr uint32_t kFeeder = 0x0056dfb0u;
constexpr uint32_t kStreaming = 0x00e939a8u;
constexpr uint32_t kMode = 0x00e939acu; // 2: the ring is the buffer at 0x00e939a4
constexpr uint32_t kBuffers[2] = {0x00e939a0u, 0x00e939a4u};
constexpr uint32_t kWriteOffset = 0x00f644e0u;
constexpr uint32_t kRingBytes = 0x00656538u;
constexpr uint32_t kPlayOut = 0x00f644dcu; // the feeder's own GetCurrentPosition outputs
constexpr uint32_t kWriteOut = 0x00f644ccu;
constexpr uint32_t kGetCurrentPosition = 0x10u;
constexpr uint32_t kSetCurrentPosition = 0x34u;

void rewind_fresh_ring(X86 *c) {
    const uint32_t buffer = rd32(kBuffers[rd32(kMode) == 2 ? 1 : 0]);
    const uint32_t ring = rd32(kRingBytes);
    if (!rd32(kStreaming) || !buffer || !ring || rd32(kWriteOffset) != 0)
        return;
    const uint32_t vtbl = rd32(buffer);
    const uint32_t get[3] = {buffer, kPlayOut, kWriteOut};
    if (guest_call(c, rd32(vtbl + kGetCurrentPosition), get, 3) != 0)
        return;
    const uint32_t play = rd32(kPlayOut);
    if (play == 0 || play >= ring / 2)
        return;
    const uint32_t set[2] = {buffer, 0};
    guest_call(c, rd32(vtbl + kSetCurrentPosition), set, 2);
}
} // namespace

// TIMECALLBACK(uID, uMsg, dwUser, dw1, dw2), stdcall: RET 0x14.
extern "C" void dfbhd_sound_timer(X86 *c) {
    const bool active = rd32(0x00f65504u) != 0 || rd32(0x00f6553cu) != 0;
    if (active)
        wr32(0x00f655a8u, rd32(0x00f655a8u) + rd32(0x00f655acu));
    uint32_t saved[8];
    for (int i = 0; i < 8; ++i)
        saved[i] = c->r[i];
    rewind_fresh_ring(c);
    guest_call(c, kFeeder);
    for (int i = 0; i < 8; ++i)
        c->r[i] = saved[i];
    if (active) {
        const uint64_t step = uint64_t(rd32(0x00f655bcu)) | (uint64_t(rd32(0x00f655b8u)) << 32);
        const uint64_t clock = uint64_t(rd32(0x00f655b4u)) | (uint64_t(rd32(0x00f655b0u)) << 32);
        const uint64_t next = clock + step;
        wr32(0x00f655b4u, uint32_t(next));
        wr32(0x00f655b0u, uint32_t(next >> 32));
    }
    c->eip = rd32(c->r[R_ESP]);
    c->r[R_ESP] += 4 + 0x14;
    recomp_return(c);
}

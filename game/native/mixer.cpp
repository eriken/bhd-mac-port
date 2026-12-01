// mixer.cpp - native port of the game's software sound mixer (0x0060c380).
//
// The original mixer (0x0060c3b2) is hand-written MMX that rewrites its own
// loop body. Each of the 24 channels owns a block of code ("site") in the
// per-sample loop, and the game patches that block whenever a channel starts
// a new sound (0x00605feb, 0x00605eda) or goes idle (the prologue below):
//
//   site+0x00  A1 <&pos>         MOV EAX,[pos]   or  E9 <rel32> skip channel
//   site+0x06  imm32             ADD EAX,step    (JC -> channel ended)
//   site+0x1d  imm32             ADD EBX,off1    (three sub-sample offsets
//   site+0x23  imm32             ADD EBP,off2     for a 4-tap average)
//   site+0x29  imm32             ADD EDI,off3
//   site+0x39  4 x 8 bytes       MOVSX r,word [r*2+base]  (16-bit samples)
//                             or NOP; MOVSX r,byte [r+base] (8-bit samples)
//   site+0x5f  C1 FB 02 / C1 E3 06   SAR EBX,2 (16-bit) or SHL EBX,6 (8-bit)
//
// A static translation runs the bytes as they were in the executable and
// cannot follow those patches. This port runs the same algorithm and reads
// the patched operands straight from the guest's code bytes, so the game's
// own channel setup code (still translated) keeps driving it unchanged.
// Everything else - the per-channel volume multiply, the 64-sample delay
// line, the 4096-entry echo buffer, the 128-sample DC tracker and the peak
// meter - follows the original instruction by instruction, with MMX lane
// arithmetic done on 4 x int16 in a uint64_t.
#include "dfbhd_native.h"
#include "guest.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr uint32_t kChannels = 24;
constexpr uint32_t kSite0 = 0x0060c8d6u; // channel 0's block; it is 0x91 bytes
constexpr uint32_t kSiteSize = 0x85u;    // later channels: no peak meter
constexpr uint32_t kIdleHandler = 0x0060c2f0u;
constexpr uint32_t kChannelSetup = 0x00605febu;

uint32_t site_of(uint32_t k) {
    return k == 0 ? kSite0 : kSite0 + 0x91u + (k - 1) * kSiteSize;
}

uint64_t rd64(uint32_t a) {
    return uint64_t(rd32(a)) | (uint64_t(rd32(a + 4)) << 32);
}
void wr64(uint32_t a, uint64_t v) {
    wr32(a, uint32_t(v));
    wr32(a + 4, uint32_t(v >> 32));
}

int16_t lane(uint64_t v, int i) {
    return int16_t(uint16_t(v >> (16 * i)));
}
uint64_t with_lane(uint64_t v, int i, int16_t x) {
    const uint64_t mask = uint64_t(0xffff) << (16 * i);
    return (v & ~mask) | (uint64_t(uint16_t(x)) << (16 * i));
}
int16_t sat16(int32_t x) {
    return int16_t(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
}

template <typename F> uint64_t lanes(uint64_t a, uint64_t b, F f) {
    uint64_t r = 0;
    for (int i = 0; i < 4; ++i)
        r = with_lane(r, i, f(lane(a, i), lane(b, i)));
    return r;
}
uint64_t paddsw(uint64_t a, uint64_t b) {
    return lanes(a, b, [](int16_t x, int16_t y) { return sat16(int32_t(x) + y); });
}
uint64_t psubsw(uint64_t a, uint64_t b) {
    return lanes(a, b, [](int16_t x, int16_t y) { return sat16(int32_t(x) - y); });
}
uint64_t paddw(uint64_t a, uint64_t b) {
    return lanes(a, b, [](int16_t x, int16_t y) { return int16_t(uint16_t(x + y)); });
}
uint64_t pmulhw(uint64_t a, uint64_t b) {
    return lanes(a, b, [](int16_t x, int16_t y) { return int16_t((int32_t(x) * y) >> 16); });
}
uint64_t psraw(uint64_t a, int n) {
    return lanes(a, 0, [n](int16_t x, int16_t) { return int16_t(x >> n); });
}
// PUNPCKLWD a,b -> a0 b0 a1 b1
uint64_t punpcklwd(uint64_t a, uint64_t b) {
    uint64_t r = 0;
    r = with_lane(r, 0, lane(a, 0));
    r = with_lane(r, 1, lane(b, 0));
    r = with_lane(r, 2, lane(a, 1));
    r = with_lane(r, 3, lane(b, 1));
    return r;
}
uint64_t broadcast16(uint32_t v) {
    const uint64_t w = v & 0xffffu;
    return w | (w << 16) | (w << 32) | (w << 48);
}

// One sub-sample load, decoded from the 8 bytes the game patched in.
int32_t load_tap(uint32_t insn, uint32_t reg) {
    const int32_t index = int32_t(reg) >> 9; // the SAR r,9 before the loads
    if (rd8(insn) == 0x0f && rd8(insn + 1) == 0xbf) // MOVSX r,word [r*2+disp32]
        return int16_t(rd16(uint32_t(index) * 2u + rd32(insn + 4)));
    // 90 0F BE xx disp32: NOP; MOVSX r,byte [r+disp32]
    return int8_t(rd8(uint32_t(index) + rd32(insn + 4)));
}

// 0x0060d6f3 + 0x0060d83a: a channel ran past its sample. Take the next
// queued sound (or the channel's idle sound) and let the game's own setup
// routine re-patch the channel's site, preserving ECX, EDX and ESI.
void channel_ended(X86 *c, uint32_t k, uint32_t ecx, uint32_t edx, uint32_t esi) {
    uint32_t eax, cl, ch, dx, src;
    const uint32_t read = rd32(0x0060ad80u + 4 * k);
    if (read != rd32(0x0060ade0u + 4 * k)) {
        const uint32_t entry = (((k << 4) + read) * 3) << 2;
        eax = rd32(entry + 0x0060b080u);
        wr32(0x0060ad80u + 4 * k, (read + 1) & 0xfu);
        cl = rd8(entry + 0x0060b088u);
        ch = rd8(entry + 0x0060b089u);
        dx = rd16(entry + 0x0060b08au);
        src = rd32(entry + 0x0060b084u);
    } else {
        eax = rd32(0x0060ae40u + 4 * k);
        src = rd32(0x0060aea0u + 4 * k);
        cl = rd8(0x0060c280u + k);
        ch = rd8(0x0060c298u + k);
        dx = rd16(0x0060b020u + 2 * k);
    }
    c->r[R_EAX] = eax;
    c->r[R_EBX] = k;
    c->r[R_ECX] = (ecx & 0xffff0000u) | (ch << 8) | cl;
    c->r[R_EDX] = (edx & 0xffff0000u) | dx;
    c->r[R_ESI] = src;
    guest_call(c, kChannelSetup);
    (void)esi;
}

// 0x0060c3b2
void mix(X86 *c) {
    // Skip idle channels: a channel whose handler is the idle one and whose
    // queue is empty gets its MOV replaced by a JMP over its block.
    for (uint32_t k = 0; k < kChannels; ++k) {
        const uint32_t site = site_of(k);
        uint8_t op = 0xa1;
        uint32_t operand = 0x0060ab78u + 4 * k;
        if (rd32(0x0060af00u + 4 * k) == kIdleHandler &&
            rd32(0x0060ad80u + 4 * k) == rd32(0x0060ade0u + 4 * k)) {
            op = 0xe9;
            operand = k == 0 ? 0x8cu : 0x80u;
        }
        wr8(site, op);
        wr32(site + 1, operand);
    }
    // Output format: echo/filter constants for the current speaker setup.
    const uint32_t fmt = rd32(0x00f64eacu) * 24u;
    wr64(0x006060e8u, rd64(fmt + 0x0060eb50u));
    wr32(0x006060f4u, rd32(fmt + 0x0060eb58u));
    wr32(0x006060f0u, rd32(fmt + 0x0060eb5cu));
    wr64(0x006060f8u, rd64(fmt + 0x0060eb60u));

    uint32_t edx = rd32(0x00f644d8u);
    if (edx == 0)
        return;
    const int32_t room = int32_t(rd32(0x00f64480u) + 1u - rd32(0x0060d9ecu));
    if (room <= 0)
        return;
    const uint32_t end = uint32_t(room) + edx;
    wr32(0x0060ab74u, end);

    uint32_t esi = rd32(0x0060ab70u);
    uint32_t ecx = rd32(0x0060ab6cu);
    uint64_t mm0 = rd64(0x0060abe0u), mm1 = rd64(0x0060abe8u);
    uint64_t mm2 = rd64(0x0060abf0u), mm3 = rd64(0x0060abf8u);
    const uint32_t frame = rd32(0x0060d9ecu);

    do {
        mm0 = 0;
        mm1 = 0;
        for (uint32_t k = 0; k < kChannels; ++k) {
            const uint32_t site = site_of(k);
            uint32_t eax;
            for (;;) {
                if (rd8(site) != 0xa1)
                    break; // JMP over this channel
                const uint32_t pos = rd32(rd32(site + 1));
                const uint32_t step = rd32(site + 6);
                eax = pos + step;
                if (eax < pos) { // JC: the sample ran out
                    channel_ended(c, k, ecx, edx, esi);
                    continue; // RET to the pushed site address: run it again
                }
                break;
            }
            if (rd8(site) != 0xa1)
                continue;
            wr32(rd32(site + 0x17), eax); // MOV [pos],EAX
            const uint32_t ebx = eax + rd32(site + 0x1d);
            const uint32_t ebp = eax + rd32(site + 0x23);
            const uint32_t edi = eax + rd32(site + 0x29);
            const int32_t t0 = load_tap(site + 0x39, eax);
            const int32_t t1 = load_tap(site + 0x41, ebx);
            const int32_t t2 = load_tap(site + 0x49, ebp);
            const int32_t t3 = load_tap(site + 0x51, edi);
            uint32_t sum = uint32_t(t1 + t0) + uint32_t(t3 + t2);
            const uint8_t shift = rd8(site + 0x61);
            if (rd8(site + 0x60) == 0xe3)
                sum <<= (shift & 31); // SHL EBX,6 (8-bit samples)
            else
                sum = uint32_t(int32_t(sum) >> (shift & 31)); // SAR EBX,2
            const uint32_t vol = 0x0060ac00u + 16 * k;
            const uint64_t mm7 = broadcast16(sum);
            const uint64_t mm5 = pmulhw(rd64(vol), mm7);
            const uint64_t mm6 = pmulhw(rd64(vol + 8), mm7);
            if (k == 0 && int32_t(sum) > int32_t(esi))
                esi += 16; // peak meter
            mm0 = paddsw(mm0, mm5);
            mm1 = paddsw(mm1, mm6);
        }

        // 0x0060d55a: post-processing and output for one frame.
        mm0 = paddsw(mm0, mm0);
        mm1 = paddsw(mm1, mm1);
        uint64_t mm7 = psraw(paddsw(mm0, rd64(0x00606100u)), 7);
        const uint32_t dc = 0x00606108u + (ecx & 0x7fu) * 8;
        const uint32_t dl = (ecx & 0x3fu) * 8;
        mm2 = psubsw(mm2, rd64(dc));
        wr64(dc, mm7);
        mm2 = paddsw(mm2, mm7);
        uint64_t mm5 = rd64(0x00606508u + dl);
        uint64_t mm6 = rd64(0x00606708u + dl);
        wr64(0x00606508u + dl, mm0);
        wr64(0x00606708u + dl, mm1);
        mm0 = mm5;
        mm1 = mm6;
        mm5 = mm1 >> 48;
        const uint32_t tap_a = (rd32(0x006060f0u) + ecx) & 0xfffu;
        const uint32_t tap_b = (rd32(0x006060f4u) + ecx) & 0xfffu;
        const uint32_t tap_w = ecx & 0xfffu;
        mm5 = pmulhw(punpcklwd(mm5, mm5), rd64(0x006060f8u));
        mm7 = uint64_t(rd32(0x00606908u + tap_a * 4)) |
              (uint64_t(rd32(0x00606908u + tap_b * 4)) << 32);
        mm7 = pmulhw(mm7, rd64(0x006060e8u));
        mm7 = paddw(mm7, mm7);
        mm7 = paddsw(mm7 >> 32, mm7);
        // swap the two words of each dword
        mm7 = ((mm7 << 16) & 0xffff0000ffff0000ull) | ((mm7 >> 16) & 0x0000ffff0000ffffull);
        mm7 = paddsw(mm7, mm5);
        wr32(0x00606908u + tap_w * 4, uint32_t(mm7));
        mm0 = paddsw(mm0, mm7);
        if (rd32(0x0060d9ecu) == 4) {
            mm0 = psubsw(mm0, mm2);
            const uint64_t top = mm2 >> 48;
            mm0 = paddsw(mm0, punpcklwd(top, top));
            wr32(edx, uint32_t(mm0));
        } else {
            mm5 = mm2 & rd64(0x006060d0u);
            mm0 = paddsw(mm0 & rd64(0x006060d8u), mm5);
            wr64(edx, mm0);
            wr32(edx + 8, uint32_t(mm1));
        }
        edx += frame;
        if ((ecx & 0x3ffu) == 0) {
            uint32_t level = (esi * esi) >> 15;
            level = level < 0x400u ? 0 : level - 0x400u;
            if (level > 0x3ffu)
                level = 0x3ffu;
            level = (level + rd32(0x0060a924u)) >> 1;
            esi = 0;
            wr32(0x0060a924u, level);
            level = (level + rd32(0x0060a928u)) >> 1;
            wr32(0x0060a928u, level);
        }
        ++ecx;
    } while (edx < rd32(0x0060ab74u));

    wr32(0x0060ab74u, edx);
    wr32(0x0060ab70u, esi);
    wr32(0x0060ab6cu, ecx);
    wr64(0x0060abe0u, mm0);
    wr64(0x0060abe8u, mm1);
    wr64(0x0060abf0u, mm2);
    wr64(0x0060abf8u, mm3);
}

} // namespace

// 0x0060c380: mix one block into the locked DirectSound region and return
// the number of bytes written (EAX). Registers are preserved (PUSHAD/POPAD).
extern "C" void dfbhd_mix_block(X86 *c) {
    uint32_t result = 0;
    if (rd32(0x0060a91cu) == 1 && rd32(0x0060d9e0u) == 0 && rd32(0x0060d9e4u) == 0) {
        uint32_t saved[8];
        for (int i = 0; i < 8; ++i)
            saved[i] = c->r[i];
        mix(c);
        for (int i = 0; i < 8; ++i)
            c->r[i] = saved[i];
        result = rd32(0x0060ab74u) - rd32(0x00f644d8u);
        static const bool debug = getenv("DFBHD_MIX_DEBUG") != nullptr;
        if (debug) {
            static uint32_t blocks = 0, peak = 0, active = 0;
            const uint32_t dest = rd32(0x00f644d8u);
            for (uint32_t i = 0; i + 1 < result; i += 2) {
                const int32_t v = int16_t(rd16(dest + i));
                const uint32_t m = uint32_t(v < 0 ? -v : v);
                peak = m > peak ? m : peak;
            }
            for (uint32_t k = 0; k < kChannels; ++k)
                active += rd8(site_of(k)) == 0xa1;
            static FILE *raw = [] {
                const char *path = getenv("DFBHD_MIX_RAW");
                return path ? fopen(path, "wb") : nullptr;
            }();
            if (raw && result) {
                for (uint32_t i = 0; i < result; ++i)
                    fputc(rd8(dest + i), raw);
                fflush(raw);
            }
            if (blocks == 0)
                fprintf(stderr, "[mixer] frame %u bytes, rate shift %u\n", rd32(0x0060d9ecu),
                        rd32(0x0060d9f8u));
            if (++blocks % 200 == 0) {
                fprintf(stderr, "[mixer] %u blocks, last %u bytes, peak %u, avg active %.1f\n",
                        blocks, result, peak, active / 200.0);
                peak = active = 0;
            }
        }
    }
    c->r[R_EAX] = result;
    c->eip = rd32(c->r[R_ESP]);
    c->r[R_ESP] += 4;
    recomp_return(c);
}

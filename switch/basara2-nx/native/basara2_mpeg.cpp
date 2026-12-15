// The movie decoder's non-intra block decoding in basara2-nx (Sengoku Basara 2
// Heroes, RBSJ08), native. 0x804232D4 (and the 86 handlers its jump table at
// 0x80504978 sends each code to, 0x8042366C-0x80426D54) was 9.5% of the game
// thread while a movie played (testing run 21).
//
// MPEG-1 DCT coefficients (ISO 11172-2 table B.14) of one non-intra block:
// the block (64 halfwords) cleared, then run/level codes until the end of
// block, each coefficient dequantised and scaled for the IDCT:
//
//   pos   = (s8) scan[index]                    index += run (+1 after the first)
//   x     = ((2 * level + 1) * q * W[pos]) >> 4  (arithmetic)
//   x     = (x - 1) | 1, negated for a set sign bit
//   block[pos] = (x * prescale[pos] + 1024) >> 11
//
// The codes are read with the decoder's own tables (in the context at r3):
//   +2448  128 words for codes of up to eight bits (index: the seven bits after
//          the leading zero; byte 0 run, 1 level, 2 length with the sign; run
//          64 is the escape: six bits of run, eight of level, sixteen when
//          those are 0x00 or 0x80)
//   +2452, +2456, +2460, +2464, +2468, +2472  halfwords (level << 8 | run) for
//          the 11, 13, 14, 15, 16 and 17-bit codes, the last bit the sign
// and, ahead of them, the first coefficient's "1s" (run 0, level 1, two bits)
// and the others' "10" (end of block) and "11s" (run 0, level 1). The handlers
// the original jumps to decode the same codes, several at once when they fit
// in the byte it dispatched on; only those that read a table (codes longer
// than that byte) leave the code in the block's fields +0..+12 - kept so too.
//
// The bit reader is the original's: r0 the current word shifted by what was
// used, r6 the next word, r7 the bits used of r0's word, r8 the word after r6,
// all kept in the context at +2432..+2444.
//
//   r3  the decoder context        r4  the block: +0 run, +4 level, +8 sign,
//                                      +12 length, +16 the first position,
//                                      +20 the last, +28 the coefficients,
//                                      +32 the quantiser matrix, +36 q
// Returns the last position, negated when it is not the first.
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp), and a new one needs a translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <cstdint>

namespace basara2_mpeg {

// The original's bit reader, register for register.
struct Bits {
    uint32_t r0, r6, r7, r8;

    uint32_t Window() const { return r7 != 0 ? r0 | (r6 >> (32 - r7)) : r0; }

    void Skip(uint32_t n) {
        r7 += n;
        if (r7 >= 32) {
            r7 -= 32;
            r0 = r7 < 32 ? r6 << r7 : 0;
            r6 = Memory::Read32(r8);
            r8 += 4;
        } else {
            r0 = n < 32 ? r0 << n : 0;
        }
    }
};

// srw / slw: a shift of 32 or more is zero
inline uint32_t Srw(uint32_t value, uint32_t by) { return (by & 63) >= 32 ? 0 : value >> (by & 63); }

// One decoded code: what the block's fields +0..+12 hold for it.
struct Code {
    int32_t run;
    int32_t level;
    uint32_t sign;
    uint32_t length;
};

// The decoder's tables, read through Memory:: (inline fast paths).
struct Tables {
    uint32_t short8, t11, t13, t14, t15, t16, t17;
};

// A code starting with 0, from the window shifted past that 0 (`w`, the
// original's r5 after slwi 1) - 0x804233B8 to 0x80423564, and the long-code
// handlers 0x80426060 / 0x80426128 / 0x804261F0 and the escape at 0x80425F70.
inline Code TableCode(const Tables& t, uint32_t w) {
    Code c{};
    const uint32_t top = w >> 24;
    const auto half = [&](uint32_t table, uint32_t bits, uint32_t length) {
        const uint16_t entry = Memory::Read16(table + (bits & ~1u));
        c.length = length;
        c.run = entry & 0xFF;
        c.level = static_cast<int8_t>(entry >> 8);
        c.sign = bits & 1;
    };
    if (top >= 8) {
        const uint32_t entry = Memory::Read32(t.short8 + ((top << 1) & ~3u));
        c.run = static_cast<int32_t>(entry & 0xFF);
        if (c.run != 64) {
            c.length = entry >> 16;
            c.sign = Srw(w, 33 - c.length) & 1;
            c.level = static_cast<int8_t>(entry >> 8);
            return c;
        }
        // the escape: six bits of run, eight (or sixteen) of level
        const uint32_t low7 = (w >> 13) & 0x7F;
        const uint32_t r10 = (w >> 11) & 0xFFFF;
        c.run = static_cast<int8_t>((static_cast<int32_t>(r10) >> 2) >> 8);
        int32_t level = static_cast<int8_t>((w >> 13) & 0xFF);
        c.length = 20;
        if (low7 == 0) {
            c.length = 28;
            level = static_cast<int32_t>((static_cast<uint32_t>(level) << 1) | ((w >> 5) & 0xFF));
        }
        if (level < 0) {
            c.sign = 1;
            level = -level;
        } else {
            c.sign = 0;
        }
        c.level = level;
        return c;
    }
    if (top >= 4) {
        half(t.t11, w >> 22, 11);
    } else if (top >= 2) {
        half(t.t13, w >> 20, 13);
    } else if (top == 1) {
        half(t.t14, w >> 19, 14);
    } else if (w << 8 & 0x80000000u) {
        half(t.t15, (w << 8) >> 26 & 0x1F, 15);
    } else if (w << 9 & 0x80000000u) {
        half(t.t16, (w << 9) >> 26 & 0x1F, 16);
    } else {
        half(t.t17, (w << 9) >> 25 & 0x1F, 17);
    }
    return c;
}

// The length of the code at the window (a code after the first), to know
// whether the original's handler for its byte decodes it inline (it fits the
// byte) or through the tables (it does not).
inline uint32_t CodeLength(const Tables& t, uint32_t window) {
    if (window & 0x80000000u) {
        return (window & 0x40000000u) ? 3 : 2;  // "11s", "10"
    }
    return TableCode(t, window << 1).length;
}

struct Block {
    uint32_t coefficients, matrix, scan, prescale;
    int32_t q;
};

// Dequantised and stored: the position. Non-intra (2 level + 1) q W / 16,
// intra (0x8041C674) 2 level q W / 16.
template <bool Intra>
inline int32_t Store(const Block& b, uint32_t index, const Code& c) {
    const int32_t pos = static_cast<int8_t>(Memory::Read8(b.scan + index));
    const uint32_t w = Memory::Read8(b.matrix + static_cast<uint32_t>(pos));
    uint32_t x = static_cast<uint32_t>(Intra ? 2 * c.level : 2 * c.level + 1) * static_cast<uint32_t>(b.q);
    x = static_cast<uint32_t>(static_cast<int32_t>(x * w) >> 4);
    x = (x - 1) | 1;
    if (c.sign != 0) {
        x = 0u - x;
    }
    const int32_t scale = static_cast<int16_t>(Memory::Read16(b.prescale + static_cast<uint32_t>(pos) * 2));
    const int32_t value = static_cast<int32_t>(x * static_cast<uint32_t>(scale) + 1024) >> 11;
    Memory::Write16(b.coefficients + static_cast<uint32_t>(pos) * 2, static_cast<uint16_t>(value));
    return pos;
}

// The codes after the first, until "10" (see above): `index` the last
// position's index, `lastPos` its position. From each dispatch point, the
// codes that fit in the byte dispatched on are decoded inline (no fields
// written), or the one that does not fit through the tables (its fields
// written).
template <bool Intra>
void DecodeRest(Bits& bits, const Tables& t, const Block& b, uint32_t blk, uint32_t& index, int32_t& lastPos) {
    for (;;) {
        const uint32_t window = bits.Window();
        if (CodeLength(t, window) > 8) {
            const Code c = TableCode(t, window << 1);
            Memory::Write32(blk + 0, static_cast<uint32_t>(c.run));
            Memory::Write32(blk + 4, static_cast<uint32_t>(c.level));
            Memory::Write32(blk + 8, c.sign);
            Memory::Write32(blk + 12, c.length);
            bits.Skip(c.length);
            index += static_cast<uint32_t>(c.run) + 1;
            lastPos = Store<Intra>(b, index, c);
            continue;
        }
        uint32_t used = 0;
        bool end = false;
        for (;;) {
            const uint32_t at = window << used;
            Code c{};
            if (at & 0x80000000u) {
                if (!(at & 0x40000000u)) {
                    if (used + 2 <= 8) {  // end of block
                        used += 2;
                        end = true;
                    }
                    break;
                }
                c = {0, 1, (at >> 29) & 1, 3};
            } else {
                c = TableCode(t, at << 1);
            }
            if (used + c.length > 8) {
                break;
            }
            used += c.length;
            index += static_cast<uint32_t>(c.run) + 1;
            lastPos = Store<Intra>(b, index, c);
        }
        bits.Skip(used);
        if (end) {
            return;
        }
    }
}

Tables ReadTables(uint32_t dc) {
    return Tables{Memory::Read32(dc + 2448), Memory::Read32(dc + 2452), Memory::Read32(dc + 2456),
                  Memory::Read32(dc + 2460), Memory::Read32(dc + 2464), Memory::Read32(dc + 2468),
                  Memory::Read32(dc + 2472)};
}

Block ReadBlock(uint32_t dc, uint32_t blk) {
    Block b{};
    b.coefficients = Memory::Read32(blk + 28);
    b.matrix = Memory::Read32(blk + 32);
    b.q = static_cast<int32_t>(Memory::Read32(blk + 36));
    b.scan = Memory::Read32(dc + 2476);
    b.prescale = Memory::Read32(dc + 2484);
    return b;
}

// 0x80426D20 / 0x8041FC7C: the result, the bit reader kept.
int32_t Finish(CpuContext* ctx, uint32_t dc, uint32_t blk, const Bits& bits, int32_t firstPos, int32_t lastPos) {
    const int32_t result = lastPos == firstPos ? lastPos : -lastPos;
    Memory::Write32(blk + 16, static_cast<uint32_t>(firstPos));
    Memory::Write32(blk + 20, static_cast<uint32_t>(result));
    Memory::Write32(dc + 2432, bits.r0);
    Memory::Write32(dc + 2436, bits.r6);
    Memory::Write32(dc + 2440, bits.r7);
    Memory::Write32(dc + 2444, bits.r8);
    ctx->gpr[3] = static_cast<uint32_t>(result);
    return result;
}

}  // namespace basara2_mpeg

// 0x804232D4: r3 the decoder context, r4 the block (see above).
extern "C" void Basara2_MpegNonIntraBlock(CpuContext* ctx) {
    using namespace basara2_mpeg;
    const uint32_t dc = ctx->gpr[3], blk = ctx->gpr[4];

    const Block b = ReadBlock(dc, blk);
    const Tables t = ReadTables(dc);

    // the block cleared
    if (uint8_t* host = MemoryInline::ResolveRangeHost(b.coefficients, 0, 128, false, true)) {
        for (int i = 0; i < 128; ++i) {
            host[i] = 0;
        }
    } else {
        for (uint32_t i = 0; i < 128; i += 4) {
            Memory::Write32(b.coefficients + i, 0);
        }
    }

    Bits bits{Memory::Read32(dc + 2432), Memory::Read32(dc + 2436), Memory::Read32(dc + 2440),
              Memory::Read32(dc + 2444)};

    // The first coefficient: "1s", or a table code.
    Code first{};
    const uint32_t w0 = bits.Window();
    if (w0 & 0x80000000u) {
        first = {0, 1, (w0 >> 30) & 1, 2};
    } else {
        first = TableCode(t, w0 << 1);
    }
    Memory::Write32(blk + 0, static_cast<uint32_t>(first.run));
    Memory::Write32(blk + 4, static_cast<uint32_t>(first.level));
    Memory::Write32(blk + 8, first.sign);
    Memory::Write32(blk + 12, first.length);
    bits.Skip(first.length);
    uint32_t index = static_cast<uint32_t>(first.run);
    const int32_t firstPos = Store<false>(b, index, first);
    int32_t lastPos = firstPos;
    DecodeRest<false>(bits, t, b, blk, index, lastPos);
    const int32_t result = Finish(ctx, dc, blk, bits, firstPos, lastPos);
    ctx->gpr[0] = bits.r0;
    ctx->gpr[6] = bits.r6;
    ctx->gpr[7] = bits.r7;
    ctx->gpr[8] = bits.r8;
    ctx->gpr[5] = static_cast<uint32_t>(firstPos);
    ctx->gpr[9] = static_cast<uint32_t>(result);
}

// 0x8041C674: the same for an intra block (the table at 0x804A7178 holds both):
// the DC first, then every code as after the first above, from index 0, with
// the intra dequantisation; the block is not cleared here.
//
//   DC: the next 16 bits; the byte at (r4+44)[top 7 bits] gives the size
//   (high nibble) and the code's length (low); `size` bits after the code,
//   masked with the halfword at (r3+2480)[length], are the difference (its
//   top bit clear: negative, minus 2^size - 1). The predictor at *(r4+40)
//   grows by difference * 8, and block[0] is the predictor * 8.
extern "C" void Basara2_MpegIntraBlock(CpuContext* ctx) {
    using namespace basara2_mpeg;
    const uint32_t dc = ctx->gpr[3], blk = ctx->gpr[4];
    const Block b = ReadBlock(dc, blk);
    const Tables t = ReadTables(dc);
    Bits bits{Memory::Read32(dc + 2432), Memory::Read32(dc + 2436), Memory::Read32(dc + 2440),
              Memory::Read32(dc + 2444)};

    // (r12: sixteen bits at the reader's position, from its two words)
    uint32_t window16 = bits.r0 >> 16;
    if (static_cast<int32_t>(bits.r7) > 16) {
        window16 |= Srw(bits.r6, 48 - bits.r7);
    }
    const uint8_t sizeCode = Memory::Read8(Memory::Read32(blk + 44) + (window16 >> 9));
    uint32_t size = sizeCode >> 4;
    uint32_t length = sizeCode & 15;
    int32_t difference = 0;
    if (size != 0) {
        const uint32_t mask = static_cast<uint32_t>(static_cast<int16_t>(Memory::Read16(Memory::Read32(dc + 2480) + length * 2)));
        length += size;
        const uint32_t top = 1u << (size - 1);
        uint32_t value = Srw(window16 & mask, 16 - length);
        if ((value & top) == 0) {
            value += 1 - (top << 1);
        }
        difference = static_cast<int32_t>(value << 3);
    }
    bits.Skip(length);
    const uint32_t predictor = Memory::Read32(blk + 40);
    const uint32_t dcValue = static_cast<uint32_t>(difference) + Memory::Read32(predictor);
    Memory::Write32(predictor, dcValue);
    Memory::Write16(b.coefficients, static_cast<uint16_t>(dcValue << 3));
    Memory::Write32(blk + 16, 0);
    Memory::Write32(blk + 20, 0);

    uint32_t index = 0;
    int32_t lastPos = 0;
    DecodeRest<true>(bits, t, b, blk, index, lastPos);
    const int32_t result = Finish(ctx, dc, blk, bits, 0, lastPos);
    // (this one keeps the reader in r0, r5, r6, r7)
    ctx->gpr[0] = bits.r0;
    ctx->gpr[5] = bits.r6;
    ctx->gpr[6] = bits.r7;
    ctx->gpr[7] = bits.r8;
    ctx->gpr[8] = 0;
    ctx->gpr[9] = static_cast<uint32_t>(result);
}

PPC_NATIVE_OVERRIDE_VOID(804232D4, Basara2_MpegNonIntraBlock, (CpuContext* ctx), (ctx));
PPC_NATIVE_OVERRIDE_VOID(8041C674, Basara2_MpegIntraBlock, (CpuContext* ctx), (ctx));

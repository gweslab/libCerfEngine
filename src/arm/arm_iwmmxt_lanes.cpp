#include "arm_iwmmxt_lanes.h"

namespace cerfengine {

namespace {

uint64_t Mask(uint32_t bits) { return bits >= 64u ? ~0ull : (1ull << bits) - 1u; }

uint64_t Lane(uint64_t v, uint32_t index, uint32_t bits) { return (v >> (index * bits)) & Mask(bits); }

int64_t Signed(uint64_t lane, uint32_t bits) {
    if (bits >= 64u) return static_cast<int64_t>(lane);
    const uint64_t sign = 1ull << (bits - 1u);
    return static_cast<int64_t>((lane ^ sign) - sign);
}

uint64_t Place(uint64_t lane, uint32_t index, uint32_t bits) { return (lane & Mask(bits)) << (index * bits); }

uint32_t Lanes(uint32_t bits) { return 64u / bits; }

uint32_t FlagNibble(uint32_t index, uint32_t bits) { return (index + 1u) * bits / 2u - 4u; }

uint32_t SaturationBit(uint32_t index, uint32_t bits) { return 1u << ((index + 1u) * bits / 8u - 1u); }

int64_t Clamp(int64_t value, int64_t low, int64_t high, bool& clamped) {
    clamped = value < low || value > high;
    return value < low ? low : value > high ? high : value;
}

int64_t SignedMax(uint32_t bits) { return static_cast<int64_t>(Mask(bits - 1u)); }

int64_t SignedMin(uint32_t bits) { return -SignedMax(bits) - 1; }

}

uint32_t IwmmxtLaneFlags(uint64_t value, uint32_t lane_bits) {
    uint32_t flags = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t lane = Lane(value, i, lane_bits);
        const uint32_t base = FlagNibble(i, lane_bits);
        if ((lane >> (lane_bits - 1u)) != 0u) flags |= 8u << base;
        if (lane == 0u) flags |= 4u << base;
    }
    return flags;
}

IwmmxtResult IwmmxtAddSub(uint64_t a, uint64_t b, uint32_t lane_bits, IwmmxtSaturation sat, bool subtract) {
    IwmmxtResult r;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t ua = Lane(a, i, lane_bits);
        const uint64_t ub = Lane(b, i, lane_bits);
        bool           clamped = false;
        uint64_t       lane    = subtract ? ua - ub : ua + ub;
        if (sat == IwmmxtSaturation::kUnsigned) {
            const int64_t t = subtract ? static_cast<int64_t>(ua) - static_cast<int64_t>(ub)
                                       : static_cast<int64_t>(ua) + static_cast<int64_t>(ub);
            lane = static_cast<uint64_t>(Clamp(t, 0, static_cast<int64_t>(Mask(lane_bits)), clamped));
        } else if (sat == IwmmxtSaturation::kSigned) {
            const int64_t sa = Signed(ua, lane_bits);
            const int64_t sb = Signed(ub, lane_bits);
            lane = static_cast<uint64_t>(Clamp(subtract ? sa - sb : sa + sb, SignedMin(lane_bits), SignedMax(lane_bits), clamped));
        }
        r.value |= Place(lane, i, lane_bits);
        if (clamped) r.saturation |= SaturationBit(i, lane_bits);
    }
    r.flags = IwmmxtLaneFlags(r.value, lane_bits);
    return r;
}

IwmmxtResult IwmmxtPack(uint64_t a, uint64_t b, uint32_t lane_bits, bool is_signed) {
    IwmmxtResult   r;
    const uint32_t out_bits = lane_bits / 2u;
    const uint32_t per      = Lanes(lane_bits);
    const int64_t  low      = is_signed ? SignedMin(out_bits) : 0;
    const int64_t  high     = is_signed ? SignedMax(out_bits) : static_cast<int64_t>(Mask(out_bits));
    for (uint32_t j = 0; j < 2u * per; ++j) {
        const uint64_t source  = j < per ? a : b;
        bool           clamped = false;
        const int64_t  lane    = Clamp(Signed(Lane(source, j % per, lane_bits), lane_bits), low, high, clamped);
        r.value |= Place(static_cast<uint64_t>(lane), j, out_bits);
        if (clamped) r.saturation |= SaturationBit(j, out_bits);
    }
    r.flags = IwmmxtLaneFlags(r.value, out_bits);
    return r;
}

uint64_t IwmmxtCompare(uint64_t a, uint64_t b, uint32_t lane_bits, bool greater, bool is_signed) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t ua = Lane(a, i, lane_bits);
        const uint64_t ub = Lane(b, i, lane_bits);
        const bool     hit = !greater ? ua == ub
                           : is_signed ? Signed(ua, lane_bits) > Signed(ub, lane_bits)
                                       : ua > ub;
        if (hit) r |= Place(Mask(lane_bits), i, lane_bits);
    }
    return r;
}

uint64_t IwmmxtMinMax(uint64_t a, uint64_t b, uint32_t lane_bits, bool max, bool is_signed) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t ua    = Lane(a, i, lane_bits);
        const uint64_t ub    = Lane(b, i, lane_bits);
        const bool     a_gt  = is_signed ? Signed(ua, lane_bits) > Signed(ub, lane_bits) : ua > ub;
        const bool     a_lt  = is_signed ? Signed(ua, lane_bits) < Signed(ub, lane_bits) : ua < ub;
        r |= Place((max ? a_gt : a_lt) ? ua : ub, i, lane_bits);
    }
    return r;
}

uint64_t IwmmxtAverage(uint64_t a, uint64_t b, uint32_t lane_bits, bool round) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i)
        r |= Place((Lane(a, i, lane_bits) + Lane(b, i, lane_bits) + (round ? 1u : 0u)) >> 1, i, lane_bits);
    return r;
}

uint64_t IwmmxtShift(uint64_t a, uint32_t count, uint32_t lane_bits, uint32_t kind) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t lane = Lane(a, i, lane_bits);
        uint64_t       out  = 0u;
        if (kind == kIwmmxtRotateRight) {
            const uint32_t n = count % lane_bits;
            out = n == 0u ? lane : (lane >> n) | (lane << (lane_bits - n));
        } else if (kind == kIwmmxtShiftRightArithmetic) {
            const int64_t s = Signed(lane, lane_bits);
            out = static_cast<uint64_t>(count >= lane_bits ? (s < 0 ? -1 : 0) : s >> count);
        } else if (count < lane_bits) {
            out = kind == kIwmmxtShiftLeft ? lane << count : lane >> count;
        }
        r |= Place(out, i, lane_bits);
    }
    return r;
}

uint64_t IwmmxtUnpackInterleave(uint64_t a, uint64_t b, uint32_t lane_bits, bool high) {
    const uint32_t half = Lanes(lane_bits) / 2u;
    uint64_t       r    = 0u;
    for (uint32_t i = 0; i < half; ++i) {
        const uint32_t from = high ? half + i : i;
        r |= Place(Lane(a, from, lane_bits), 2u * i, lane_bits) | Place(Lane(b, from, lane_bits), 2u * i + 1u, lane_bits);
    }
    return r;
}

uint64_t IwmmxtUnpackExtend(uint64_t a, uint32_t lane_bits, bool high, bool is_signed) {
    const uint32_t half = Lanes(lane_bits) / 2u;
    uint64_t       r    = 0u;
    for (uint32_t i = 0; i < half; ++i) {
        const uint64_t lane = Lane(a, high ? half + i : i, lane_bits);
        r |= Place(is_signed ? static_cast<uint64_t>(Signed(lane, lane_bits)) : lane, i, 2u * lane_bits);
    }
    return r;
}

uint64_t IwmmxtMultiply(uint64_t a, uint64_t b, bool is_signed, bool high) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint64_t ua = Lane(a, i, 16u);
        const uint64_t ub = Lane(b, i, 16u);
        const uint64_t product =
            is_signed ? static_cast<uint64_t>(Signed(ua, 16u) * Signed(ub, 16u)) : ua * ub;
        r |= Place(high ? product >> 16 : product, i, 16u);
    }
    return r;
}

uint64_t IwmmxtMultiplyAdd(uint64_t a, uint64_t b, bool is_signed) {
    uint64_t r = 0u;
    for (uint32_t w = 0; w < 2u; ++w) {
        uint64_t sum = 0u;
        for (uint32_t h = 2u * w; h < 2u * w + 2u; ++h) {
            const uint64_t ua = Lane(a, h, 16u);
            const uint64_t ub = Lane(b, h, 16u);
            sum += is_signed ? static_cast<uint64_t>(Signed(ua, 16u) * Signed(ub, 16u)) : ua * ub;
        }
        r |= Place(sum, w, 32u);
    }
    return r;
}

uint64_t IwmmxtMultiplyAccumulate(uint64_t a, uint64_t b, bool is_signed) {
    uint64_t sum = 0u;
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint64_t ua = Lane(a, i, 16u);
        const uint64_t ub = Lane(b, i, 16u);
        sum += is_signed ? static_cast<uint64_t>(Signed(ua, 16u) * Signed(ub, 16u)) : ua * ub;
    }
    return sum;
}

uint64_t IwmmxtSumAbsoluteDifferences(uint64_t a, uint64_t b, uint32_t lane_bits) {
    uint64_t sum = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) {
        const uint64_t ua = Lane(a, i, lane_bits);
        const uint64_t ub = Lane(b, i, lane_bits);
        sum += ua > ub ? ua - ub : ub - ua;
    }
    return sum;
}

uint64_t IwmmxtAccumulateLanes(uint64_t a, uint32_t lane_bits) {
    uint64_t sum = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) sum += Lane(a, i, lane_bits);
    return sum;
}

uint64_t IwmmxtAlign(uint64_t a, uint64_t b, uint32_t bytes) {
    return bytes == 0u ? a : (a >> (8u * bytes)) | (b << (64u - 8u * bytes));
}

uint64_t IwmmxtShuffleHalfwords(uint64_t a, uint32_t order) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < 4u; ++i) r |= Place(Lane(a, (order >> (2u * i)) & 3u, 16u), i, 16u);
    return r;
}

uint64_t IwmmxtBroadcast(uint32_t value, uint32_t lane_bits) {
    uint64_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i) r |= Place(value, i, lane_bits);
    return r;
}

uint64_t IwmmxtInsert(uint64_t a, uint32_t value, uint32_t lane_bits, uint32_t index) {
    return (a & ~Place(Mask(lane_bits), index, lane_bits)) | Place(value, index, lane_bits);
}

uint32_t IwmmxtExtract(uint64_t a, uint32_t lane_bits, uint32_t index, bool is_signed) {
    const uint64_t lane = Lane(a, index, lane_bits);
    return static_cast<uint32_t>(is_signed ? static_cast<uint64_t>(Signed(lane, lane_bits)) : lane);
}

uint32_t IwmmxtMostSignificantBits(uint64_t a, uint32_t lane_bits) {
    uint32_t r = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i)
        r |= static_cast<uint32_t>(Lane(a, i, lane_bits) >> (lane_bits - 1u)) << i;
    return r;
}

uint32_t IwmmxtZeroFlags(uint64_t value, uint32_t lane_bits) {
    uint32_t flags = 0u;
    for (uint32_t i = 0; i < Lanes(lane_bits); ++i)
        if (Lane(value, i, lane_bits) == 0u) flags |= 4u << FlagNibble(i, lane_bits);
    return flags;
}

}

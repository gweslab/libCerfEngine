#pragma once

#include <cstdint>

namespace cerfengine {

struct IwmmxtResult {
    uint64_t value      = 0u;
    uint32_t flags      = 0u;
    uint32_t saturation = 0u;
};

enum class IwmmxtSaturation : uint32_t { kNone = 0u, kUnsigned = 1u, kSigned = 3u };

uint32_t     IwmmxtLaneFlags(uint64_t value, uint32_t lane_bits);
IwmmxtResult IwmmxtAddSub(uint64_t a, uint64_t b, uint32_t lane_bits, IwmmxtSaturation sat, bool subtract);
IwmmxtResult IwmmxtPack(uint64_t a, uint64_t b, uint32_t lane_bits, bool is_signed);
uint64_t     IwmmxtCompare(uint64_t a, uint64_t b, uint32_t lane_bits, bool greater, bool is_signed);
uint64_t     IwmmxtMinMax(uint64_t a, uint64_t b, uint32_t lane_bits, bool max, bool is_signed);
uint64_t     IwmmxtAverage(uint64_t a, uint64_t b, uint32_t lane_bits, bool round);
uint64_t     IwmmxtShift(uint64_t a, uint32_t count, uint32_t lane_bits, uint32_t kind);
uint64_t     IwmmxtUnpackInterleave(uint64_t a, uint64_t b, uint32_t lane_bits, bool high);
uint64_t     IwmmxtUnpackExtend(uint64_t a, uint32_t lane_bits, bool high, bool is_signed);
uint64_t     IwmmxtMultiply(uint64_t a, uint64_t b, bool is_signed, bool high);
uint64_t     IwmmxtMultiplyAdd(uint64_t a, uint64_t b, bool is_signed);
uint64_t     IwmmxtMultiplyAccumulate(uint64_t a, uint64_t b, bool is_signed);
uint64_t     IwmmxtSumAbsoluteDifferences(uint64_t a, uint64_t b, uint32_t lane_bits);
uint64_t     IwmmxtAccumulateLanes(uint64_t a, uint32_t lane_bits);
uint64_t     IwmmxtAlign(uint64_t a, uint64_t b, uint32_t bytes);
uint64_t     IwmmxtShuffleHalfwords(uint64_t a, uint32_t order);
uint64_t     IwmmxtBroadcast(uint32_t value, uint32_t lane_bits);
uint64_t     IwmmxtInsert(uint64_t a, uint32_t value, uint32_t lane_bits, uint32_t index);
uint32_t     IwmmxtExtract(uint64_t a, uint32_t lane_bits, uint32_t index, bool is_signed);
uint32_t     IwmmxtMostSignificantBits(uint64_t a, uint32_t lane_bits);
uint32_t     IwmmxtZeroFlags(uint64_t value, uint32_t lane_bits);

inline constexpr uint32_t kIwmmxtShiftRightLogical    = 0u;
inline constexpr uint32_t kIwmmxtShiftRightArithmetic = 1u;
inline constexpr uint32_t kIwmmxtShiftLeft            = 2u;
inline constexpr uint32_t kIwmmxtRotateRight          = 3u;

}

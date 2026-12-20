#pragma once

#include <cstdint>

namespace cerfengine {

enum class X86InsnKind : uint8_t {
    kUndecoded,
    kTruncated,
    kJmpFarPtr,
    kJmpRel,
    kJcc,
    kXchgAccum,
    kXchgRm,
    kFlagOp,
    kMovRegImm,
    kMovRm,
    kMovSreg,
    kIncDec,
    kAlu,
    kTest,
    kPortIo,
    kShift,
    kRet,
    kDivide,
    kLea,
    kDescriptorTableLoad,
    kMovControl,
    kLoop,
    kString,
    kCallRel,
    kCallFarPtr,
    kWbinvd,
    kPush,
    kPop,
    kPushAll,
    kMovzx,
    kCallIndirect,
    kJmpIndirect,
    kNot,
    kCpuid,
    kMsr,
    kMultiply,
    kFlagStack,
    kNeg,
    kRsm,
    kIret,
    kRdtsc,
    kCount,
};

constexpr X86InsnKind kX86FirstTranslatedKind = X86InsnKind::kJmpFarPtr;

}

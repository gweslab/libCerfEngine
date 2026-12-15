#include "arm_ir_rig.h"

#include <cerfengine/byte_order.h>

#include <initializer_list>

namespace {

uint32_t RamWord(const ArmIrRig& rig, uint32_t pa) {
    return cerfengine::le::U32(rig.Host().Ram().data(), pa - kRigRamBase);
}

uint8_t RamByte(const ArmIrRig& rig, uint32_t pa) { return rig.Host().Ram()[pa - kRigRamBase]; }

uint32_t RamHalf(const ArmIrRig& rig, uint32_t pa) {
    return static_cast<uint32_t>(RamByte(rig, pa)) | static_cast<uint32_t>(RamByte(rig, pa + 1u)) << 8;
}

cerfengine::ArmCpuState Registers(std::initializer_list<uint32_t> values) {
    cerfengine::ArmCpuState s{};
    uint32_t                i = 0;
    for (uint32_t v : values) s.gprs[i++] = v;
    return s;
}

cerfengine::ArmFeatures Features(bool v7) {
    cerfengine::ArmFeatures f{};
    f.arch_v6 = v7;
    f.arch_v7 = v7;
    return f;
}

void CheckStores(bool verify, bool v7) {
    ArmIrRig rig(verify, Features(v7));
    rig.Host().EnableMmioLog();
    const std::vector<uint32_t> program = {
        0xE5A0003Cu,
        0xE7A33004u,
        0xE5E22001u,
        0xE4811004u,
        0xE5A55004u,
        0xE1E660B2u,
        0xE0C770B4u,
        kRigBranchSelf,
    };
    const auto status = rig.Run(
        program, Registers({0x1000u, 0x2000u, 0x30A5u, 0x4000u, 8u, kRigMmioPa, 0x5000u, 0x6000u}));
    TEST_CHECK(status != cerfengine::GuestEngine::RunStatus::kHalted);
    const cerfengine::ArmCpuState& s = rig.State();
    TEST_CHECK(s.cpsr.bits.mode != cerfengine::ArmMode::kUndefined);
    TEST_CHECK(RamWord(rig, 0x103Cu) == 0x1000u);
    TEST_CHECK(s.gprs[0] == 0x103Cu);
    TEST_CHECK(RamWord(rig, 0x4008u) == 0x4000u);
    TEST_CHECK(s.gprs[3] == 0x4008u);
    TEST_CHECK(RamByte(rig, 0x30A6u) == 0xA5u);
    TEST_CHECK(s.gprs[2] == 0x30A6u);
    TEST_CHECK(RamWord(rig, 0x2000u) == 0x2000u);
    TEST_CHECK(s.gprs[1] == 0x2004u);
    TEST_CHECK(RamHalf(rig, 0x5002u) == 0x5000u);
    TEST_CHECK(s.gprs[6] == 0x5002u);
    TEST_CHECK(RamHalf(rig, 0x6000u) == 0x6000u);
    TEST_CHECK(s.gprs[7] == 0x6004u);
    const std::vector<TestHost::MmioAccess>& log = rig.Host().MmioLog();
    TEST_CHECK(log.size() == 1u);
    TEST_CHECK(log[0].write && log[0].pa == kRigMmioPa + 4u && log[0].value == kRigMmioPa && log[0].width == 4u);
    TEST_CHECK(s.gprs[5] == kRigMmioPa + 4u);
}

void CheckUndefined(bool verify, bool v7, uint32_t word) {
    ArmIrRig rig(verify, Features(v7));
    const std::vector<uint32_t> program = {word, kRigBranchSelf};
    rig.Run(program, Registers({0x1000u}));
    TEST_CHECK(rig.State().cpsr.bits.mode == cerfengine::ArmMode::kUndefined);
    TEST_CHECK(rig.State().gprs[0] == 0x1000u);
}

constexpr uint16_t kThumbBranchSelf = 0xE7FEu;
constexpr uint32_t kThumbUserCpsr   = 0x30u;

cerfengine::ArmFeatures Thumb2Features() {
    cerfengine::ArmFeatures f = Features(true);
    f.thumb                   = true;
    f.thumb2                  = true;
    return f;
}

std::vector<uint32_t> Pack(std::initializer_list<uint16_t> halfwords) {
    std::vector<uint32_t> words((halfwords.size() + 1u) / 2u, 0u);
    uint32_t              i = 0;
    for (uint16_t h : halfwords) {
        words[i / 2u] |= static_cast<uint32_t>(h) << (16u * (i % 2u));
        ++i;
    }
    return words;
}

void CheckThumbStores(bool verify) {
    ArmIrRig rig(verify, Thumb2Features());
    const std::vector<uint32_t> program =
        Pack({0xF840u, 0x0F04u, 0xF821u, 0x1B02u, 0xF802u, 0x2F01u, kThumbBranchSelf});
    const auto status = rig.Run(program, Registers({0x1000u, 0x5000u, 0x30A5u}), 0u, kThumbUserCpsr);
    TEST_CHECK(status != cerfengine::GuestEngine::RunStatus::kHalted);
    const cerfengine::ArmCpuState& s = rig.State();
    TEST_CHECK(s.cpsr.bits.mode != cerfengine::ArmMode::kUndefined);
    TEST_CHECK(RamWord(rig, 0x1004u) == 0x1000u);
    TEST_CHECK(s.gprs[0] == 0x1004u);
    TEST_CHECK(RamHalf(rig, 0x5000u) == 0x5000u);
    TEST_CHECK(s.gprs[1] == 0x5002u);
    TEST_CHECK(RamByte(rig, 0x30A6u) == 0xA5u);
    TEST_CHECK(s.gprs[2] == 0x30A6u);
}

void CheckThumbUndefined(bool verify, uint16_t first, uint16_t second) {
    ArmIrRig rig(verify, Thumb2Features());
    const std::vector<uint32_t> program = Pack({first, second, kThumbBranchSelf});
    rig.Run(program, Registers({0x1000u}), 0u, kThumbUserCpsr);
    TEST_CHECK(rig.State().cpsr.bits.mode == cerfengine::ArmMode::kUndefined);
    TEST_CHECK(rig.State().gprs[0] == 0x1000u);
}

}

int main() {
    for (const bool verify : {true, false}) {
        for (const bool v7 : {false, true}) {
            CheckStores(verify, v7);
            CheckUndefined(verify, v7, 0xE5B0003Cu);
            CheckUndefined(verify, v7, 0xE1F000B2u);
        }
        CheckThumbStores(verify);
        CheckThumbUndefined(verify, 0xF850u, 0x0F04u);
        CheckThumbUndefined(verify, 0xF830u, 0x0F02u);
    }
    std::printf("arm_store_writeback_source_test passed\n");
    return 0;
}

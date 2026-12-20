#include "x86_rig.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

using cerfengine::X86CpuState;

constexpr uint32_t kCodeBase  = 0x2000u;
constexpr uint32_t kCodeSlot  = 0x100u;
constexpr uint32_t kStack     = 0x8000u;
constexpr uint8_t  kHlt       = 0xF4u;
constexpr uint32_t kCarry     = cerfengine::kX86EflagsCf;
constexpr uint32_t kZero      = cerfengine::kX86EflagsZf;
constexpr uint32_t kOverflow  = cerfengine::kX86EflagsOf;

constexpr cerfengine::X86Features kPentiumMmx{0x543u, 1u, 0x756E6547u, 0x49656E69u, 0x6C65746Eu, 0x008001BFu};

class Program {
public:
    explicit Program(X86Rig& rig) : rig_(rig) {}

    uint32_t Enter(std::vector<uint8_t> bytes) {
        X86CpuState& s = rig_.Reset();
        for (uint32_t seg = 0; seg < cerfengine::kX86NumSeg; ++seg) {
            s.seg[seg].selector = 0u;
            s.seg[seg].base     = 0u;
        }
        s.gpr[cerfengine::kX86Esp] = kStack;
        const uint32_t at          = kCodeBase + slot_++ * kCodeSlot;
        bytes.push_back(0xEBu);
        bytes.push_back(0x00u);
        bytes.push_back(kHlt);
        rig_.LoadBytes(at, bytes);
        rig_.Enter(at);
        return at + static_cast<uint32_t>(bytes.size()) - 1u;
    }

    void Run(const std::vector<uint8_t>& bytes, const char* what) { rig_.RunUntil(Enter(bytes), what); }

private:
    X86Rig&  rig_;
    uint32_t slot_ = 0u;
};

uint32_t Reg(const X86Rig& rig, uint32_t reg) { return rig.State().gpr[reg]; }

void CpuidLeaves() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    p.Run({0x66u, 0x31u, 0xC0u, 0x0Fu, 0xA2u}, "CPUID leaf 0");
    X86RigExpect("CPUID leaf 0", "EAX", Reg(rig, cerfengine::kX86Eax), 1u);
    X86RigExpect("CPUID leaf 0", "EBX", Reg(rig, cerfengine::kX86Ebx), 0x756E6547u);
    X86RigExpect("CPUID leaf 0", "EDX", Reg(rig, cerfengine::kX86Edx), 0x49656E69u);
    X86RigExpect("CPUID leaf 0", "ECX", Reg(rig, cerfengine::kX86Ecx), 0x6C65746Eu);
    p.Run({0x66u, 0xB8u, 0x01u, 0x00u, 0x00u, 0x00u, 0x0Fu, 0xA2u}, "CPUID leaf 1");
    X86RigExpect("CPUID leaf 1", "EAX", Reg(rig, cerfengine::kX86Eax), 0x543u);
    X86RigExpect("CPUID leaf 1", "EBX", Reg(rig, cerfengine::kX86Ebx), 0u);
    X86RigExpect("CPUID leaf 1", "EDX", Reg(rig, cerfengine::kX86Edx), 0x008001BFu);
    p.Run({0x66u, 0xB8u, 0x02u, 0x00u, 0x00u, 0x00u, 0x0Fu, 0xA2u}, "CPUID leaf 2");
    X86RigExpect("CPUID leaf 2", "EAX", Reg(rig, cerfengine::kX86Eax), 0u);
    X86RigExpect("CPUID leaf 2", "EDX", Reg(rig, cerfengine::kX86Edx), 0u);
}

std::vector<uint8_t> MsrRoundTrip(uint8_t msr, uint8_t value) {
    return {0x66u, 0xB9u, msr,  0x00u, 0x00u, 0x00u, 0x66u, 0xB8u, value, 0x00u,
            0x00u, 0x00u, 0x66u, 0x31u, 0xD2u, 0x0Fu, 0x30u, 0x0Fu, 0x32u};
}

void TestRegisters() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    p.Run(MsrRoundTrip(0x0Eu, 0x48u), "TR12 write and read");
    X86RigExpect("TR12", "stored", rig.State().msr_tr12, 0x48u);
    X86RigExpect("TR12", "read EAX", Reg(rig, cerfengine::kX86Eax), 0x1Cu);
    X86RigExpect("TR12", "read EDX", Reg(rig, cerfengine::kX86Edx), 0u);
    p.Run(MsrRoundTrip(0x02u, 0x01u), "TR1 write and read");
    X86RigExpect("TR1", "read EAX", Reg(rig, cerfengine::kX86Eax), 0x05u);
    p.Enter({0x66u, 0xB9u, 0x0Fu, 0x00u, 0x00u, 0x00u, 0x0Fu, 0x32u});
    const std::string detail = rig.RunToHalt("RDMSR 0Fh");
    if (detail.find("#GP") == std::string::npos) TestFail("RDMSR 0Fh: halt \"%s\"", detail.c_str());
}

void MultiplyAndNegate() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    p.Run({0xB0u, 0x12u, 0xB1u, 0x10u, 0xF6u, 0xE1u, 0x9Cu, 0x5Bu}, "MUL CL");
    X86RigExpect("MUL CL", "AX", Reg(rig, cerfengine::kX86Eax) & 0xFFFFu, 0x0120u);
    X86RigExpect("MUL CL", "CF OF", Reg(rig, cerfengine::kX86Ebx) & (kCarry | kOverflow), kCarry | kOverflow);
    p.Run({0xB0u, 0x01u, 0xF6u, 0xD8u, 0x9Cu, 0x5Bu}, "NEG 1");
    X86RigExpect("NEG 1", "AL", Reg(rig, cerfengine::kX86Eax) & 0xFFu, 0xFFu);
    X86RigExpect("NEG 1", "CF OF", Reg(rig, cerfengine::kX86Ebx) & (kCarry | kOverflow), kCarry);
    p.Run({0xB0u, 0x80u, 0xF6u, 0xD8u, 0x9Cu, 0x5Bu}, "NEG 80h");
    X86RigExpect("NEG 80h", "CF OF", Reg(rig, cerfengine::kX86Ebx) & (kCarry | kOverflow), kCarry | kOverflow);
    p.Run({0xB0u, 0x00u, 0xF6u, 0xD8u, 0x9Cu, 0x5Bu}, "NEG 0");
    X86RigExpect("NEG 0", "CF ZF", Reg(rig, cerfengine::kX86Ebx) & (kCarry | kZero), kZero);
}

void PopFlags() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    p.Run({0xB8u, 0xD5u, 0x30u, 0x50u, 0x9Du, 0x9Cu, 0x5Bu}, "POPF IOPL 3");
    X86RigExpect("POPF IOPL 3", "FLAGS", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 0x30D7u);
    p.Enter({0xB8u, 0x00u, 0x01u, 0x50u, 0x9Du});
    const std::string detail = rig.RunToHalt("POPF TF");
    if (detail.find("TF") == std::string::npos) TestFail("POPF TF: halt \"%s\"", detail.c_str());
}

void CompareStrings() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    rig.LoadBytes(0x3000u, {'A', 'B', 'C', 'D'});
    rig.LoadBytes(0x3100u, {'A', 'B', 'X', 'D'});
    p.Run({0xFCu, 0xBEu, 0x00u, 0x30u, 0xBFu, 0x00u, 0x31u, 0xB9u, 0x04u, 0x00u, 0xF3u, 0xA6u, 0x9Cu, 0x5Bu},
          "REPE CMPSB");
    X86RigExpect("REPE CMPSB", "CX", Reg(rig, cerfengine::kX86Ecx) & 0xFFFFu, 1u);
    X86RigExpect("REPE CMPSB", "SI", Reg(rig, cerfengine::kX86Esi) & 0xFFFFu, 0x3003u);
    X86RigExpect("REPE CMPSB", "DI", Reg(rig, cerfengine::kX86Edi) & 0xFFFFu, 0x3103u);
    X86RigExpect("REPE CMPSB", "CF ZF", Reg(rig, cerfengine::kX86Ebx) & (kCarry | kZero), kCarry);
}

void SystemManagementMode() {
    constexpr uint32_t kStub      = 0x38000u;
    constexpr uint32_t kSaveTop   = 0x30000u + 0x8000u;
    constexpr uint32_t kRelocated = 0x000A0000u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    rig.LoadBytes(kStub, {0x66u, 0xB8u, 0x00u, 0x00u, 0x0Au, 0x00u, 0xBFu, 0xF8u, 0xFEu, 0x2Eu, 0x66u, 0x89u, 0x05u,
                          0x0Fu, 0xAAu});
    const uint32_t end   = p.Enter({0x66u, 0xBBu, 0x44u, 0x33u, 0x22u, 0x11u});
    const uint32_t start = rig.State().lip;
    rig.Cpu().State()->gpr[cerfengine::kX86Eax] = 0xCAFEBABEu;
    rig.RaiseSmi();
    rig.RunUntil(end, "SMI relocation stub");
    X86RigExpect("SMM", "SMBASE", rig.State().smbase, kRelocated);
    X86RigExpect("SMM", "in SMM", rig.State().smm, 0u);
    X86RigExpect("SMM", "EAX", Reg(rig, cerfengine::kX86Eax), 0xCAFEBABEu);
    X86RigExpect("SMM", "EBX", Reg(rig, cerfengine::kX86Ebx), 0x11223344u);
    X86RigExpect("SMM", "saved EIP", rig.ReadDword(kSaveTop + 0x7FF0u), start);
    X86RigExpect("SMM", "saved EAX", rig.ReadDword(kSaveTop + 0x7FD0u), 0xCAFEBABEu);
    X86RigExpect("SMM", "revision", rig.ReadDword(kSaveTop + 0x7EFCu), 0x00030000u);
    X86RigExpect("SMM", "SMBASE slot", rig.ReadDword(kSaveTop + 0x7EF8u), kRelocated);
    X86RigExpect("SMM", "SMIACT# changes", rig.SmiActiveChanges(), 2u);
    X86RigExpect("SMM", "SMIACT# at end", rig.SmiActive() ? 1u : 0u, 0u);
    p.Enter({0x0Fu, 0xAAu});
    const std::string detail = rig.RunToHalt("RSM outside SMM");
    if (detail.find("RSM outside SMM") == std::string::npos) TestFail("RSM outside SMM: halt \"%s\"", detail.c_str());
}

void SmiDeliveryHalt() {
    constexpr uint32_t kUnbackedSmbase = 0x00200000u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    p.Enter({0x90u});
    const uint32_t start      = rig.State().lip;
    rig.Cpu().State()->smbase = kUnbackedSmbase;
    rig.RaiseSmi();
    rig.RunToHalt("SMI with an unbacked save area");
    X86RigExpect("SMI halt", "in SMM", rig.State().smm, 0u);
    X86RigExpect("SMI halt", "SMI latched", rig.State().smi_latched, 1u);
    X86RigExpect("SMI halt", "restart point", rig.State().lip, start);
}

void ExternalInterruptAfterSti() {
    constexpr uint32_t kHandler = 0x3000u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    rig.LoadDword(0x08u * 4u, kHandler);
    rig.LoadBytes(kHandler, {0x89u, 0xD9u, 0xCFu});
    const uint32_t end = p.Enter({0xFBu, 0xBBu, 0x01u, 0x00u, 0xBBu, 0x02u, 0x00u});
    rig.RaiseInterrupt(0x08u);
    rig.RunUntil(end, "STI then INTR");
    X86RigExpect("INTR", "acknowledges", rig.Acknowledges(), 1u);
    X86RigExpect("INTR", "CX seen by the handler", Reg(rig, cerfengine::kX86Ecx) & 0xFFFFu, 1u);
    X86RigExpect("INTR", "BX", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 2u);
    X86RigExpect("INTR", "SP", Reg(rig, cerfengine::kX86Esp), kStack);
    X86RigExpect("INTR", "IF", rig.State().eflags & cerfengine::kX86EflagsIf, cerfengine::kX86EflagsIf);
}

void ExternalInterruptAfterStiJumpToSelf() {
    constexpr uint32_t kHandler = 0x3100u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    rig.LoadDword(0x09u * 4u, kHandler);
    rig.LoadBytes(kHandler, {0xBBu, 0x55u, 0x00u, 0xF4u});
    p.Enter({0xFBu, 0xEBu, 0xFEu});
    const uint32_t jump = rig.State().lip + 1u;
    rig.RaiseInterrupt(0x09u);
    rig.RunUntil(kHandler + 3u, "STI then JMP $ then INTR");
    X86RigExpect("INTR after JMP $", "BX", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 0x55u);
    X86RigExpect("INTR after JMP $", "pushed IP", rig.ReadDword(kStack - 6u) & 0xFFFFu, jump & 0xFFFFu);
}

void ExternalInterruptAfterStiReturn() {
    constexpr uint32_t kHandler = 0x3200u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    rig.LoadDword(0x0Au * 4u, kHandler);
    rig.LoadBytes(kHandler, {0x89u, 0xD9u, 0xCFu});
    const uint32_t end = p.Enter({0x68u, 0x05u, 0x20u, 0xFBu, 0xC3u, 0xBBu, 0x07u, 0x00u});
    rig.RaiseInterrupt(0x0Au);
    rig.RunUntil(end, "STI then RET then INTR");
    X86RigExpect("INTR after RET", "acknowledges", rig.Acknowledges(), 1u);
    X86RigExpect("INTR after RET", "CX seen by the handler", Reg(rig, cerfengine::kX86Ecx) & 0xFFFFu, 0u);
    X86RigExpect("INTR after RET", "BX", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 7u);
    X86RigExpect("INTR after RET", "SP", Reg(rig, cerfengine::kX86Esp), kStack);
}

void ExternalInterruptAfterPopf() {
    constexpr uint32_t kHandler = 0x3300u;
    X86Rig             rig(true, kPentiumMmx);
    Program            p(rig);
    rig.LoadDword(0x0Bu * 4u, kHandler);
    rig.LoadBytes(kHandler, {0x89u, 0xD9u, 0xCFu});
    const uint32_t end =
        p.Enter({0xBBu, 0x01u, 0x00u, 0x68u, 0x02u, 0x02u, 0x9Du, 0xFAu, 0xBBu, 0x02u, 0x00u});
    rig.RaiseInterrupt(0x0Bu);
    rig.RunUntil(end, "POPF sets IF, then CLI");
    X86RigExpect("INTR after POPF", "acknowledges", rig.Acknowledges(), 1u);
    X86RigExpect("INTR after POPF", "CX seen by the handler", Reg(rig, cerfengine::kX86Ecx) & 0xFFFFu, 1u);
    X86RigExpect("INTR after POPF", "BX", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 2u);
    X86RigExpect("INTR after POPF", "IF", rig.State().eflags & cerfengine::kX86EflagsIf, 0u);
}

void TimeStampCounter() {
    X86Rig  rig(true, kPentiumMmx);
    Program p(rig);
    p.Run({0x0Fu, 0x31u, 0x89u, 0xC3u, 0x0Fu, 0x31u}, "RDTSC");
    X86RigExpect("RDTSC", "first sample", Reg(rig, cerfengine::kX86Ebx) & 0xFFFFu, 6u);
    X86RigExpect("RDTSC", "second sample", Reg(rig, cerfengine::kX86Eax), 13u);
    X86RigExpect("RDTSC", "EDX", Reg(rig, cerfengine::kX86Edx), 0u);
}

void TimeStampCounterMsr() {
    const std::vector<uint8_t> preset = {0x66u, 0xB9u, 0x10u, 0x00u, 0x00u, 0x00u, 0x66u, 0xBAu, 0x01u, 0x00u,
                                         0x00u, 0x00u, 0x66u, 0xB8u, 0x00u, 0x01u, 0x00u, 0x00u, 0x0Fu, 0x30u};
    X86Rig                     rig(true, kPentiumMmx);
    Program                    p(rig);
    std::vector<uint8_t>       then_rdtsc = preset;
    then_rdtsc.insert(then_rdtsc.end(), {0x0Fu, 0x31u});
    p.Run(then_rdtsc, "WRMSR TSC then RDTSC");
    X86RigExpect("WRMSR TSC then RDTSC", "EAX", Reg(rig, cerfengine::kX86Eax), 0x106u);
    X86RigExpect("WRMSR TSC then RDTSC", "EDX", Reg(rig, cerfengine::kX86Edx), 1u);
    std::vector<uint8_t> then_rdmsr = preset;
    then_rdmsr.insert(then_rdmsr.end(), {0x0Fu, 0x32u});
    p.Run(then_rdmsr, "WRMSR TSC then RDMSR TSC");
    X86RigExpect("WRMSR TSC then RDMSR TSC", "EAX", Reg(rig, cerfengine::kX86Eax), 0x116u);
    X86RigExpect("WRMSR TSC then RDMSR TSC", "EDX", Reg(rig, cerfengine::kX86Edx), 1u);
}

}

int main() {
    CpuidLeaves();
    TestRegisters();
    MultiplyAndNegate();
    PopFlags();
    CompareStrings();
    SystemManagementMode();
    SmiDeliveryHalt();
    ExternalInterruptAfterSti();
    ExternalInterruptAfterStiJumpToSelf();
    ExternalInterruptAfterStiReturn();
    ExternalInterruptAfterPopf();
    TimeStampCounter();
    TimeStampCounterMsr();
    std::printf("x86 system instructions passed\n");
    return 0;
}

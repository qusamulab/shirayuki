#include "Process/Disasm.hpp"
#include "Access/Memory.hpp"
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>

namespace Shirayuki {
namespace Disasm {

// --- ARM64 encoding constants (Item #3) ---
// Each pair is (mask, match) — an instruction I encodes as (I & mask) == match.
// Layout follows the ARM Architecture Reference Manual.
namespace arm64 {
static constexpr uint32_t kNopOpcode = 0xD503201Fu;

// RET Xn   (encoded as BR variant; low 5 bits = Rn, upper bits fixed)
static constexpr uint32_t kRetMask = 0xFFFFFC1Fu;
static constexpr uint32_t kRetMatch = 0xD65F0000u;

// Unconditional branch immediate: B (op-code bits 31..26 == 000101)
static constexpr uint32_t kBranchImmMask = 0xFC000000u;
static constexpr uint32_t kBUncondMatch = 0x14000000u;
static constexpr uint32_t kBlMatch = 0x94000000u;
static constexpr unsigned kBranchImmBits = 26;

// B.cond: bits 31..24 == 01010100, bit 4 == 0
static constexpr uint32_t kBCondMask = 0xFF000010u;
static constexpr uint32_t kBCondMatch = 0x54000000u;
static constexpr unsigned kBCondImmBits = 19;

// MOVZ: bits 30..23 == 10100101, bit 31 = sf
static constexpr uint32_t kMovzMask = 0x7F800000u;
static constexpr uint32_t kMovzMatch = 0x52800000u;

// STP/LDP (signed offset, 32/64-bit register)
static constexpr uint32_t kLdstPairMask = 0x7FC00000u;
static constexpr uint32_t kStpMatch = 0x29000000u;
static constexpr uint32_t kLdpMatch = 0x29400000u;
static constexpr unsigned kLdstPairImmBits = 7;

static constexpr uint32_t kReg5Mask = 0x1Fu;
} // namespace arm64

namespace {

struct Decoded {
    std::string mnemonic;
    std::string operands;
};

// The `bits`-wide signed field of `op` starting at bit `shift`.
int64_t signedField(uint32_t op, unsigned shift, unsigned bits) {
    const uint32_t raw = (op >> shift) & ((1u << bits) - 1);
    const uint32_t signBit = 1u << (bits - 1);
    return static_cast<int64_t>(raw ^ signBit) - static_cast<int64_t>(signBit);
}

std::string hexAddress(uintptr_t address) {
    std::ostringstream ss;
    ss << "0x" << std::hex << address;
    return ss.str();
}

std::string registerName(uint32_t op, unsigned shift, bool is64Bit) {
    return (is64Bit ? "x" : "w") + std::to_string((op >> shift) & arm64::kReg5Mask);
}

Decoded decodeARM64(uint32_t op, uintptr_t pc) {
    using namespace arm64;

    // Bit 31 (sf) selects 64-bit registers in every encoding below that has it.
    const bool is64Bit = op >> 31;

    if (op == kNopOpcode)
        return {"nop", ""};

    if ((op & kRetMask) == kRetMatch) {
        const std::string rn = registerName(op, 5, true);
        return {"ret", rn == "x30" ? "" : rn};
    }

    // Branch immediates count instructions, not bytes.
    const uint32_t branch = op & kBranchImmMask;
    if (branch == kBUncondMatch || branch == kBlMatch) {
        return {branch == kBlMatch ? "bl" : "b",
                hexAddress(pc + signedField(op, 0, kBranchImmBits) * 4)};
    }

    if ((op & kBCondMask) == kBCondMatch) {
        static const char *conds[] = {"eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc",
                                      "hi", "ls", "ge", "lt", "gt", "le", "al", "nv"};
        return {std::string("b.") + conds[op & 0xF],
                hexAddress(pc + signedField(op, 5, kBCondImmBits) * 4)};
    }

    if ((op & kMovzMask) == kMovzMatch) {
        const unsigned halfword = (op >> 21) & 0x3;
        const uint64_t value = static_cast<uint64_t>((op >> 5) & 0xFFFF) << (halfword * 16);
        return {"mov", registerName(op, 0, is64Bit) + ", #" + std::to_string(value)};
    }

    const uint32_t pair = op & kLdstPairMask;
    if (pair == kStpMatch || pair == kLdpMatch) {
        const int64_t offset = signedField(op, 15, kLdstPairImmBits) * (is64Bit ? 8 : 4);
        std::string operands = registerName(op, 0, is64Bit) + ", " + registerName(op, 10, is64Bit) +
                               ", [" + registerName(op, 5, true);
        if (offset)
            operands += ", #" + std::to_string(offset);
        return {pair == kLdpMatch ? "ldp" : "stp", operands + "]"};
    }

    std::ostringstream ss;
    ss << "0x" << std::hex << std::setfill('0') << std::setw(8) << op;
    return {".word", ss.str()};
}

} // namespace

std::vector<Instruction> disassemble(uintptr_t address, size_t count) {
    std::vector<Instruction> insns;
    insns.reserve(count);

    for (size_t i = 0; i < count; i++) {
        const uintptr_t pc = address + i * sizeof(uint32_t);
        uint32_t opcode = 0;
        if (Memory::readValue(pc, opcode) != Status::Success)
            break;

        Decoded decoded = decodeARM64(opcode, pc);
        insns.push_back({pc, opcode, std::move(decoded.mnemonic), std::move(decoded.operands)});
    }

    return insns;
}

std::string formatInstruction(const Instruction &insn) {
    std::ostringstream ss;
    ss << std::hex << std::setfill('0') << std::setw(12) << insn.address << "  ";
    ss << std::setw(8) << insn.opcode << "  ";
    ss << insn.mnemonic;
    if (!insn.operands.empty())
        ss << " " << insn.operands;
    return ss.str();
}

} // namespace Disasm
} // namespace Shirayuki

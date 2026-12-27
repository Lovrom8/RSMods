#include "Framework/TrampolinePolicy.hpp"

#include <cstdint>
#include <limits>

using namespace Framework::Trampoline;

namespace {
	Instruction Plain(size_t offset, size_t length, unsigned char opcode = 0x8B, long extra = 0) {
		Instruction instruction{};
		instruction.offset = offset;
		instruction.length = length;
		instruction.opcode = opcode;
		instruction.extra = extra;
		return instruction;
	}

	Instruction Relative(size_t offset, size_t length, unsigned char opcode, long extra = 0) {
		Instruction instruction = Plain(offset, length, opcode, extra);
		instruction.hasTarget = true;
		return instruction;
	}
}

TEST(TrampolinePolicy, SpanAndInstructionBounds) {
	// Span length: at least a JMP rel32, at most the snapshot size.
	EXPECT_TRUE(!SpanLengthAllowed(4));
	EXPECT_TRUE(SpanLengthAllowed(5) && SpanLengthAllowed(kMaxSpan));
	EXPECT_TRUE(!SpanLengthAllowed(kMaxSpan + 1));

	// Boundary: an instruction that runs past the requested length is refused.
	EXPECT_TRUE(InstructionFits(0, 5, 5));
	EXPECT_TRUE(InstructionFits(4, 1, 5));
	EXPECT_TRUE(!InstructionFits(4, 2, 5));
	EXPECT_TRUE(!InstructionFits(6, 1, 5));
	EXPECT_TRUE(!InstructionFits(0, 0, 5));
}

TEST(TrampolinePolicy, Classify) {
	// Instructions with no relative operand are copied.
	EXPECT_TRUE(Classify(Plain(0, 1, 0x55)) == Verdict::Copy);
	EXPECT_TRUE(Classify(Plain(1, 2, 0x8B)) == Verdict::Copy);
	Instruction indirect = Relative(3, 6, 0xFF);
	indirect.dynamicTarget = true;
	EXPECT_TRUE(Classify(indirect) == Verdict::Copy);

	// An E8/E9 rel32 is relocated wherever it starts.
	EXPECT_TRUE(Classify(Relative(0, 5, 0xE8)) == Verdict::Relocate);
	EXPECT_TRUE(Classify(Relative(0, 5, 0xE9)) == Verdict::Relocate);
	EXPECT_TRUE(Classify(Relative(3, 5, 0xE8)) == Verdict::Relocate);
	EXPECT_TRUE(Classify(Relative(4, 5, 0xE9)) == Verdict::Relocate);
	EXPECT_TRUE(Classify(Relative(3, 5, 0xE8, 1)) == Verdict::Refuse);
	// Short jump and Jcc, which the decoder would widen, and Jcc rel32.
	EXPECT_TRUE(Classify(Relative(0, 2, 0xEB, 3)) == Verdict::Refuse);
	EXPECT_TRUE(Classify(Relative(0, 2, 0x74, 4)) == Verdict::Refuse);
	EXPECT_TRUE(Classify(Relative(0, 6, 0x0F)) == Verdict::Refuse);
	// Operand-size prefixed call (rel16).
	EXPECT_TRUE(Classify(Relative(0, 4, 0x66)) == Verdict::Refuse);
	// Any growth of a copied instruction.
	EXPECT_TRUE(Classify(Plain(0, 3, 0x8B, 1)) == Verdict::Refuse);
	indirect.extra = 2;
	EXPECT_TRUE(Classify(indirect) == Verdict::Refuse);
	EXPECT_TRUE(Classify(Plain(0, 0)) == Verdict::Refuse);
	EXPECT_TRUE(Classify(Plain(0, 16)) == Verdict::Refuse);
}

TEST(TrampolinePolicy, RelativeTargets) {
	const std::uintptr_t source = 0x1000;
	EXPECT_TRUE(RelativeTargetAllowed(0xE8, 0x2000, source, 5));
	EXPECT_TRUE(RelativeTargetAllowed(0xE8, 0x0F00, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xE8, source, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xE8, source + 3, source, 5));
	// call $+5; pop reg
	EXPECT_TRUE(!RelativeTargetAllowed(0xE8, source + 5, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xE8, source + 7, source, 7));
	EXPECT_TRUE(RelativeTargetAllowed(0xE8, source + 6, source, 5));
	EXPECT_TRUE(RelativeTargetAllowed(0xE9, source + 5, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xE9, source + 4, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xEB, 0x2000, source, 5));
	EXPECT_TRUE(!RelativeTargetAllowed(0xE8, 0, (std::numeric_limits<std::uintptr_t>::max)() - 2, 5));
}

TEST(TrampolinePolicy, OutputBounds) {
	EXPECT_TRUE(OutputFits(10, 8, 23, 5));
	EXPECT_TRUE(!OutputFits(10, 9, 23, 5));
	EXPECT_TRUE(!OutputFits(24, 0, 23, 0));
}

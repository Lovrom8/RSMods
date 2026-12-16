// How rsmods.detection moves note detection's reference: the cents the hooked builder is given, which stamp belongs
// to which player, and what each player's stamp should read.

#include "Framework/DetectionReference.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

using Framework::DetectionReference;
using Framework::PlausibleReference;
using Framework::ReferenceHzOf;

namespace {
	bool Near(std::optional<float> value, float expected) {
		return value && std::fabs(*value - expected) < 0.01f;
	}

	constexpr std::uintptr_t kPlayerOne = 0x1000;
	constexpr std::uintptr_t kPlayerTwo = 0x2000;
	constexpr std::uintptr_t kOther = 0x3000;
}

TEST(DetectionReference, BuildsWithTheShift) {
	DetectionReference detection;
	EXPECT_TRUE(detection.OnBuilt(kPlayerOne, -50) == -50) << "with no shift the game builds what it was given";

	detection.SetShift(0, -200);
	detection.SetShift(1, 100);
	EXPECT_TRUE(detection.OnBuilt(kOther, 0) == -200) << "an unknown object takes player 1's shift";

	detection.Identify(kPlayerOne);
	detection.OnBuilt(kPlayerOne, 0);
	detection.OnBuilt(kPlayerTwo, 0);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(detection.OnBuilt(kPlayerTwo, -1200) == -1100) << "player 2's object takes player 2's shift";
	EXPECT_TRUE(detection.Shift(2) == 0) << "an unknown player's shift is 0";
}

TEST(DetectionReference, SortsStampsIntoPlayers) {
	DetectionReference detection;
	detection.OnBuilt(kPlayerOne, 100);
	detection.Identify(0);
	EXPECT_TRUE(!detection.AuthoredHz(0)) << "stamps wait while player 1 is unknown";

	detection.Identify(kPlayerOne);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), ReferenceHzOf(100))) << "player 1's stamp is its authored reference";

	detection.OnBuilt(kPlayerTwo, -100);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(detection.PlayerTwo() == kPlayerTwo) << "another object after player 1's is player 2's";
	EXPECT_TRUE(Near(detection.AuthoredHz(1), ReferenceHzOf(-100))) << "with its own authored reference";

	detection.Identify(kPlayerTwo);
	EXPECT_TRUE(detection.PlayerTwo() == 0) << "an object reused for player 1 is no longer player 2's";
}

TEST(DetectionReference, HoldsAStampBeforePlayerOne) {
	DetectionReference detection;
	detection.OnBuilt(kPlayerTwo, -100);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), ReferenceHzOf(-100))) << "a stamp before player 1's counts as player 1's";
	EXPECT_TRUE(detection.PlayerTwo() == 0) << "and isn't player 2's yet";

	detection.OnBuilt(kPlayerOne, 0);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), 440.0f)) << "player 1's stamp then takes over";
	EXPECT_TRUE(detection.PlayerTwo() == kPlayerTwo
		&& Near(detection.AuthoredHz(1), ReferenceHzOf(-100))) << "and the held stamp becomes player 2's";
}

TEST(DetectionReference, KeepsTheNewestStamps) {
	DetectionReference detection;
	for (int i = 0; i < 20; ++i)
		detection.OnBuilt(kPlayerOne, i);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), ReferenceHzOf(19))) << "only the newest stamps are read, the last winning";
}

TEST(DetectionReference, TargetsTheShiftedReference) {
	DetectionReference detection;
	EXPECT_TRUE(!detection.TargetHz(0)) << "no target before the authored reference is known";

	detection.AdoptStamp(0, 432.0f);
	detection.AdoptStamp(0, 500.0f);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), 432.0f)) << "an adopted stamp is the authored reference, once";
	EXPECT_TRUE(Near(detection.TargetHz(0), 432.0f)) << "with no shift the target is the authored reference";

	detection.SetShift(0, -1200);
	EXPECT_TRUE(Near(detection.TargetHz(0), 216.0f)) << "a shift moves the target";

	detection.OnBuilt(kPlayerOne, 0);
	detection.Identify(kPlayerOne);
	EXPECT_TRUE(Near(detection.AuthoredHz(0), 440.0f)) << "a recorded stamp replaces an adopted one";
}

TEST(DetectionReference, JudgesPlausibleReferences) {
	EXPECT_TRUE(Near(ReferenceHzOf(0), 440.0f)) << "concert pitch is 440 Hz";
	EXPECT_TRUE(PlausibleReference(220.0f)) << "a bass octave down is plausible";
	EXPECT_TRUE(!PlausibleReference(0.0f)) << "zero isn't";
	EXPECT_TRUE(!PlausibleReference(std::numeric_limits<float>::quiet_NaN())) << "NaN isn't";
}

// Fades of the whole picture: which are let through, and that each starts once.
#include "Framework/ScreenFades.hpp"

using namespace Framework;

namespace {
	class FakeScreen final : public GameScreen {
	public:
		std::vector<ScreenFade> started;
		void Start(const ScreenFade& fade) override { started.push_back(fade); }
	};

	constexpr ScreenFades::Clock::time_point kStart{ std::chrono::hours(1) };
	constexpr ScreenFade kGrey{ ScreenEffect::Saturation, { 0 }, 1, 2, 1 };
	constexpr ScreenFade kRed{ ScreenEffect::Color, { 1, 0, 0 }, 1, 2, 1 };
}

TEST(ScreenFades, StartsEachOnce) {
	ScreenFades fades;
	FakeScreen game;
	fades.Apply(game);
	EXPECT_TRUE(game.started.empty());

	ASSERT_TRUE(fades.Request(kRed, kStart));
	fades.Apply(game);
	fades.Apply(game);
	ASSERT_EQ(game.started.size(), 1u);
	EXPECT_EQ(game.started.front().effect, ScreenEffect::Color);
	EXPECT_EQ(game.started.front().amount, kRed.amount);
}

TEST(ScreenFades, RefusesASecondUntilTheFirstIsOver) {
	ScreenFades fades;
	ASSERT_TRUE(fades.Request(kGrey, kStart));
	EXPECT_FALSE(fades.Request(kGrey, kStart + std::chrono::seconds(4)));
	EXPECT_TRUE(fades.Request(kRed, kStart + std::chrono::seconds(1))) << "another effect is free";
	EXPECT_TRUE(fades.Request(kGrey, kStart + std::chrono::seconds(5)));
}

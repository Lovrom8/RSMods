#include "AudioOutputPolicy.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

using TestHelpers::FakeIni;

namespace {
	testing
::AssertionResult UsesAsioOutput(const FakeIni& ini, bool expected) {
		const bool actual = AudioOutputPolicy::UsesAsioOutput(ini);
		if (actual == expected)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "UsesAsioOutput returned " << (actual ? "true" : "false");
	}

	testing::AssertionResult NeedsWrite(int exclusive, int ultraLow, bool expectedExclusive, bool expectedUltraLow) {
		const auto decision = AudioOutputPolicy::NeedsAudioModeWrite(exclusive, ultraLow);
		const bool pass = decision.exclusiveMode == expectedExclusive && decision.ultraLowLatencyMode == expectedUltraLow;
		if (pass)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "exclusive " << decision.exclusiveMode
			<< ", ultra low latency " << decision.ultraLowLatencyMode;
	}
}

TEST(AudioOutputPolicy, UsesAsioOutput) {
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableAsio", "1" }, { "Config|EnableWasapiOutputs", "0" },
			{ "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true))
		<< "enabled ASIO output owns the output";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true))
		<< "an output driver alone owns the output";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableAsio", "1" }, { "Asio.Output|Driver", " \t" } } }, false))
		<< "a blank output driver leaves the fix on";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableAsio", "1" }, { "Asio.Input.0|Driver", "Focusrite USB ASIO" },
			{ "Asio.Output|Driver", "" } } }, false))
		<< "input-only ASIO leaves the fix on";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableAsio", "0" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, false))
		<< "disabled ASIO leaves the fix on";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Asio.Output|Driver", "Focusrite USB ASIO" }, { "Asio.Output|EnableAsioOutput", "0" } } }, true))
		<< "RS_ASIO does not read EnableAsioOutput, so it is ignored";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableWasapiOutputs", "1" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, false))
		<< "WASAPI output wins when enabled";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableWasapiOutputs", "-1" }, { "Asio.Output|Driver", "Focusrite USB ASIO" } } }, true))
		<< "the WASAPI prompt value does not override the ASIO output";
	EXPECT_TRUE(UsesAsioOutput(
		{ { { "Config|EnableAsio", "1" }, { "Config|EnableWasapiOutputs", "0" } } }, false))
		<< "no output section leaves the fix on";
}

TEST(AudioOutputPolicy, NeedsAudioModeWrite) {
	EXPECT_TRUE(NeedsWrite(-1, -1, true, true)) << "missing audio mode keys need writing";
	EXPECT_TRUE(NeedsWrite(1, 1, false, false)) << "audio mode keys already one need no writing";
	EXPECT_TRUE(NeedsWrite(1, 0, false, true)) << "only the non-one audio mode key needs writing";
}

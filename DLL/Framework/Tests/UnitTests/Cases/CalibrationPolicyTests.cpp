#include "CalibrationPolicy.hpp"
#include "NoiseGatePolicy.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>

using namespace CalibrationPolicy;

namespace {
	testing::AssertionResult Near(float actual, float expected) {
		const float tolerance = (std::max)(0.000001f, std::fabs(expected) * 0.000001f);
		if (std::isfinite(actual) && std::fabs(actual - expected) <= tolerance)
			return testing::AssertionSuccess();

		char text[96]{};
		std::snprintf(text, sizeof(text), "expected %.3f, got %.3f", expected, actual);
		return testing::AssertionFailure() << text;
	}
}

TEST(CalibrationPolicy, CaptureMode) {
	EXPECT_TRUE(ClassifyCaptureMode(false, true, true, true, true, true, true) == CaptureMode::Unknown)
		<< "an unavailable game endpoint remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, true, true, true, true, true, true) == CaptureMode::Asio)
		<< "an opened input is ASIO only when the module, config, and matching section are enabled";
	EXPECT_TRUE(ClassifyCaptureMode(true, false, false, false, false, false, false) == CaptureMode::Wasapi)
		<< "a normal endpoint without RS_ASIO is WASAPI";
	EXPECT_TRUE(ClassifyCaptureMode(true, true, true, false, true, true, true) == CaptureMode::Unknown)
		<< "an ASIO name without the module remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, false, false, true, false, false, false) == CaptureMode::Unknown)
		<< "an unreadable RS_ASIO configuration remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, true, true, true, true, false, true) == CaptureMode::Unknown)
		<< "an ASIO name with disabled ASIO remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, true, true, true, true, true, false) == CaptureMode::Unknown)
		<< "an ASIO name with a disabled section remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, false, true, true, true, true, true) == CaptureMode::Unknown)
		<< "an unrecognized ASIO-like name remains unknown";
	EXPECT_TRUE(ClassifyCaptureMode(true, false, false, true, true, true, true) == CaptureMode::Wasapi)
		<< "a normal endpoint with RS_ASIO present is WASAPI";
	std::array<std::uint32_t, 10> modes{ 1, 0, 5, 5, 5, 5, 5, 5, 5, 5 };
	EXPECT_TRUE(SelectedInputId(0, modes) == 1) << "selected mode resolves to its unique index";
	EXPECT_TRUE(SelectedInputId(2, modes) == -1 && SelectedInputId(5, modes) == -1)
		<< "absent and sentinel modes remain unknown";
	modes[2] = 0;
	EXPECT_TRUE(SelectedInputId(0, modes) == -1) << "duplicate modes remain unknown";
}

TEST(CalibrationPolicy, InputLabels) {
	using InputLabelPolicy::RegistryEntry;
	std::array<std::uint32_t, InputLabelPolicy::kInputCount> inputModes{};
	inputModes.fill(5);
	std::array<RegistryEntry, InputLabelPolicy::kInputCount> inputs{};
	inputs[4] = { 4, "Player 1 cable", true };
	inputModes[4] = InputLabelPolicy::kPlayerOneMode;
	const auto playerOne = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(playerOne.playerOne.available && playerOne.playerOne.id == 4
		&& playerOne.playerOne.name == "Player 1 cable" && !playerOne.playerTwo.available)
		<< "a unique active player 1 input is selected without requiring player 2";

	inputs[2] = { 2, "Player 2 cable", true };
	inputModes[2] = InputLabelPolicy::kPlayerTwoMode;
	const auto bothPlayers = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(bothPlayers.playerOne.id == 4 && bothPlayers.playerTwo.id == 2)
		<< "both player inputs use their table modes";

	inputs[0] = { 0, "Microphone", true };
	inputModes[0] = 1;
	const auto withMicrophone = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(withMicrophone.playerOne.id == 4 && withMicrophone.playerTwo.id == 2)
		<< "a microphone entry does not take either guitar row";

	inputs[4] = { 4, "Player 1 cable", false };
	const auto inactivePlayerOne = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(!inactivePlayerOne.playerOne.available)
		<< "an inactive registry entry is not labelled";
	inputs[4] = { 4, "Player 1 cable", true };
	inputs[5] = { 4, "Duplicate player 1 cable", true };
	const auto duplicateInput = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(!duplicateInput.playerOne.available)
		<< "duplicate active registry ids remain unknown";

	inputs[5] = {};
	inputModes[5] = InputLabelPolicy::kPlayerOneMode;
	const auto duplicateMode = InputLabelPolicy::SelectPlayerInputs(inputModes, inputs);
	EXPECT_TRUE(!duplicateMode.playerOne.available)
		<< "duplicate player modes remain unknown";

	std::array<RegistryEntry, InputLabelPolicy::kInputCount> reorderedInputs{};
	std::array<std::uint32_t, InputLabelPolicy::kInputCount> reorderedModes{};
	reorderedModes.fill(5);
	reorderedInputs[0] = { 0, "Microphone", true };
	reorderedModes[0] = 1;
	reorderedInputs[4] = { 4, "Player 1 cable", true };
	reorderedModes[4] = InputLabelPolicy::kPlayerOneMode;
	const auto control = InputLabelPolicy::SelectPlayerInputs(reorderedModes, reorderedInputs);
	EXPECT_TRUE(control.playerOne.id == 4)
		<< "the first active entry control cannot substitute the microphone for player 1";

	const InputLabelPolicy::PlayerInput asio{ 1, "{ASIO IN 0}", true };
	const InputLabelPolicy::PlayerInput wasapi{ 2, "Real Tone Cable", true };
	EXPECT_TRUE(InputLabelPolicy::Label(asio, true, "Studio Driver") == "Studio Driver  ASIO")
		<< "an ASIO registry entry uses its configured driver name";
	EXPECT_TRUE((InputLabelPolicy::Label(asio, true, {}) == "ASIO input"))
		<< "an ASIO entry without a configured name uses the fallback label";
	EXPECT_TRUE(InputLabelPolicy::Label(asio, false, "Studio Driver").empty())
		<< "an ASIO-looking entry without RS_ASIO loaded stays unlabeled";
	EXPECT_TRUE((InputLabelPolicy::Label(wasapi, true, {}) == "Real Tone Cable  WASAPI"))
		<< "a Windows endpoint keeps its friendly name and WASAPI label";
}

TEST(CalibrationPolicy, ResultVolumeAndManualGain) {
	EXPECT_TRUE(ResultVolumeFor(CaptureMode::Unknown, true) == ResultVolume::Interface)
		<< "unknown manual input does not display the placeholder unity gain";
	EXPECT_TRUE(ResultVolumeFor(CaptureMode::Unknown, false) == ResultVolume::Unavailable)
		<< "unknown automatic input does not claim a known volume";
	EXPECT_TRUE(ResultVolumeFor(CaptureMode::Wasapi, true) == ResultVolume::Interface)
		<< "manual WASAPI input does not display the placeholder unity gain";
	EXPECT_TRUE(ResultVolumeFor(CaptureMode::Wasapi, false) == ResultVolume::GameGain)
		<< "automatic WASAPI input can display the game gain";
	EXPECT_TRUE(ResultVolumeFor(CaptureMode::Asio, false) == ResultVolume::Interface)
		<< "ASIO input volume is set on the interface";
	EXPECT_TRUE(!ManualGain(CaptureMode::Wasapi)) << "the game steers WASAPI input gain";
	EXPECT_TRUE(ManualGain(CaptureMode::Asio)) << "ASIO input gain is set on the interface";
	EXPECT_TRUE(ManualGain(CaptureMode::Unknown)) << "unknown input gain is manual";
	EXPECT_TRUE(HoldsDetectorPeak(CaptureMode::Unknown) && HoldsDetectorPeak(CaptureMode::Wasapi)
		&& HoldsDetectorPeak(CaptureMode::Asio)) << "every input holds the 50 ms detector peak";
}

TEST(CalibrationPolicy, FixedTrim) {
	EXPECT_TRUE(Near(FixedTrimDb(-18.3f), -4.2f)) << "accepted loud level produces attenuation";
	EXPECT_TRUE(Near(FixedTrimDb(-26.0f), 3.5f)) << "a quiet accepted level gets makeup gain";
	EXPECT_TRUE(Near(FixedTrimDb(-40.0f), 6.0f)) << "makeup gain is bounded at plus six";
	EXPECT_TRUE(Near(FixedTrimDb(0.0f), -12.0f)) << "trim is bounded at minus twelve";
	EXPECT_TRUE(Near(FixedTrimDb(std::numeric_limits<float>::quiet_NaN()), 0.0f)) << "invalid level cannot add gain";
	{
		float trim = 99.0f;
		EXPECT_TRUE(!CleanPassTrim(-3.0f, 0.5f, true, trim) && trim == 99.0f)
			<< "a pass that clipped stores no trim";
		EXPECT_TRUE(CleanPassTrim(-3.0f, 0.9f, false, trim) && trim == -3.0f)
			<< "a clean pass keeps an attenuating trim";
		EXPECT_TRUE(CleanPassTrim(4.0f, 0.25f, false, trim) && trim == 4.0f)
			<< "makeup gain is kept when the loudest sample stays below the clip level";
		EXPECT_TRUE(CleanPassTrim(6.0f, 0.7079f, false, trim) && std::fabs(trim - 2.7f) < 0.01f)
			<< "makeup gain keeps a 0.3 dB headroom reserve";
		EXPECT_TRUE(CleanPassTrim(6.0f, 0.97f, false, trim) && trim == 0.0f)
			<< "a near-full-scale peak keeps trim storage available without makeup gain";
		EXPECT_TRUE(CleanPassTrim(6.0f, 0.0f, false, trim) && trim == 6.0f)
			<< "an unknown peak leaves the makeup gain to the trim range";
		EXPECT_TRUE(!CleanPassTrim(std::numeric_limits<float>::quiet_NaN(), 0.5f, false, trim))
			<< "an invalid trim is not stored";
	}
}

TEST(CalibrationPolicy, RangeAndHeadroom) {
	EXPECT_TRUE(Near(HeadroomDb(0.5f), 6.0206f)) << "headroom is the distance from the loudest sample to 0 dBFS";
	EXPECT_TRUE(Near(HeadroomDb(1.0f), 0.0f)) << "a full-scale sample has no headroom";
	EXPECT_TRUE(HeadroomDb(1.1f) < 0.0f) << "samples over full scale have negative headroom";
	EXPECT_TRUE(!std::isfinite(HeadroomDb(0.0f))) << "no peak means no headroom figure";
	// Accepted -18 dBFS, floor -80 (threshold -75.5), hysteresis 2: the gate closes at -75.5.
	EXPECT_TRUE(Near(NoiseGatePolicy::RangeDb(-18.0f, -80.0f), 57.5f))
		<< "range runs from the accepted level down to the gate close level";
	char text[64]{};
	FormatRangeHeadroom(text, sizeof(text), 59.5f, 6.02f);
	EXPECT_TRUE(std::string_view(text) == "Range  59.5 dB | Headroom   6.0 dB") << "range and headroom share one readout";
	FormatRangeHeadroom(text, sizeof(text), std::numeric_limits<float>::quiet_NaN(), 3.0f);
	EXPECT_TRUE(std::string_view(text) == "Range    -- dB | Headroom   3.0 dB") << "an unknown range reads --";
}

TEST(CalibrationPolicy, TrimGainAndAcceptedLevel) {
	EXPECT_TRUE(Near(TrimGain(0.0f), 1.0f)) << "zero trim is unity";
	EXPECT_TRUE(Near(20.0f * std::log10(TrimGain(-4.2f)), -4.2f)) << "trim is a plain amplitude in decibels";
	EXPECT_TRUE(Near(20.0f * std::log10(TrimGain(9.0f)), 6.0f)) << "the tap gain is bounded at plus six";
	EXPECT_TRUE(Near(TrimGain(std::numeric_limits<float>::quiet_NaN()), 1.0f)) << "an invalid trim is unity";
	HoldProgress accepted{};
	accepted.detectorPeakReady = true;
	accepted.detectorPeakDb = -20.0f;
	EXPECT_TRUE(Near(AcceptedLevel(-35.0f, accepted, true), -20.0f))
		<< "manual ASIO results use the detector peak accepted by the hold";
	EXPECT_TRUE(Near(AcceptedLevel(-35.0f, accepted, false), -35.0f))
		<< "other results use the current detector level";
	accepted.detectorPeakReady = false;
	EXPECT_TRUE(Near(AcceptedLevel(-35.0f, accepted, true), -35.0f))
		<< "an unavailable held peak does not replace the current level";
	accepted.detectorPeakReady = true;
	const float acceptedInputLevel = AcceptedLevel(-35.0f, accepted, true) + kDetectorToInputRmsDb;
	EXPECT_TRUE(Near(acceptedInputLevel - (-70.0f), 54.3f))
		<< "display and SNR use the same held-peak input level";
}

TEST(CalibrationPolicy, SustainComparison) {
	EXPECT_TRUE((SustainComparison(0x12345678u) == std::array<unsigned char, 6>{ 0xD8, 0x1D, 0x78, 0x56, 0x34, 0x12 }))
		<< "sustain comparison uses a float and the complete DLL operand";
	EXPECT_TRUE(SustainComparison(0x12345678u) != SustainComparison(0x12345679u))
		<< "sustain comparison preserves byte-exact operand addresses";
}

TEST(CalibrationPolicy, OffsetAndFloorNotifications) {
	std::atomic<int> requestedOffset{ 2 };
	AcceptOffsetNotification(requestedOffset, 1, 1);
	EXPECT_TRUE(requestedOffset.load() == 2) << "an older notification preserves a newer offset edit";
	AcceptOffsetNotification(requestedOffset, 2, -4);
	EXPECT_TRUE(requestedOffset.load() == -4) << "an external setting is accepted when no offset edit is pending";
	std::atomic<std::uint32_t> pendingFloorPlayers{};
	MarkFloorApplyPending(pendingFloorPlayers, 0);
	MarkFloorApplyPending(pendingFloorPlayers, 1);
	EXPECT_TRUE(TakeFloorApplyPending(pendingFloorPlayers, 1)
		&& !TakeFloorApplyPending(pendingFloorPlayers, 1)
		&& TakeFloorApplyPending(pendingFloorPlayers, 0)
		&& !TakeFloorApplyPending(pendingFloorPlayers, 0))
		<< "each player's floor update is consumed independently";
	MarkFloorApplyPending(pendingFloorPlayers, 2);
	EXPECT_TRUE(!TakeFloorApplyPending(pendingFloorPlayers, 2) && pendingFloorPlayers.load() == 0)
		<< "an invalid player cannot queue a floor update";
}

TEST(CalibrationPolicy, NoiseGateRegression) {
	for (unsigned hyst = 0; hyst <= 12; ++hyst) {
		for (unsigned gap : { 0u, 10u, 30u, 50u }) {
			const NoiseGatePolicy::Parameters parameters{ hyst, 0, gap, -18.0f };
			for (float saved : { -110.0f, -82.7f, -60.0f }) {
				const float noise = NoiseGatePolicy::ThresholdDb(saved);
				EXPECT_TRUE(Near(NoiseGatePolicy::CloseThresholdDb(saved), noise))
					<< "regression: HYST never lowers the close threshold";
				EXPECT_TRUE(Near(NoiseGatePolicy::ThresholdDb(NoiseGatePolicy::OpenFloor(saved)), noise))
					<< "regression: the open RTPC stays at the noise-derived threshold";
				NoiseGatePolicy::State state{ true };
				if (NoiseGatePolicy::Active(parameters))
					EXPECT_TRUE(NoiseGatePolicy::Update(state, noise - 0.1f, saved, parameters, 1) && !state.open)
						<< "regression: noise below the close point closes for every HYST and GAP";
			}
		}
		const NoiseGatePolicy::Parameters parameters{ hyst, 0, 0 };
		EXPECT_TRUE(Near(NoiseGatePolicy::OpenThresholdDb(-82.7f, parameters),
			NoiseGatePolicy::ThresholdDb(-82.7f) + static_cast<float>(hyst)))
			<< "regression: HYST raises the opening point";
	}
	EXPECT_TRUE(Near(FloorFromReadings(-85.7f, 2.7f, -82.8f, 0), -81.8f))
		<< "regression: tester steady hiss gets P99 plus one dB";
}

TEST(CalibrationPolicy, NoiseGateStateMachine) {
	NoiseGatePolicy::State gate{};
	NoiseGatePolicy::Parameters gateParameters{};
	EXPECT_TRUE(gateParameters.hysteresisDb == 2 && gateParameters.holdMs == 100)
		<< "the gate defaults to 2 dB hysteresis and 100 ms hold";
	const NoiseGatePolicy::Parameters selectedInstrument{ 4, 250, 25, -18.0f };
	const auto playerOneParameters = NoiseGatePolicy::ForPlayer(0, selectedInstrument);
	const auto playerTwoParameters = NoiseGatePolicy::ForPlayer(1, selectedInstrument);
	EXPECT_TRUE(playerOneParameters.hysteresisDb == 4 && playerOneParameters.holdMs == 250
		&& NoiseGatePolicy::SignalRelative(playerOneParameters))
		<< "the selected instrument's gate settings remain on player 1";
	EXPECT_TRUE(!NoiseGatePolicy::Active(playerTwoParameters)
		&& !NoiseGatePolicy::SignalRelative(playerTwoParameters)
		&& !std::isfinite(playerTwoParameters.acceptedDb))
		<< "player 2 does not inherit player 1's selected instrument gate";
	// The cases below walk the state machine with a 3 dB hysteresis.
	gateParameters.hysteresisDb = 3;
	const float floor = -80.0f;
	const float threshold = NoiseGatePolicy::ThresholdDb(floor);
	EXPECT_TRUE(Near(threshold, -75.5f)) << "saved floor maps to raw input dBFS";
	EXPECT_TRUE(Near(NoiseGatePolicy::ThresholdDb(NoiseGatePolicy::OpenFloor(floor)),
		threshold)) << "the open RTPC keeps the noise-derived close point";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 0.1f, floor, gateParameters, 0)) << "below threshold stays closed";
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold + 3, floor, gateParameters, 1) && gate.open) << "opens at crossing";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold, floor, gateParameters, 2) && gate.open) << "the noise threshold keeps sustain open";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 10)) << "below close threshold starts hold";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 109) && gate.open) << "holds until deadline";
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 110) && !gate.open) << "closes after hold";
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold + 3, floor, gateParameters, 131)) << "closed gate rearms";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 140)) << "short dip begins hold";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold, floor, gateParameters, 200)) << "spike above close threshold resets hold";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 210)) << "next dip starts a fresh hold";
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 309) && gate.open) << "short dips keep gate open";
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 310)) << "fresh hold expires";
	gateParameters.hysteresisDb = 0;
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold + 1, floor, gateParameters, 340) && !gate.open) << "zero hysteresis leaves native gate unchanged";
	gate.open = true;
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold + 1, floor, gateParameters, 341) && !gate.open) << "disable restores normal threshold";
	gateParameters = {};
	gate = { true, true, (std::numeric_limits<unsigned>::max)() - 50 };
	EXPECT_TRUE(!NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 48)) << "hold survives clock wrap";
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold - 5, floor, gateParameters, 49)) << "wrapped hold expires";
}

TEST(CalibrationPolicy, NoiseGateSignalRelative) {
	const float floor = -80.0f;
	const float threshold = NoiseGatePolicy::ThresholdDb(floor);

	// Signal-relative opening: accepted -18 dBFS, gap 30 dB, hysteresis 2 dB, noise threshold -75.5.
	NoiseGatePolicy::Parameters relative{};
	relative.gapDb = 30;
	relative.acceptedDb = -18.0f;
	NoiseGatePolicy::State signal{};
	EXPECT_TRUE(Near(NoiseGatePolicy::OpenThresholdDb(floor, relative), -48.0f))
		<< "a closed gate waits at the accepted level minus the gap";
	EXPECT_TRUE(Near(NoiseGatePolicy::ThresholdDb(NoiseGatePolicy::LiveFloor(signal, floor, relative)), -48.0f))
		<< "the closed floor RTPC puts the game's threshold there";
	EXPECT_TRUE(!NoiseGatePolicy::Update(signal, -50.0f, floor, relative, 0) && !signal.open)
		<< "a soft note under the open threshold stays gated";
	EXPECT_TRUE(NoiseGatePolicy::Update(signal, -47.0f, floor, relative, 1) && signal.open)
		<< "a note over the open threshold opens the gate";
	EXPECT_TRUE(Near(NoiseGatePolicy::ThresholdDb(NoiseGatePolicy::LiveFloor(signal, floor, relative)), -75.5f))
		<< "an open gate keeps the noise threshold";
	EXPECT_TRUE(!NoiseGatePolicy::Update(signal, -75.0f, floor, relative, 2) && signal.open)
		<< "the tail keeps ringing down to the close level";
	EXPECT_TRUE(!NoiseGatePolicy::Update(signal, -78.0f, floor, relative, 3) && signal.open)
		<< "under the close level the hold starts";
	EXPECT_TRUE(NoiseGatePolicy::Update(signal, -78.0f, floor, relative, 103) && !signal.open)
		<< "after the hold the gate closes";
	EXPECT_TRUE(Near(NoiseGatePolicy::ThresholdDb(NoiseGatePolicy::LiveFloor(signal, floor, relative)), -48.0f))
		<< "a closed gate returns to the high open threshold";
	relative.acceptedDb = -100.0f;
	EXPECT_TRUE(Near(NoiseGatePolicy::OpenThresholdDb(floor, relative), -73.5f))
		<< "the gate never opens below the noise-derived threshold";
	EXPECT_TRUE(NoiseGatePolicy::ClosedFloor(floor, relative) > floor)
		<< "hysteresis raises the closed RTPC above the saved floor";
	relative.acceptedDb = -18.0f;
	relative.gapDb = 0;
	EXPECT_TRUE(NoiseGatePolicy::ClosedFloor(floor, relative) > floor
		&& NoiseGatePolicy::OpenThresholdDb(floor, relative) == threshold + 2)
		<< "gap off still raises opening by hysteresis";
	relative.acceptedDb = std::numeric_limits<float>::quiet_NaN();
	relative.gapDb = 30;
	EXPECT_TRUE(NoiseGatePolicy::ClosedFloor(floor, relative) > floor)
		<< "an unknown accepted level still raises opening by hysteresis";
	NoiseGatePolicy::Parameters gapOnly{};
	gapOnly.hysteresisDb = 0;
	gapOnly.gapDb = 30;
	gapOnly.acceptedDb = -18.0f;
	NoiseGatePolicy::State gapState{};
	EXPECT_TRUE(NoiseGatePolicy::Active(gapOnly) && NoiseGatePolicy::Update(gapState, -40.0f, floor, gapOnly, 0))
		<< "the gap works with the hysteresis off";
	EXPECT_TRUE(NoiseGatePolicy::LiveFloor(gapState, floor, gapOnly) == floor)
		<< "with no hysteresis an open gate uses the saved floor";
	EXPECT_TRUE(NoiseGatePolicy::StepGap(30, 1) == 35 && NoiseGatePolicy::StepGap(10, -1) == 0
		&& NoiseGatePolicy::StepGap(0, 1) == 10 && NoiseGatePolicy::StepGap(50, 1) == 50
		&& NoiseGatePolicy::StepGap(0, -1) == 0 && NoiseGatePolicy::StepGap(0, 0) == 0) << "the gap steps 5 dB within 10 to 50, below 10 it is off";
}

TEST(CalibrationPolicy, NoiseGateZeroHold) {
	const float floor = -80.0f;
	const float threshold = NoiseGatePolicy::ThresholdDb(floor);
	NoiseGatePolicy::Parameters gateParameters{};
	NoiseGatePolicy::State gate{};

	gateParameters.holdMs = 0;
	gate = { true };
	EXPECT_TRUE(NoiseGatePolicy::Update(gate, threshold - 4, floor, gateParameters, 500) && !gate.open)
		<< "zero hold closes immediately";
}

TEST(CalibrationPolicy, Notice) {
	Notice pulse{};
	EXPECT_TRUE(!UpdateNotice(pulse, false, 100)) << "an absent warning stays hidden";
	EXPECT_TRUE(UpdateNotice(pulse, true, 200)) << "a warning appears on its first frame";
	EXPECT_TRUE(UpdateNotice(pulse, false, 1399)) << "a one-frame warning remains for 1.2 seconds";
	EXPECT_TRUE(!UpdateNotice(pulse, false, 1400)) << "an expired warning clears when its condition is gone";
	EXPECT_TRUE(UpdateNotice(pulse, true, 1500)) << "a later warning starts a new display interval";
	EXPECT_TRUE(UpdateNotice(pulse, true, 5000)) << "a lasting condition outlives the minimum interval";
	EXPECT_TRUE(UpdateNotice(pulse, false, 5001)) << "a long warning survives a one-frame gap in its condition";
	EXPECT_TRUE(UpdateNotice(pulse, true, 5016) && UpdateNotice(pulse, false, 6215)) << "the interval restarts at the last frame the condition held";
	EXPECT_TRUE(!UpdateNotice(pulse, false, 6216)) << "the warning clears 1.2 seconds after its condition ended";
	Notice flapping{};
	bool noticeSteady = true;
	for (unsigned tick = 0; tick < 3000; tick += 16)
		noticeSteady = UpdateNotice(flapping, (tick / 16) % 3 != 1, tick) && noticeSteady;
	EXPECT_TRUE(noticeSteady) << "a condition that toggles every few frames never blinks the warning";

	Notice noisy{};
	Notice above{};
	EXPECT_TRUE(UpdateNotice(noisy, true, 100) && UpdateNotice(above, true, 500)) << "warnings have independent timers";
	EXPECT_TRUE(!UpdateNotice(noisy, false, 1300) && UpdateNotice(above, false, 1300))
		<< "one expired warning cannot shorten another warning";
	EXPECT_TRUE(!UpdateNotice(above, false, 1700)) << "the second warning expires at its own boundary";
	Notice wrapped{};
	EXPECT_TRUE(UpdateNotice(wrapped, true, (std::numeric_limits<unsigned>::max)() - 500)) << "warning starts near clock wrap";
	EXPECT_TRUE(UpdateNotice(wrapped, false, 698)) << "minimum interval survives clock wrap";
	EXPECT_TRUE(!UpdateNotice(wrapped, false, 699)) << "wrapped interval still expires";
}

TEST(CalibrationPolicy, NoiseDisplay) {
	SignalPeak noiseDisplay{};
	noiseDisplay = AdvanceSignalPeak(noiseDisplay, -60.0f, 0.1f, kNoiseDisplayFallDbPerSecond);
	EXPECT_TRUE(Near(noiseDisplay.db, -60.0f)) << "noise display catches a burst immediately";
	for (int frame = 0; frame < 10; ++frame)
		noiseDisplay = AdvanceSignalPeak(noiseDisplay, -96.0f, 0.1f, kNoiseDisplayFallDbPerSecond);
	EXPECT_TRUE(Near(noiseDisplay.db, -60.0f)) << "noise display holds a burst for a second";
	for (int frame = 0; frame < 10; ++frame)
		noiseDisplay = AdvanceSignalPeak(noiseDisplay, -96.0f, 0.1f, kNoiseDisplayFallDbPerSecond);
	EXPECT_TRUE(Near(noiseDisplay.db, -61.5f)) << "noise display falls only three dB per second after the hold";
	noiseDisplay = AdvanceSignalPeak(noiseDisplay, -55.0f, 0.1f, kNoiseDisplayFallDbPerSecond);
	EXPECT_TRUE(Near(noiseDisplay.db, -55.0f)) << "a new noise burst renews the peak";
}

TEST(CalibrationPolicy, OverlayOpacity) {
	EXPECT_TRUE(Near(OverlayOpacity(100, 100), 1.0f)) << "the first meter publication shows the guides";
	EXPECT_TRUE(Near(OverlayOpacity(100, 700), 0.0f)) << "a publication gap hides the guides";
	EXPECT_TRUE(Near(OverlayOpacity(100, 525), 0.5f)) << "the last publication retains the short fade";
	EXPECT_TRUE(Near(OverlayOpacity(0, 100), 0.0f)) << "an unvisited screen draws no guides";
}

TEST(CalibrationPolicy, GainStep) {
	EXPECT_TRUE(Near(GainStep(0.5f, -32.5f, 0.01f, true, false), 0.0025f))
		<< "gain moves toward the target in proportion to error and elapsed time";
	EXPECT_TRUE(Near(GainStep(0.5f, -12.5f, 0.01f, true, false), -0.0025f))
		<< "gain decreases when the measured level is too high";
	EXPECT_TRUE(Near(GainStep(0.5f, -32.5f, 0.02f, true, false), 0.005f))
		<< "doubling elapsed time doubles the step";
	EXPECT_TRUE(Near(GainStep(0.5f, -32.5f, 0.01f, false, false), 0.0f))
		<< "stale signal cannot move gain";
	EXPECT_TRUE(Near(GainStep(0.5f, -32.5f, 0.01f, true, true), 0.0f))
		<< "manual gain path does not move gain";
	EXPECT_TRUE(Near(GainStep(kMaximumGain, -32.5f, 0.01f, true, false), 0.0f))
		<< "gain cannot step beyond the upper clamp";
	EXPECT_TRUE(Near(GainStep(kMinimumGain, -12.5f, 0.01f, true, false), 0.0f))
		<< "gain cannot step beyond the lower clamp";
	EXPECT_TRUE(GainStep(kMinimumGain, -32.5f, 0.01f, true, false) > 0.0f)
		<< "minimum gain can move inward from the boundary";
	EXPECT_TRUE(GainStep(kMaximumGain, -12.5f, 0.01f, true, false) < 0.0f)
		<< "maximum gain can move inward from the boundary";
	EXPECT_TRUE(Near(FrameDelta(2.0f), kMaximumFrameDelta)) << "long frame stalls are bounded";
	EXPECT_TRUE(Near(FrameDelta(std::numeric_limits<float>::quiet_NaN()), 0.0f)) << "NaN time cannot advance";
}

TEST(CalibrationPolicy, LevelWindowAndBands) {
	EXPECT_TRUE(ClassifyLevel(-26.0f, 0.5f, true, true, false) == LevelStatus::Adjusting)
		<< "lower broad-window boundary still needs centering";
	EXPECT_TRUE(ClassifyLevel(-17.0f, 0.5f, true, true, false) == LevelStatus::Adjusting)
		<< "upper broad-window boundary still needs centering";
	EXPECT_TRUE(Near(MapLineLevelToBand(23.0f, -26.0f, 71.0f, 85.0f), 71.0f))
		<< "the lower accepted level maps to the stock target band's lower edge";
	EXPECT_TRUE(Near(MapLineLevelToBand(23.0f, -21.5f, 71.0f, 85.0f), 78.0f))
		<< "the window midpoint maps to the stock target band's center";
	EXPECT_TRUE(Near(MapLineLevelToBand(23.0f, -17.0f, 90.0f, 100.0f), 100.0f))
		<< "the upper accepted level maps to the second stock target band's upper edge";
	EXPECT_TRUE(Near(MapLineLevelToBand(23.0f, -30.0f, 71.0f, 85.0f), 71.0f))
		<< "line mapping stays inside the stock band at its low clamp";
	EXPECT_TRUE(Near(MapLineLevelToBand(23.0f, -22.5f, 85.0f, 71.0f), 23.0f))
		<< "invalid stock bounds leave the stock value untouched";
	EXPECT_TRUE(Near(ClampMeterLineToBand(5.0f, 0.0f, 10.0f), 5.0f))
		<< "an already in-band mute line keeps its stock value";
	EXPECT_TRUE(Near(ClampMeterLineToBand(12.0f, 0.0f, 10.0f), 10.0f))
		<< "a quiet mute line outside the stock band clamps to its edge";
}

TEST(CalibrationPolicy, ClassifyLevel) {
	EXPECT_TRUE(ClassifyLevel(-30.0f, 0.5f, false, true, false) == LevelStatus::TooQuiet)
		<< "quiet level requests more signal";
	EXPECT_TRUE(ClassifyLevel(-30.0f, 1.0f, false, true, false) == LevelStatus::TurnUp)
		<< "quiet input at maximum gain asks for analogue gain";
	EXPECT_TRUE(ClassifyLevel(-10.0f, 0.01f, false, true, false) == LevelStatus::TurnDown)
		<< "loud input at minimum gain asks to turn down";
	EXPECT_TRUE(ClassifyLevel(-30.0f, 0.5f, true, true, false) == LevelStatus::TooQuiet)
		<< "manual gain path keeps the measured quiet warning";
	EXPECT_TRUE(ClassifyLevel(-30.0f, 0.5f, false, false, false) == LevelStatus::SignalNeeded)
		<< "missing fresh signal does not report a measured level";
	EXPECT_TRUE(ClassifyLevel(0.0f, 0.5f, true, true, false) == LevelStatus::TooLoud)
		<< "a full-scale detector level without a clipped sample is above target";
	EXPECT_TRUE(ClassifyLevel(-1.0f, 0.5f, true, true, true) == LevelStatus::Clipping)
		<< "only the full-scale sample counter reports clipping";
	EXPECT_TRUE(ClassifyLevel(-20.0f, 0.5f, true, false, true) == LevelStatus::Clipping)
		<< "a recorded full-scale sample remains visible without a fresh detector frame";
	EXPECT_TRUE(!IsMutePass(false, false) && IsMutePass(true, false) && !IsMutePass(true, true))
		<< "only the mute-only calibration flag state admits noise-floor samples";

	EXPECT_TRUE(ClassifyLevel(-16.9f, 0.5f, true, true, false) == LevelStatus::TooLoud)
		<< "just above the upper window edge is too loud";
	EXPECT_TRUE(ClassifyLevel(-26.1f, 0.5f, true, true, false) == LevelStatus::TooQuiet)
		<< "just below the lower window edge is too quiet";
	EXPECT_TRUE(ClassifyLevel(-17.0f, 0.5f, true, true, true) == LevelStatus::Clipping)
		<< "clipping is never in range even inside the window";
}

TEST(CalibrationPolicy, HoldWindow) {
	EXPECT_TRUE((AdvanceHold({}, -17.0f, 0.1f, true, false, false).counting
		&& AdvanceHold({}, -26.0f, 0.1f, true, false, false).counting))
		<< "both window edges count toward the hold";
	EXPECT_TRUE((AdvanceHold({}, -17.5f, 0.1f, true, false, false).counting))
		<< "a hot chord held at -17.5 dB counts toward the hold";
	EXPECT_TRUE((!AdvanceHold({}, -16.9f, 0.1f, true, false, false).counting
		&& !AdvanceHold({}, -26.1f, 0.1f, true, false, false).counting))
		<< "levels just outside the window edges do not count";
	EXPECT_TRUE((!AdvanceHold({}, -15.0f, 0.1f, true, true, false).counting))
		<< "clipping inside the window does not count";

	// Held detector levels from a tester run that never completed the second loud step.
	const float testerLevels[] = { -20.1f, -22.0f, -18.8f, -20.1f, -19.6f, -20.1f, -22.1f,
		-18.7f, -22.3f, -18.6f, -22.5f, -19.8f, -22.2f, -19.3f, -21.4f, -21.5f, -20.1f,
		-23.3f, -20.8f, -26.6f, -20.9f, -24.1f };
	for (const bool detectorPeak : { false, true }) {
		HoldProgress replay{};
		for (const float level : testerLevels)
			for (int frame = 0; frame < 5; ++frame)
				replay = AdvanceHold(replay, level, 0.05f, true, false, detectorPeak);
		EXPECT_TRUE(replay.accepted)
			<< "the tester detector levels at 0.25 seconds per value reach acceptance";
	}
}

TEST(CalibrationPolicy, HoldProgress) {
	HoldProgress firstHold{};
	for (int i = 0; i < 5; ++i)
		firstHold = AdvanceHold(firstHold, kTargetDb, 0.1f, true, false, false);
	EXPECT_TRUE(Near(firstHold.elapsedSeconds, 0.5f)) << "in-range time accumulates";
	EXPECT_TRUE(Near(firstHold.percent, 100.0f / 3.0f)) << "hold progress is normalized to 1.5 seconds";
	EXPECT_TRUE(!firstHold.accepted && firstHold.counting) << "partial in-range hold is still counting";
	HoldProgress completed = firstHold;
	for (int i = 0; i < 10; ++i)
		completed = AdvanceHold(completed, kTargetDb, 0.1f, true, false, false);
	EXPECT_TRUE(completed.accepted && completed.percent == 100.0f) << "full hold accepts at 1.5 seconds";
	EXPECT_TRUE(Near(AdvanceHold({ .elapsedSeconds = 1.0f }, kTargetDb - 1.1f, 0.1f, true, false, false).elapsedSeconds, 1.1f))
		<< "the recommended range counts toward the hold";
	EXPECT_TRUE(Near(AdvanceHold({ .elapsedSeconds = 1.0f }, kTargetDb, 0.1f, false, false, false).elapsedSeconds, 0.975f))
		<< "stale signal slowly loses progress";
	EXPECT_TRUE((!AdvanceHold({}, kTargetDb, 0.1f, false, false, false).counting))
		<< "a stale signal does not count toward the hold";
	EXPECT_TRUE(Near(AdvanceHold({ .elapsedSeconds = 1.0f }, -30.0f, 0.1f, true, false, false).elapsedSeconds, 0.975f))
		<< "quiet strum decay does not erase progress at once";
	EXPECT_TRUE(Near(StartingGain(0.62f), 0.62f)) << "a stored calibration is the starting gain";
	EXPECT_TRUE(Near(StartingGain(1.0f), kDefaultStartingGain)) << "a gain stored at the maximum clamp is not reused";
	EXPECT_TRUE(Near(StartingGain(0.0f), kDefaultStartingGain)) << "no stored gain starts at the game's boot default";
	EXPECT_TRUE(Near(StartingGain(std::nanf("")), kDefaultStartingGain)) << "an unreadable gain starts at the boot default";
}

TEST(CalibrationPolicy, HoldDetectorPeak) {
	HoldProgress quiet{};
	for (int i = 0; i < 30; ++i)
		quiet = AdvanceHold(quiet, -40.0f, 0.1f, true, false, true);
	EXPECT_TRUE(quiet.elapsedSeconds == 0.0f && !quiet.accepted)
		<< "quiet detector readings do not advance the short-window assessment";

	HoldProgress steady{};
	for (int i = 0; i < 15; ++i)
		steady = AdvanceHold(steady, kTargetDb, 0.1f, true, false, true);
	EXPECT_TRUE(steady.accepted && steady.percent == 100.0f)
		<< "steady target-level signal completes both peak-aware and ordinary holds";

	HoldProgress strummed{};
	for (int i = 0; i < 40; ++i) {
		strummed = AdvanceHold(strummed, kTargetDb, 0.02f, true, false, true);
		strummed = AdvanceHold(strummed, -34.0f, 0.02f, true, false, true);
	}
	EXPECT_TRUE(strummed.accepted && strummed.detectorPeakReady && strummed.detectorPeakDb == kTargetDb)
		<< "repeated target-level strums tolerate quiet gaps within the short peak window";
	EXPECT_TRUE(strummed.counting)
		<< "a held detector peak keeps the meter line eligible during quiet gaps";
	auto lapsed = AdvanceHold({}, kTargetDb, 0.02f, true, false, true);
	lapsed = AdvanceHold(lapsed, -34.0f, 0.06f, true, false, true);
	EXPECT_TRUE(lapsed.detectorPeakDb == -34.0f)
		<< "after a gap longer than the peak window the held peak follows the quieter level";

	const auto clipped = AdvanceHold(strummed, -1.0f, 0.1f, true, true, true);
	EXPECT_TRUE(clipped.elapsedSeconds == strummed.elapsedSeconds && !clipped.counting
		&& clipped.detectorPeakReady == strummed.detectorPeakReady && clipped.percent == strummed.percent)
		<< "clipping neither resets nor advances the hold";
	HoldProgress resumed{};
	resumed.elapsedSeconds = 0.5f;
	resumed = AdvanceHold(resumed, -1.0f, 0.1f, true, true, false);
	resumed = AdvanceHold(resumed, kTargetDb, 0.1f, true, false, false);
	EXPECT_TRUE(std::fabs(resumed.elapsedSeconds - 0.6f) < 0.0001f)
		<< "the hold resumes from where it was after a clip";
	HoldProgress nearDone{};
	nearDone.elapsedSeconds = 1.45f;
	for (int i = 0; i < 20; ++i)
		nearDone = AdvanceHold(nearDone, -1.0f, 0.1f, true, true, false);
	EXPECT_TRUE(nearDone.elapsedSeconds == 1.45f && !nearDone.accepted)
		<< "two seconds of clipping neither accepts nor drains a nearly complete hold";
}

TEST(CalibrationPolicy, MeterPeak) {
	// The game's rule: a meter sample is recorded only while the level is above 1.3 times the held peak.
	const auto meterRecords = [](float levelDb, float peakDb) { return levelDb > peakDb * 1.3f; };
	EXPECT_TRUE(!meterRecords(-20.0f, -10.0f))
		<< "a clip transient left in the meter peak stops the samples of steady playing";
	EXPECT_TRUE(meterRecords(-20.0f, MeterPeakAfterClip(-10.0f, -18.6f, true)))
		<< "while a clip is latched the meter peak returns to its clean value and samples resume";
	EXPECT_TRUE(MeterPeakAfterClip(-10.0f, -18.6f, false) == -10.0f)
		<< "without a clip the game's peak is left alone";
	EXPECT_TRUE(MeterPeakAfterClip(-20.0f, -18.6f, true) == -20.0f)
		<< "a peak below the clean value is left alone";
	EXPECT_TRUE(MeterPeakAfterClip(-10.0f, std::numeric_limits<float>::quiet_NaN(), true) == -10.0f)
		<< "no clean peak yet leaves the game's peak alone";

	EXPECT_TRUE(!meterRecords(-40.0f, -20.0f) && meterRecords(-40.0f, kMeterPeakIdleDb))
		<< "a play-normally step starting from the idle meter peak records samples a hotter loud step would stop";

	const auto stageReset = ResetHold();
	EXPECT_TRUE(stageReset.elapsedSeconds == 0.0f && !stageReset.detectorPeakReady
		&& !stageReset.accepted && stageReset.percent == 0.0f && stageReset.detectorPeakDb == -96.0f
		&& !AdvanceHold(stageReset, -34.0f, 0.1f, true, false, true).accepted)
		<< "a new playing stage starts without prior progress or a held peak";
}

TEST(CalibrationPolicy, MuteSettle) {
	EXPECT_TRUE(MuteLevelStoppedFalling(-88.0f, -88.0f)
		&& !MuteLevelStoppedFalling(-88.0f, -89.0f))
		<< "a level stops falling when it does not drop by more than 0.25 dB";
	EXPECT_TRUE(!MuteSettleComplete(200, kMuteFallStopMilliseconds - 1)
		&& MuteSettleComplete(200, kMuteFallStopMilliseconds)
		&& MuteSettleComplete(kMuteSettleMilliseconds, 0))
		<< "settling ends after one second or 250 ms without a falling level";

	MuteWindow ringingWindow{};
	EXPECT_TRUE(AdvanceMuteWindow(ringingWindow, -88.0f, 0) == MuteSampleResult::Settling
		&& AdvanceMuteWindow(ringingWindow, -88.0f, kMuteFallStopMilliseconds) == MuteSampleResult::Collecting)
		<< "a stable muted signal starts collecting after the fall-stop settle";
	EXPECT_TRUE(ringingWindow.sampleCount == 1 && !ringingWindow.ready)
		<< "one quiet sample cannot make a floor ready";
	ringingWindow.ready = true;
	EXPECT_TRUE(AdvanceMuteWindow(ringingWindow, -59.0f, 300) == MuteSampleResult::Restarted
		&& ringingWindow.sampleCount == 0 && !ringingWindow.collecting && !ringingWindow.ready)
		<< "ringing above -60 dBFS discards and restarts the candidate window";
}

TEST(CalibrationPolicy, MuteWindow) {
	MuteWindow noisyWindow{};
	AdvanceMuteWindow(noisyWindow, -92.0f, 0);
	AdvanceMuteWindow(noisyWindow, -92.0f, kMuteFallStopMilliseconds);
	std::array<float, 17> noisySamples{ -92.0f, -92.0f, -92.0f, -92.0f,
		-88.0f, -88.0f, -88.0f, -88.0f, -88.0f, -88.0f, -88.0f, -88.0f, -88.0f,
		-84.0f, -84.0f, -84.0f, -84.0f };
	MuteSampleResult noisyResult = MuteSampleResult::Collecting;
	for (std::size_t i = 1; i < noisySamples.size(); ++i) {
		const unsigned windowOffset = i == noisySamples.size() - 2
			? kMuteWindowMilliseconds - 8
			: i == noisySamples.size() - 1
				? kMuteWindowMilliseconds + 8
				: static_cast<unsigned>(i) * 150;
		const unsigned now = kMuteFallStopMilliseconds + windowOffset;
		noisyResult = AdvanceMuteWindow(noisyWindow, noisySamples[i], now);
	}
	EXPECT_TRUE(noisyResult == MuteSampleResult::Ready && noisyWindow.ready)
		<< "the first quiet sample crossing an irregular 3 second window is accepted";
	const auto noisyFloor = MeasureFloor(noisySamples, noisySamples.size());
	EXPECT_TRUE(Near(noisyFloor.medianDb, -88.0f)) << "noise median is measured across the full window";
	EXPECT_TRUE(Near(noisyFloor.p95Db, -84.0f)) << "noise P95 keeps the high side of a noisy window";
	EXPECT_TRUE(Near(noisyFloor.jitterDb, 4.0f)) << "jitter is P95 minus median";
	EXPECT_TRUE(Near(FloorWithOffset(noisyFloor.medianDb, 0, noisyFloor.jitterDb), -84.0f))
		<< "an accepted -88 plus or minus 4 dB window sets a floor at its P95";
}

TEST(CalibrationPolicy, MuteStep) {
	MuteWindow shortWindow{};
	AdvanceMuteWindow(shortWindow, -88.0f, 0);
	AdvanceMuteWindow(shortWindow, -88.0f, kMuteFallStopMilliseconds);
	for (std::size_t i = 1; i < kMuteMinimumSamples - 2; ++i)
		AdvanceMuteWindow(shortWindow, -88.0f, kMuteFallStopMilliseconds + static_cast<unsigned>(i) * 10);
	EXPECT_TRUE(AdvanceMuteWindow(shortWindow, -88.0f,
		kMuteFallStopMilliseconds + kMuteWindowMilliseconds + 8)
		== MuteSampleResult::Restarted)
		<< "a crossed window with too few readings restarts instead of finishing";
	EXPECT_TRUE(kMuteWindowMilliseconds == 3000 && kMuteSettleMilliseconds + kMuteWindowMilliseconds
		< kMuteStepTimeoutMilliseconds)
		<< "the three second measuring window fits inside the eight second step cap";
	EXPECT_TRUE(!MuteStepMayFinish(false, 0) && MuteStepMayFinish(true, 1000))
		<< "the mute step ends when its full measurement window is ready";
	EXPECT_TRUE(MuteStepMayFinish(false, kMuteStepTimeoutMilliseconds)
		&& !MuteStepMayFinish(false, kMuteStepTimeoutMilliseconds - 1))
		<< "an unmeasurable mute step still ends at the eight second cap";
	EXPECT_TRUE(MuteStepPercent(false, false, 0, 0) == 0.0f
		&& MuteStepPercent(true, false, kMuteWindowMilliseconds / 2, 1000) < 100.0f
		&& MuteStepPercent(true, true, kMuteWindowMilliseconds, 2000) == 100.0f
		&& MuteStepPercent(false, false, 0, kMuteStepTimeoutMilliseconds) == 100.0f)
		<< "the mute bar remains below 100 until the window or timeout completes";
	EXPECT_TRUE(kMuteCeilingDb == -60.0f)
		<< "only ringing above the -60 dBFS guard is rejected";
	EXPECT_TRUE(ClampFloorOffset(-100) == -12 && ClampFloorOffset(100) == 12)
		<< "floor offset stays within the player range";
	EXPECT_TRUE(Near(FloorWithOffset(-113.0f, 0, 3.0f), -110.0f))
		<< "the floor is P95 plus offset";
	EXPECT_TRUE(Near(FloorWithOffset(-113.0f, -3, 3.0f), -110.0f))
		<< "a negative offset cannot loosen the floor below median plus 3 dB";
	EXPECT_TRUE(Near(FloorWithOffset(-88.0f, -12, 4.0f), -85.0f))
		<< "the offset floor is limited to median plus 3 dB";
}

TEST(CalibrationPolicy, FloorFromReadings) {
	// Jitter 5.8 dB: median -89.3, P95 -83.5, P99 -80.0.
	{
		FloorRule rule = FloorRule::Steady;
		EXPECT_TRUE(Near(FloorFromReadings(-89.3f, 5.8f, -80.0f, 0, &rule), -81.5f))
			<< "jumpy noise caps the P99 floor at P95 plus 2 dB";
		EXPECT_TRUE(rule == FloorRule::JumpyP99) << "jumpy noise reports the P99 rule";
		EXPECT_TRUE(Near(FloorFromReadings(-89.3f, 5.8f, -82.5f, 0), -82.5f))
			<< "a P99 reading under the cap is saved as it is";
		EXPECT_TRUE(Near(FloorFromReadings(-89.3f, 5.8f, -80.0f, 2, &rule), -79.5f))
			<< "the offset still shifts a capped P99 floor";
		EXPECT_TRUE(Near(FloorFromReadings(-89.3f, 5.8f, -80.0f, -3), -84.5f))
			<< "a negative offset still shifts a capped P99 floor";
		// Sparse spikes must not lift the jumpy floor beyond P95 + 2 dB.
		EXPECT_TRUE(Near(FloorFromReadings(-92.0f, 7.0f, -77.0f, 0), -83.0f))
			<< "isolated spikes no longer lift a jumpy floor eight decibels";
		EXPECT_TRUE(Near(FloorFromReadings(-88.0f, 3.0f, -82.0f, 0, &rule), -81.0f))
			<< "jitter of exactly 3 dB is still steady noise";
		EXPECT_TRUE(rule == FloorRule::Steady) << "steady noise reports the P99 margin rule";
		EXPECT_TRUE(Near(FloorFromReadings(-88.0f, 2.0f, -82.0f, 0), -81.0f))
			<< "steady noise clears P99 by one dB";
		EXPECT_TRUE(Near(FloorFromReadings(-88.0f, 2.0f, -82.0f, 4), -77.0f))
			<< "steady noise applies the offset after its margin";
		EXPECT_TRUE(Near(FloorFromReadings(-88.0f, 2.5f, -90.0f, 0), -84.5f))
			<< "steady noise never uses P99 below P95";
	}
	const std::array<float, 4> evenSamples{ -100.0f, -96.0f, -92.0f, -88.0f };
	EXPECT_TRUE(Near(MeasureFloor(evenSamples, evenSamples.size()).medianDb, -94.0f))
		<< "even sample counts average the two middle values";
	EXPECT_TRUE(Near(MeasureFloor(evenSamples, evenSamples.size()).p99Db, -88.0f))
		<< "P99 uses the nearest-rank high reading";
	EXPECT_TRUE(Near(MeasureFloor(evenSamples, evenSamples.size()).p95Db, -88.0f))
		<< "P95 uses the nearest-rank high reading";
}

TEST(CalibrationPolicy, Integration) {
	// Integration: a step from -60 to -20 dB reaches 63% of the way after one window.
	float level = -60.0f;
	for (int i = 0; i < 35; ++i)
		level = IntegrateLevel(level, -20.0f, 0.01f);
	EXPECT_TRUE(std::fabs((level - -60.0f) / 40.0f - 0.632f) < 0.01f)
		<< "integration reaches 63 percent of a step after 350 ms";
	for (int i = 0; i < 35; ++i)
		level = IntegrateLevel(level, -20.0f, 0.01f);
	EXPECT_TRUE(level > -60.0f + 40.0f * 0.85f && level < -20.0f)
		<< "integration is still short of the step after 700 ms";
	float single = IntegrateLevel(-60.0f, -20.0f, 0.016f);
	EXPECT_TRUE(single < -57.0f) << "one frame moves the integrated level only a little";
	EXPECT_TRUE(Near(IntegrateLevel(std::numeric_limits<float>::quiet_NaN(), -30.0f, 0.016f), -30.0f))
		<< "an unset integrator starts from the input";
	EXPECT_TRUE(Near(IntegrateLevel(-30.0f, -30.0f, 0.016f), -30.0f)) << "a steady input stays put";
}

TEST(CalibrationPolicy, SignalPeak) {
	// Signal peak: jump up, hold 1.5 s, then fall 10 dB per second.
	SignalPeak peak{};
	peak = AdvanceSignalPeak(peak, -20.0f, 0.016f);
	EXPECT_TRUE(Near(peak.db, -20.0f)) << "the peak follows a rising level at once";
	for (int i = 0; i < 90; ++i)
		peak = AdvanceSignalPeak(peak, -40.0f, 0.016f);
	EXPECT_TRUE(Near(peak.db, -20.0f)) << "the peak holds through 1.44 s of lower input";
	for (int i = 0; i < 10; ++i)
		peak = AdvanceSignalPeak(peak, -40.0f, 0.016f);
	EXPECT_TRUE(peak.db < -20.0f && peak.db > -21.5f) << "the peak starts falling after 1.5 s";
	for (int i = 0; i < 62; ++i)
		peak = AdvanceSignalPeak(peak, -90.0f, 0.016f);
	EXPECT_TRUE(std::fabs(peak.db - -30.92f) < 0.2f) << "the peak falls about 10 dB per second";
	peak = AdvanceSignalPeak(peak, -5.0f, 0.016f);
	EXPECT_TRUE(Near(peak.db, -5.0f)) << "a new higher level takes the peak back up and restarts the hold";
	EXPECT_TRUE(Near(peak.holdRemainingSeconds, kSignalPeakHoldSeconds)) << "a new peak restarts the hold";
	SignalPeak low{ -50.0f, 0.0f };
	low = AdvanceSignalPeak(low, -45.0f, 0.016f);
	EXPECT_TRUE(Near(low.db, -45.0f)) << "the peak never sits below the integrated level";
	SignalPeak faller{ -30.0f, 0.0f };
	faller = AdvanceSignalPeak(faller, -90.0f, 1.0f);
	EXPECT_TRUE(faller.db <= -30.0f && faller.db >= -41.0f) << "a long frame is clamped when the peak falls";
}

TEST(CalibrationPolicy, NoisePeak) {
	// Noise peak: quiet readings only, held while a note rings.
	NoisePeak noise{};
	for (int i = 0; i < 200; ++i)
		noise = AdvanceNoisePeak(noise, -70.0f + static_cast<float>(i % 5), 0.05f);
	EXPECT_TRUE(noise.ready) << "enough quiet readings produce a noise peak";
	EXPECT_TRUE(Near(noise.topDb, -66.0f)) << "the noise peak is the top of the quiet readings";
	const float before = noise.topDb;
	const std::size_t samples = noise.count;
	for (int i = 0; i < 200; ++i)
		noise = AdvanceNoisePeak(noise, -20.0f, 0.05f);
	EXPECT_TRUE(Near(noise.topDb, before)) << "a ringing note leaves the noise peak alone";
	EXPECT_TRUE(noise.count == samples) << "a ringing note adds no samples";
	EXPECT_TRUE(IsNoteRinging(noise, -20.0f)) << "a level far above the noise is a ringing note";
	EXPECT_TRUE(!IsNoteRinging(noise, -66.0f)) << "a level at the noise top is quiet";
	for (int i = 0; i < 200; ++i)
		noise = AdvanceNoisePeak(noise, -75.0f, 0.05f);
	EXPECT_TRUE(Near(noise.topDb, -75.0f)) << "the noise peak follows later quieter readings";
	NoisePeak fresh{};
	for (int i = 0; i < 200; ++i)
		fresh = AdvanceNoisePeak(fresh, -20.0f, 0.05f);
	EXPECT_TRUE(!fresh.ready && fresh.count == 0) << "loud readings alone never form a noise peak";
	for (int i = 0; i < 5; ++i)
		fresh = AdvanceNoisePeak(fresh, -70.0f, 0.05f);
	EXPECT_TRUE(!fresh.ready) << "a handful of quiet readings is not enough yet";
}

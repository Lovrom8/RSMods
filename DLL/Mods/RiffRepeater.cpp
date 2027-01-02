#include "../stdafx.h"
#include "../SitePatchGroup.hpp"
#include "../SongSession.hpp"
#include "../VersioningStruct.h"
#include "RiffRepeater.hpp"
#include "ScoreAttackSpeedPolicy.hpp"

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;

	using RiffInstruction = std::array<std::uint8_t, 6>;
	// The mod registry calls both patch actions from MainThread.
	PatchedSiteGroup riffPatch("RIFF REPEATER");
	ScoreAttackSpeedPolicy::RunLatch speedIntegrityRun;

	bool TryGetTimeStretch(float& timeStretch) {
		RTPCValue_type type = RTPCValue_GameObject;
		const AKRESULT result = Wwise::SoundEngine::Query::GetRTPCValue("Time_Stretch", 0x1234, &timeStretch, &type);
		const bool available = result == AK_Success || result == AK_PartialSuccess;
		return available && std::isfinite(timeStretch) && timeStretch > 0.f;
	}

	void ObserveSpeed(ScoreAttackSpeedPolicy::RunLatch& run) {
		// Time_Stretch keeps its last value after the effect is removed, so on its own it can be from an earlier song.
		float currentTimeStretch = 0.f;
		const bool stretchedByMod = RiffRepeater::currentlyEnabled_Above100 && TryGetTimeStretch(currentTimeStretch);
		run.ObserveTimeStretch(stretchedByMod, currentTimeStretch);

		for (const unsigned playerIndex : { 0u, 1u }) {
			const auto speed = SongSession::GetRiffRepeaterSpeed(playerIndex);
			run.ObserveTimeStretch(speed.has_value(), speed.value_or(100.f));
		}
	}

	SiteDescriptor<6> RiffSite(const RiffInstruction& replacement) {
		return MakeSite("linear-speed instruction", Offsets::ptr_timeStretchCalculations.GetValue(), VersionedPattern<6>{
			ExactPattern(MakeBytes(0xDD, 0x05, 0xB8, 0x43, 0x22, 0x01)),
			ExpandLnpPattern<6>("DD 05 @E25C50")
		}, replacement);
	}
}

const float Divisor = 10000.f;
const float Max = 400.f;

/// <summary>
/// Gets the Time_Stretch RTPC.
/// </summary>
/// <param name="realSpeed"> - Should we return the real song speed? 400% = 4x</param>
/// <returns>Song Speed</returns>
float RiffRepeater::GetSpeed(bool realSpeed) {
	float currentTimeStretch = 0.f;
	if (!TryGetTimeStretch(currentTimeStretch) || !ScoreAttackSpeedPolicy::IsModifiedTimeStretch(currentTimeStretch))
		return 100.f;

	return realSpeed ? ConvertSpeed(currentTimeStretch) : currentTimeStretch;
}

/// <summary>
/// Sets the Time_Stretch RTPC to the new speed.
/// </summary>
/// <param name="newSpeed"> - New Song Speed to set Time_Stretch to.</param>
/// <param name="isRealSpeed"> - Are we using a real song speed? 400% = 4x</param>
void RiffRepeater::SetSpeed(float newSpeed, bool isRealSpeed) {
	if (isRealSpeed)
		newSpeed = ConvertSpeed(std::clamp(newSpeed, MinRealSpeed, MaxRealSpeed));

	// Set Time_Stretch to newSpeed.
	const AKRESULT gameObjectResult = Wwise::SoundEngine::SetRTPCValue(
		"Time_Stretch", newSpeed, 0x1234, 0, AkCurveInterpolation_Linear);
	Wwise::SoundEngine::SetRTPCValue("Time_Stretch", newSpeed, AK_INVALID_GAME_OBJECT, 0, AkCurveInterpolation_Linear);
	const bool applied = gameObjectResult == AK_Success || gameObjectResult == AK_PartialSuccess;
	speedIntegrityRun.ObserveTimeStretch(applied, newSpeed);

	// Update realSongSpeed with the current speed.
	realSongSpeed = ConvertSpeed(newSpeed);
}

void RiffRepeater::BeginSpeedIntegrityRun() {
	speedIntegrityRun.BeginRun(false);
	ObserveSpeedIntegritySpeed();
}

void RiffRepeater::EndSpeedIntegrityRun() {
	speedIntegrityRun.EndRun();
}

void RiffRepeater::ResetSpeedIntegrityRun() {
	speedIntegrityRun.Reset();
}

// Starts a clean run if the song is at normal speed now. Otherwise the current run keeps its result.
bool RiffRepeater::TryRestartSpeedIntegrityRun() {
	ScoreAttackSpeedPolicy::RunLatch restartedRun;
	restartedRun.BeginRun(false);
	ObserveSpeed(restartedRun);
	if (restartedRun.IsModified())
		return false;

	speedIntegrityRun.BeginRun(false);
	return true;
}

void RiffRepeater::ObserveSpeedIntegritySpeed() {
	ObserveSpeed(speedIntegrityRun);
}

bool RiffRepeater::IsSpeedIntegrityRunActive() {
	return speedIntegrityRun.IsActive();
}

bool RiffRepeater::HasSpeedIntegritySpeedChange() {
	return speedIntegrityRun.IsModified();
}

/// <summary>
/// Converts Real Speed and Wwise RTPC back and forth
/// </summary>
/// <param name="speed"> - Speed you want to convert</param>
/// <returns>Converted Speed</returns>
float RiffRepeater::ConvertSpeed(float speed) {
	return 10000 / speed;
}

/// <summary>
/// Turns on the Actor-Mixer TimeStretch effect in slot 2.
/// Only touches Wwise when the effect isn't already attached to this song, since every SetActorMixerEffect call rebuilds the effect on the playing voice.
/// </summary>
void RiffRepeater::EnableTimeStretch() {
	if (currentlyEnabled_Above100 && timeStretchSongID == currentSongID)
		return;

	Wwise::SoundEngine::SetActorMixerEffect(currentSongID, 2, AK_ID_Default_Time_Stretch);
	timeStretchSongID = currentSongID;
	currentlyEnabled_Above100 = true;
}

/// <summary>
/// Turns off the Actor-Mixer TimeStretch effect in slot 2, without changing the song speed.
/// </summary>
void RiffRepeater::RemoveTimeStretch() {
	if (!currentlyEnabled_Above100)
		return;

	Wwise::SoundEngine::SetActorMixerEffect(timeStretchSongID, 2, AK_INVALID_UNIQUE_ID);
	currentlyEnabled_Above100 = false;
}

/// <summary>
/// Turns off the Actor-Mixer TimeStretch effect in slot 2, and resets the song speed to 100%.
/// </summary>
void RiffRepeater::DisableTimeStretch() {
	RemoveTimeStretch();
	SetSpeed(100); // Reset TimeStretch to default.
}

/// <summary>
/// Match the time stretch behavior in Riff Repeater.
/// The Time Stretch effect is only in the chain while the song isn't playing at 100%.
/// Even at 100% the effect still runs the audio through its phase vocoder, which colours the sound.
/// </summary>
void RiffRepeater::SyncTimeStretch() {
	float currentTimeStretch = 0.f;
	if (!TryGetTimeStretch(currentTimeStretch))
		return;

	if (ScoreAttackSpeedPolicy::IsModifiedTimeStretch(currentTimeStretch))
		EnableTimeStretch();
	else
		RemoveTimeStretch();
}

/// <summary>
/// Gets the Actor-Mixer ID of the Play_{SongKey} so we can modify the Time_Stretch effect of it.
/// </summary>
/// <param name="songKey"> - SongKey for the current playing song.</param>
/// <returns>QueryAudioObjectIDs == AK_SUCCESS</returns>
bool RiffRepeater::LogSongID(const std::string& songKey, AKRESULT& result) {
	result = AK_IDNotFound;
	if (songKey.empty()) return false;

	std::string playEvent = std::string("Play_") + songKey;
	AkUInt32 totalObjects = 0;

	// Gets total number of objects so we know how much memory we need to allocate.
	AKRESULT resCount = Wwise::SoundEngine::Query::QueryAudioObjectIDs(playEvent.c_str(), &totalObjects, nullptr);
	result = resCount;
	if (resCount != AK_Success && resCount != AK_PartialSuccess) {
		loggedCurrentSongID = false;
		return false;
	}
	if (totalObjects == 0) {
		loggedCurrentSongID = false;
		return false;
	}

	std::vector<AkObjectInfo> objects(totalObjects);
	AkUInt32 capacity = totalObjects;

	// Get the Actor-Mixer ID that we need to manipulate the Time_Stretch parameter.
	resCount = Wwise::SoundEngine::Query::QueryAudioObjectIDs(playEvent.c_str(), &capacity, objects.data());
	result = resCount;
	if (resCount != AK_Success && resCount != AK_PartialSuccess) {
		loggedCurrentSongID = false;
		return false;
	}
	if (capacity == 0) {
		loggedCurrentSongID = false;
		return false;
	}

	if (!objects.empty()) {
		// Save the Play_{SongKey} event and the Actor-Mixer ID to a map so we don't need to get it multiple times if the user leaves and comes back to the song.
		// These values are static, PER SONG, so we could even make a database file (and/or csv) with these IDs in it to have an even bigger cache of them.
		SongObjectIDs.try_emplace(playEvent, objects[0].objID);
		
		// The Actor-Mixer ID we need is at the very beginning of the memory block.
		currentSongID = objects[0].objID;
		loggedCurrentSongID = true;
	}

	return true;
}


/// <summary>
/// x86 ASM hook for making Riff Repeater speeds linear. 68% on the slider -> 68% song speed.
/// </summary>
void __declspec(naked) hook_timeStretchCalculations() {
	__asm {
		push EBP // Save EBP to stack

		fld Divisor // Store 10000 in ST(0).
		fdiv ST(0), ST(1) // ST(0) = 10000. ST(1) = Riff Repeater Speed. 10000 / Speed, result in ST(0).

		fld Max	// Store 400 in ST(0). ST(1) = 10000 / Speed
		fxch // Switch ST(1) and ST(0). ST(0) = 10000 / Speed. ST(1) = 400

		pop EBP // Restore EBP from stack


		push offset Offsets::ptr_timeStretchCalculationsJmpBck
		jmp MemUtil::JumpToVersioned
	}
}

/// <summary>
/// Enables the fixes that make Riff Repeater speeds linear. 68% on the slider -> 68% song speed.
/// </summary>
MemUtil::PatchResult RiffRepeater::EnableLinearSpeeds() {
	const auto address = Offsets::ptr_timeStretchCalculations.GetValue();
	RiffInstruction hookBytes{};
	if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&hook_timeStretchCalculations), hookBytes)) {
		SitePatch::LogUnavailable("RIFF REPEATER", "Linear-speed install", "linear-speed instruction");
		return MemUtil::PatchResult::Original;
	}
	const auto site = RiffSite(hookBytes);
	const auto result = riffPatch.Install("Linear-speed install", ReadSite, site);
	if (result == MemUtil::PatchResult::Installed)
		currentlyEnabled_LinearRR = true;
	return result;
}

/// <summary>
/// Reverts back to the default way to handle Riff Repeater speeds. 68% on the slider -> 50% song speed.
/// </summary>
MemUtil::PatchResult RiffRepeater::DisableLinearSpeeds() {
	const auto result = riffPatch.Restore("Linear-speed restore");
	if (result == MemUtil::PatchResult::Original) {
		currentlyEnabled_LinearRR = false;
	}
	return result;
}

void RiffRepeater::HandleSongChange(const std::string& songKey) {
	RemoveTimeStretch();
	currentSongID = 0;
	// All song-object state is owned by MainThread (RiffRepeaterMod::OnTick).
	if (auto it = SongObjectIDs.find("Play_" + songKey); it != SongObjectIDs.end()) {
		currentSongID = it->second;
		loggedCurrentSongID = true;
	}
	else { // We have not seen this event yet, so we need to log the internal ID for the song and cache it.
		loggedCurrentSongID = false;
	}
}

/// <summary>
/// If we have recently changed the Riff Repeater speed through the mod, then save the new value to a text file.
/// This is primarily for streamers who want to make a custom overlay with the song speed.
/// </summary>
void RiffRepeater::SaveSpeedToFileOnChange() {
	if (GameState::Menus::IsInModesWithAllowedFastRiffRepeater() && RiffRepeater::saveNewRRSpeedToFile) {
		auto rrText = std::ofstream("riff_repeater_speed.txt", std::ofstream::out);
		rrText << std::to_string((int)realSongSpeed) << std::endl;
		RiffRepeater::saveNewRRSpeedToFile = false;
	}
}

#include "../../stdafx.h"
#include "KillVolumeEffect.hpp"
#include "../../Mods/VolumeControl.hpp"

namespace CrowdControl::Effects {
	namespace {
		constexpr int kFadeMilliseconds = 2000;

		// Restored when the volume can't be read, so the channel isn't left silent.
		constexpr float kFullVolume = 100.0f;
	}

	/// <summary>
	/// Save the channel's volume and fade it out.
	/// </summary>
	/// <returns>Enums::EffectStatus::Success</returns>
	Enums::EffectStatus KillVolumeEffect::OnStart(const Structs::Request& request)
	{
		LOG_INFO("KillVolumeEffect::Start(" << channel << ")" << std::endl);

		oldVolume = VolumeControl::CurrentVolume(channel, kFullVolume);
		FadeTo(0.0f, kFadeMilliseconds);

		SetDuration(request);
		running = true;

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Ensure that the mod only lasts for the time specified in the JSON request.
	/// </summary>
	void KillVolumeEffect::Run()
	{
		if (!running)
			return;

		const std::chrono::duration<double> remaining = endTime - std::chrono::steady_clock::now();

		// Start fading back in before the effect actually stops
		if (remaining < std::chrono::milliseconds(kFadeMilliseconds) && !ending) {
			FadeTo(oldVolume, kFadeMilliseconds);
			ending = true;
		}

		if (remaining.count() <= 0)
			Stop();
	}

	/// <summary>
	/// Restore the volume back to its original value.
	/// </summary>
	/// <returns>Enums::EffectStatus::Success</returns>
	Enums::EffectStatus KillVolumeEffect::OnStop()
	{
		LOG_INFO("KillVolumeEffect::Stop(" << channel << ")" << std::endl);

		FadeTo(oldVolume, stopFadeMilliseconds);

		running = false;
		ending = false;

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Fade the channel to a volume. The game sets its mixer volumes on both of these object IDs.
	/// </summary>
	void KillVolumeEffect::FadeTo(float volume, int fadeMilliseconds) const {
		Wwise::SoundEngine::SetRTPCValue(channel, volume, AK_INVALID_GAME_OBJECT, fadeMilliseconds, AkCurveInterpolation_Linear);
		Wwise::SoundEngine::SetRTPCValue(channel, volume, 0x1234, fadeMilliseconds, AkCurveInterpolation_Linear);
	}
}

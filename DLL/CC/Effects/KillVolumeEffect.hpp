#pragma once

namespace CrowdControl::Effects {
	// Fades one mixer channel out, and back in before the effect ends
	class KillVolumeEffect : public CCEffect
	{
	public:
		// mixerChannel is one of Settings::Setting::Channel. stopFade is how many milliseconds the volume takes to come
		// back when the effect is stopped.
		KillVolumeEffect(int64_t durationMilliseconds, const char* mixerChannel, int stopFade)
			: channel(mixerChannel), stopFadeMilliseconds(stopFade)
		{
			duration_ms = durationMilliseconds;
		}

		std::vector<std::string> ClaimsExclusive() const override
		{
			return { "player-volume" };
		}

		void Run() override;

	protected:
		Enums::EffectStatus OnStart(const Structs::Request& request) override;
		Enums::EffectStatus OnStop() override;

	private:
		void FadeTo(float volume, int fadeMilliseconds) const;

		const char* channel;
		int stopFadeMilliseconds;
		float oldVolume = 100.0f;
		bool ending = false;
	};
}

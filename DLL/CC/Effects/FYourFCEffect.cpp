#include "../../stdafx.h"
#include "../../SongSession.hpp"
#include "FYourFCEffect.hpp"

namespace CrowdControl::Effects { // Kills user's current note streak
	
	/// <summary>
	/// Test the twitch mod's requirements.
	/// </summary>
	/// <param name="request"> - JSON Request</param>
	/// <returns>Enums::EffectStatus::Success if test completed without any issues. Enums::EffectStatus::Retry if we have to retry.</returns>
	Enums::EffectStatus FYourFCEffect::Test(const Structs::Request&)
	{
		LOG_INFO("FYourFC::Test()" << std::endl);

		if (!CanStart())
			return Enums::EffectStatus::Retry;

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Kills the player's current note streak for a certain duration
	/// </summary>
	/// <returns> Enums::EffectStatus::Retry if we aren't currently in a song or incompatible effects are running, or Enums::EffectStatus::Success if we are</returns>
	Enums::EffectStatus FYourFCEffect::OnStart(const Structs::Request&)
	{
		LOG_INFO("FYourFC::Start()" << std::endl);

		SongSession::ResetNoteStreak(GameState::ReadCurrentMenu());

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Stops the mod.
	/// </summary>
	/// <returns>Enums::EffectStatus::Success</returns>
	Enums::EffectStatus FYourFCEffect::OnStop()
	{
		LOG_INFO("FYourFC::Stop()" << std::endl);

		return Enums::EffectStatus::Success;
	}
}

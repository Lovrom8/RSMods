#include "../../stdafx.h"
#include "../../SongSession.hpp"
#include "FYourFCEffect.hpp"

namespace CrowdControl::Effects { // Kills user's current note streak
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

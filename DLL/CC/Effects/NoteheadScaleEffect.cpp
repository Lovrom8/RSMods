#include "../../stdafx.h"
#include "NoteheadScaleEffect.hpp"

namespace CrowdControl::Effects {
	/// <summary>
	/// Start the mod by scaling the noteheads.
	/// </summary>
	/// <returns>Enums::EffectStatus::Success</returns>
	Enums::EffectStatus NoteheadScaleEffect::OnStart(const Structs::Request& request)
	{
		LOG_INFO("NoteheadScaleEffect::Start()" << std::endl);

		SetNoteHeadScale(scale);

		SetDuration(request);
		running = true;

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Stops the mod.
	/// </summary>
	/// <returns>Enums::EffectStatus::Success</returns>
	Enums::EffectStatus NoteheadScaleEffect::OnStop()
	{
		LOG_INFO("NoteheadScaleEffect::Stop()" << std::endl);

		SetNoteHeadScale(1);
		running = false;

		return Enums::EffectStatus::Success;
	}

	/// <summary>
	/// Sets the scale only for objects which are of note mesh type
	/// </summary>
	void NoteheadScaleEffect::SetNoteHeadScale(float newScale) {
		LOG_INFO("NoteheadScaleEffect::SetNoteHeadScale(" << newScale << ")" << std::endl);

		ObjectUtil::SetObjectScales({
			{"MeshNoteSingleLH", newScale},
			{"MeshNoteSingleRH", newScale}
		});
	}
}

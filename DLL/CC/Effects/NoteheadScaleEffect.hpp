#pragma once

namespace CrowdControl::Effects {
	// Scales notes in a song to an unusual size
	class NoteheadScaleEffect : public CCEffect
	{
	public:
		NoteheadScaleEffect(int64_t durationMilliseconds, float noteheadScale) : scale(noteheadScale)
		{
			duration_ms = durationMilliseconds;
		}

		std::vector<std::string> ClaimsExclusive() const override
		{
			return { "note-visuals" };
		}

	protected:
		Enums::EffectStatus OnStart(const Structs::Request& request) override;
		Enums::EffectStatus OnStop() override;

	private:
		static void SetNoteHeadScale(float newScale);

		float scale;
	};
}

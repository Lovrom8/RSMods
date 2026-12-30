#pragma once

namespace CrowdControl::Effects {
	class TransparentNotesEffect : public CCEffect
	{
	public:
		explicit TransparentNotesEffect(int64_t durationMilliseconds) {
			duration_ms = durationMilliseconds;
		}

		std::vector<std::string> ClaimsExclusive() const override
		{
			return { "note-visuals" };
		}

	protected:
		Enums::EffectStatus OnStart(const Structs::Request& request) override;
		Enums::EffectStatus OnStop() override;
	};
}

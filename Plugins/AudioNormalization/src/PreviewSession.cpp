#include "PreviewSession.hpp"

#include <algorithm>

namespace AudioNorm {
	namespace {
		// Where the gain starts for a preview nothing is known about. They are mostly louder than the target.
		constexpr float kUnknownPreviewDb = -6.0f;

		// Previews are this much quieter than their songs, give or take.
		constexpr float kPreviewBelowSongDb = 8.0f;

		PreviewPlan PlanFor(const SongLevels& known, const GainRange& range) {
			PreviewPlan plan;
			if (known.previewBlocks > 0) {
				plan.startGainDb = range.GainFor(known.previewLufs);
				plan.knownBlocks = known.previewBlocks;
				plan.knownLufs = known.previewLufs;
				return plan;
			}

			plan.startGainDb = kUnknownPreviewDb;
			if (known.songPercent > 0)
				plan.startGainDb = std::min(range.GainFor(known.songLufs - kPreviewBelowSongDb), -4.0f);

			plan.startGainDb = std::max(plan.startGainDb, -range.maxCutDb);
			return plan;
		}
	}

	bool PreviewSession::Update(const std::string& songKey, const GainRange& range) {
		playback_.SetPreviewRange(range);
		playback_.SetMode(Mode::Previews);

		// Nonstop Play moves on to songs without a preview, so a new one found on coming back isn't about to play.
		if (!watching_ && songKey != songKey_) {
			songKey_ = songKey;
			run_ = 0;
			reading_ = {};
		}
		watching_ = true;

		if (songKey != songKey_) {
			Save();
			songKey_ = songKey;
			Start(range, false);
		}

		const PreviewReading& reading = playback_.ReadPreview();
		return run_ != 0 && reading.run == run_ && TakeReading(reading);
	}

	void PreviewSession::Start(const GainRange& range, bool alreadyPlaying) {
		PreviewPlan plan = PlanFor(library_.Find(songKey_), range);
		plan.alreadyPlaying = alreadyPlaying;
		run_ = playback_.StartPreview(plan);
		reading_ = {};
	}

	bool PreviewSession::TakeReading(const PreviewReading& reading) {
		reading_ = reading;
		SongLevels levels = library_.Find(songKey_);
		if (!reading.learned || reading.blocks <= levels.previewBlocks)
			return false;

		levels.previewBlocks = reading.blocks;
		levels.previewLufs = reading.lufs;
		library_.Set(songKey_, levels);
		unsaved_ = true;
		if (Complete())
			Save();
		return Complete();
	}

	void PreviewSession::Save() {
		if (unsaved_)
			library_.Save();
		unsaved_ = false;
	}

	void PreviewSession::Leave() {
		Save();
		watching_ = false;
	}

	void PreviewSession::Forget(const GainRange& range) {
		if (!Any())
			return;

		SongLevels levels = library_.Find(songKey_);
		levels.previewBlocks = 0;
		library_.Set(songKey_, levels);
		unsaved_ = true;
		Save();
		Start(range, true);
	}
}

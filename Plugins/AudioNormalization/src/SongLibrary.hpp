#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace AudioNorm {
	// What has been learned about one song.
	struct SongLevels {
		// How much of the song the loudness comes from: 0 is not measured, 100 is final.
		std::uint32_t songPercent = 0;
		float songLufs = -16.0f;
		// The player's own adjustment on top.
		float trimDb = 0.0f;
		// How many 20 ms blocks of the preview its loudness comes from: 0 is not measured, 500 is final.
		std::uint32_t previewBlocks = 0;
		float previewLufs = -28.0f;
	};

	// The levels of every song heard so far. All of it is MainThread's; a thread of its own writes the file.
	class SongLibrary {
	public:
		~SongLibrary();

		// Reads the file, when there is one, and saves to it from then on. One in another format is renamed to .old.
		// Returns how many songs were read.
		std::size_t Open(const std::filesystem::path& file);

		// Writes what is still unsaved and stops.
		void Close();

		// Empty for a song that hasn't been measured.
		[[nodiscard]] SongLevels Find(std::string_view songKey) const;

		// Remembers `levels`, or forgets the song when they hold no measurement.
		void Set(std::string_view songKey, const SongLevels& levels);

		// Has everything set so far written, without waiting for it.
		void Save();

	private:
		using Songs = std::map<std::string, SongLevels, std::less<>>;

		bool ReadFile();
		void SetAside() const;
		void WriteLoop();
		void WriteFile(const Songs& songs) const;

		std::filesystem::path file_;
		Songs songs_;

		// Shared with the writing thread.
		std::mutex mutex_;
		std::condition_variable wake_;
		std::optional<Songs> unsaved_;
		bool closing_ = false;

		std::thread writer_;
	};
}

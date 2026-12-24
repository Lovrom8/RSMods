#include "SongLibrary.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>

namespace AudioNorm {
	namespace {
		constexpr std::string_view kHeader = "# AudioNormalization cache v4";

		// Lower case without spaces, which separate the fields in the file.
		std::string FileKey(std::string_view songKey) {
			std::string key;
			for (const char character : songKey) {
				const auto byte = static_cast<unsigned char>(character);
				if (!std::isspace(byte))
					key.push_back(static_cast<char>(std::tolower(byte)));
			}

			return key;
		}

		std::optional<std::pair<std::string, SongLevels>> ReadLine(const std::string& line) {
			std::istringstream fields(line);
			fields.imbue(std::locale::classic());

			std::string key;
			SongLevels levels;
			fields >> key >> levels.songPercent >> levels.songLufs >> levels.trimDb >> levels.previewBlocks >> levels.previewLufs;
			const bool numbers = std::isfinite(levels.songLufs) && std::isfinite(levels.trimDb) && std::isfinite(levels.previewLufs);
			if (!fields || key.starts_with('#') || !numbers)
				return std::nullopt;

			levels.songPercent = std::min(levels.songPercent, 100u);
			levels.songLufs = std::clamp(levels.songLufs, -50.0f, 0.0f);
			levels.trimDb = std::clamp(levels.trimDb, -36.0f, 36.0f);
			levels.previewBlocks = std::min(levels.previewBlocks, 500u);
			levels.previewLufs = std::clamp(levels.previewLufs, -55.0f, 0.0f);
			return std::pair(FileKey(key), levels);
		}
	}

	SongLibrary::~SongLibrary() {
		Close();
	}

	std::size_t SongLibrary::Open(const std::filesystem::path& file) {
		Close();
		file_ = file;
		songs_.clear();
		if (!ReadFile())
			SetAside();

		closing_ = false;
		writer_ = std::thread([this] { WriteLoop(); });
		return songs_.size();
	}

	// False for a file in another format.
	bool SongLibrary::ReadFile() {
		std::ifstream in(file_);
		std::string line;
		if (!std::getline(in, line))
			return true;
		if (!line.starts_with(kHeader))
			return false;

		while (std::getline(in, line)) {
			if (const auto song = ReadLine(line))
				Set(song->first, song->second);
		}

		return true;
	}

	// The next save would overwrite it.
	void SongLibrary::SetAside() const {
		std::filesystem::path aside = file_;
		aside += ".old";
		std::error_code error;
		std::filesystem::rename(file_, aside, error);
	}

	void SongLibrary::Close() {
		if (!writer_.joinable())
			return;

		{
			const std::lock_guard lock(mutex_);
			closing_ = true;
		}
		wake_.notify_one();
		writer_.join();
	}

	SongLevels SongLibrary::Find(std::string_view songKey) const {
		const auto song = songs_.find(FileKey(songKey));
		return song != songs_.end() ? song->second : SongLevels{};
	}

	void SongLibrary::Set(std::string_view songKey, const SongLevels& levels) {
		const std::string key = FileKey(songKey);
		if (key.empty())
			return;

		if (levels.songPercent > 0 || levels.previewBlocks > 0)
			songs_[key] = levels;
		else
			songs_.erase(key);
	}

	void SongLibrary::Save() {
		{
			const std::lock_guard lock(mutex_);
			unsaved_ = songs_;
		}
		wake_.notify_one();
	}

	void SongLibrary::WriteLoop() {
		std::unique_lock lock(mutex_);
		while (true) {
			wake_.wait(lock, [this] { return closing_ || unsaved_; });
			if (!unsaved_)
				return;

			const Songs songs = std::move(*unsaved_);
			unsaved_.reset();
			lock.unlock();
			WriteFile(songs);
			lock.lock();
		}
	}

	// Replaces the file in one step, so a crash halfway leaves the old one.
	void SongLibrary::WriteFile(const Songs& songs) const {
		std::filesystem::path unfinished = file_;
		unfinished += ".tmp";

		std::ofstream out(unfinished, std::ios::binary | std::ios::trunc);
		out.imbue(std::locale::classic());
		out << std::fixed << std::setprecision(2);
		out << kHeader << " (format: songKey songCoveragePct songLufs manualTrimDb previewBlocks previewLufs)\n";
		for (const auto& [key, levels] : songs) {
			out << key << '\t' << levels.songPercent << '\t' << levels.songLufs << '\t' << levels.trimDb << '\t'
				<< levels.previewBlocks << '\t' << levels.previewLufs << '\n';
		}

		out.close();
		if (!out)
			return;

		std::error_code error;
		std::filesystem::rename(unfinished, file_, error);
	}
}

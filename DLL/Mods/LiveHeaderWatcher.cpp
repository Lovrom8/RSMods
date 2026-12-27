#include "../stdafx.h"
#include "LiveHeaderWatcher.hpp"

#include "../Utf8.hpp"
#include "LiveHeaderBaselines.hpp"

#include <set>

using LiveHeaderEdits::Baseline;
using LiveHeaderEdits::Entries;
using LiveHeaderEdits::FileState;
using LiveHeaderEdits::Files;

namespace {
	constexpr auto kPollPeriod = std::chrono::seconds{ 1 };
	constexpr wchar_t kHeaderExtension[] = L".hsan";

	struct Stamp {
		std::filesystem::file_time_type time;
		std::uintmax_t size = 0;
		bool operator==(const Stamp&) const = default;
	};

	struct Listed {
		std::filesystem::path path;
		std::string member;
		Stamp stamp;
	};

	struct Source {
		Stamp stamp;
		// desired and problem; the baseline is added when the result is published.
		FileState state;
	};

	bool IsHeaderFile(const std::filesystem::path& path) {
		const std::wstring extension = path.extension().wstring();
		return _wcsicmp(extension.c_str(), kHeaderExtension) == 0;
	}

	// Adds the entry when it is a loose header. False when the entry could not be examined.
	bool Collect(const std::filesystem::directory_entry& entry, const std::filesystem::path& dataFolder,
		std::vector<Listed>& files) {
		std::error_code error;
		const bool regular = entry.is_regular_file(error);
		if (error)
			return false;

		if (!regular || !IsHeaderFile(entry.path()))
			return true;

		Listed listed;
		listed.path = entry.path();
		listed.member = LiveHeaderEdits::MemberName(ToUtf8(entry.path().lexically_relative(dataFolder).wstring()));
		listed.stamp.time = entry.last_write_time(error);
		if (error)
			return false;

		listed.stamp.size = entry.file_size(error);
		if (error)
			return false;

		files.push_back(std::move(listed));
		return true;
	}

	// Every loose header under Data\manifests. Nothing when the listing failed part way: a partial list must not read
	// as the files that are missing from it having been deleted.
	std::optional<std::vector<Listed>> List(const std::filesystem::path& dataFolder) {
		const std::filesystem::path folder = dataFolder / L"manifests";
		std::error_code error;
		const bool present = std::filesystem::exists(folder, error);
		if (error)
			return std::nullopt;

		std::vector<Listed> files;
		if (!present)
			return files;

		std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error);
		for (; !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
			if (!Collect(*it, dataFolder, files))
				return std::nullopt;
		}

		if (error)
			return std::nullopt;

		return files;
	}

	FileState Read(const std::filesystem::path& path) {
		FileState state;
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			state.problem = "the file could not be opened";
			return state;
		}

		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		LiveHeaderEdits::Parsed parsed = LiveHeaderEdits::ParseHeader(text);
		state.desired = std::move(parsed.entries);
		state.problem = std::move(parsed.refusal);
		return state;
	}

	// The loose headers and the packaged headers they override, as the worker has seen them.
	class Scanner {
	public:
		Scanner(std::filesystem::path dataFolder, const std::atomic<bool>& menuReached, std::stop_token stop)
			: dataFolder_(std::move(dataFolder)), menuReached_(menuReached), stop_(std::move(stop)) {}

		// One look at the folder. The files to publish when anything changed, otherwise null.
		std::shared_ptr<const Files> Poll() {
			const auto listed = List(dataFolder_);
			if (!listed) {
				ReportListingFailure();
				return nullptr;
			}

			listingFailureReported_ = false;
			bool changed = !published_;
			changed |= Update(*listed);
			changed |= ReadBaselines();
			if (!changed || stop_.stop_requested())
				return nullptr;

			published_ = true;
			return std::make_shared<const Files>(Current());
		}

	private:
		// One entry that cannot be examined stops every header from being published, so say so once.
		void ReportListingFailure() {
			if (listingFailureReported_)
				return;

			listingFailureReported_ = true;
			LOG_WARNING("(LIVE HEADERS) Data\\manifests could not be listed completely; no header is applied until it can"
				<< std::endl);
		}

		bool Update(const std::vector<Listed>& listed) {
			bool changed = false;
			std::set<std::string> present;
			for (const Listed& file : listed) {
				present.insert(file.member);
				const auto known = sources_.find(file.member);
				if (known != sources_.end() && known->second.stamp == file.stamp)
					continue;

				sources_[file.member] = { file.stamp, Read(file.path) };
				changed = true;
			}

			for (auto it = sources_.begin(); it != sources_.end();) {
				if (present.contains(it->first)) {
					++it;
					continue;
				}

				it = sources_.erase(it);
				changed = true;
			}

			return changed;
		}

		// The members that parsed and whose packaged header has not been looked for.
		std::set<std::string> MembersToLookUp() const {
			std::set<std::string> wanted;
			for (const auto& [member, source] : sources_) {
				const bool looked = baselines_.contains(member) || missing_.contains(member);
				if (source.state.problem.empty() && !looked)
					wanted.insert(member);
			}

			return wanted;
		}

		bool ReadBaselines() {
			const std::set<std::string> wanted = MembersToLookUp();
			if (wanted.empty() || !menuReached_.load(std::memory_order_acquire))
				return false;

			auto found = LiveHeaderBaselines::Read(wanted, stop_);
			if (stop_.stop_requested())
				return false;

			for (const std::string& member : wanted) {
				const auto entries = found.find(member);
				if (entries == found.end())
					missing_.insert(member);
				else
					baselines_[member] = std::make_shared<const Entries>(std::move(entries->second));
			}

			return true;
		}

		Files Current() const {
			Files files;
			for (const auto& [member, source] : sources_) {
				FileState state = source.state;
				const auto packaged = baselines_.find(member);
				if (packaged != baselines_.end()) {
					state.original = packaged->second;
					state.baseline = Baseline::Found;
				}
				else if (missing_.contains(member)) {
					state.baseline = Baseline::Missing;
				}

				files.emplace(member, std::move(state));
			}

			return files;
		}

		std::filesystem::path dataFolder_;
		const std::atomic<bool>& menuReached_;
		std::stop_token stop_;
		std::map<std::string, Source> sources_;
		std::map<std::string, std::shared_ptr<const Entries>> baselines_;
		std::set<std::string> missing_;
		bool published_ = false;
		bool listingFailureReported_ = false;
	};
}

void LiveHeaderWatcher::Start(std::filesystem::path dataFolder) {
	Stop();
	latest_.store(nullptr);
	generation_.fetch_add(1, std::memory_order_release);
	worker_ = std::jthread([this, folder = std::move(dataFolder)](std::stop_token stop) { Run(std::move(stop), folder); });
}

void LiveHeaderWatcher::Stop() {
	worker_.request_stop();
	if (worker_.joinable())
		worker_.join();
}

void LiveHeaderWatcher::NoteMenuReached() {
	menuReached_.store(true, std::memory_order_release);
}

std::shared_ptr<const Files> LiveHeaderWatcher::Latest() const {
	return latest_.load();
}

std::uint32_t LiveHeaderWatcher::Generation() const {
	return generation_.load(std::memory_order_acquire);
}

void LiveHeaderWatcher::Run(std::stop_token stop, std::filesystem::path dataFolder) {
	// Reading packages is background work next to a running game.
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

	Scanner scanner(std::move(dataFolder), menuReached_, stop);
	while (!stop.stop_requested()) {
		if (auto files = scanner.Poll()) {
			latest_.store(std::move(files));
			generation_.fetch_add(1, std::memory_order_release);
		}

		std::unique_lock lock(waitMutex_);
		wake_.wait_for(lock, stop, kPollPeriod, [] { return false; });
	}
}

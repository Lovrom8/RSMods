#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>

// What a plugin is doing right now, in memory that outlives the process: the DLL maps it from
// RSMods\Plugins\<Id>.run. If the game stops while a plugin runs, the next start finds it here and leaves it out.
namespace Framework {
	// Append-only: the configurator reads these numbers too (GUI.Core/Settings/PluginRunRecord.cs).
	enum class PluginStage : std::uint8_t {
		None = 0,
		Loading = 1,
		Starting = 2,
		Running = 3,
		Drawing = 4,
	};

	// The file's layout, which the configurator reads as well. A change needs another kPluginRunFormat.
	struct PluginRun {
		std::array<char, 8> format;
		// The build that ran, in lower-case hex, so another build of the plugin starts afresh.
		std::array<char, 64> sha256;
		std::atomic<std::uint8_t> closed;
		// One each, since the two threads may be in the same plugin at once.
		std::atomic<PluginStage> mainThread;
		std::atomic<PluginStage> renderThread;
	};

	static_assert(std::is_standard_layout_v<PluginRun> && std::atomic<PluginStage>::is_always_lock_free);
	static_assert(sizeof(PluginRun) == 75);
	static_assert(offsetof(PluginRun, sha256) == 8);
	static_assert(offsetof(PluginRun, closed) == 72);
	static_assert(offsetof(PluginRun, mainThread) == 73);
	static_assert(offsetof(PluginRun, renderThread) == 74);

	inline constexpr std::array<char, 8> kPluginRunFormat{ 'R', 'S', 'M', 'R', 'U', 'N', '0', '1' };

	// Where the build `sha256` was when the game stopped under it. Nullopt when it wasn't running, when the game was
	// closing, and for the run of another build.
	inline std::optional<PluginStage> StageOfCrash(const PluginRun& run, std::string_view sha256) {
		const bool sameBuild = std::string_view(run.sha256.data(), run.sha256.size()) == sha256;
		if (run.format != kPluginRunFormat || !sameBuild || run.closed.load())
			return std::nullopt;

		for (const PluginStage stage : { run.mainThread.load(), run.renderThread.load() }) {
			if (stage != PluginStage::None)
				return stage;
		}
		return std::nullopt;
	}

	// Forgets the last run. `sha256` is 64 characters.
	inline void StartRun(PluginRun& run, std::string_view sha256) {
		run.closed.store(0);
		run.mainThread.store(PluginStage::None);
		run.renderThread.store(PluginStage::None);
		std::ranges::copy(sha256.substr(0, run.sha256.size()), run.sha256.begin());
		run.format = kPluginRunFormat;
	}

	// Around every call into a plugin on MainThread and the render thread. The audio threads are left out: they spend so
	// much of their time in a plugin that it would be blamed for the game's own crashes.
	class PluginRunScope {
	public:
		// Without a record it does nothing.
		PluginRunScope(PluginRun* run, PluginStage stage) {
			if (!run)
				return;

			slot_ = stage == PluginStage::Drawing ? &run->renderThread : &run->mainThread;
			previous_ = slot_->exchange(stage);
		}

		~PluginRunScope() {
			if (slot_)
				slot_->store(previous_);
		}

		PluginRunScope(const PluginRunScope&) = delete;
		PluginRunScope& operator=(const PluginRunScope&) = delete;

	private:
		std::atomic<PluginStage>* slot_ = nullptr;
		PluginStage previous_ = PluginStage::None;
	};
}

#pragma once

#include "../Framework/AtomicSharedPtr.hpp"
#include "LiveHeaderSession.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>

// Watches <game>\Data\manifests for loose song headers on a worker thread: reads and parses each changed file and
// finds the packaged header it overrides. The game's database is never touched here; the game thread takes the
// result through Latest.
class LiveHeaderWatcher {
public:
	// Starts the worker. dataFolder is the game's Data folder.
	void Start(std::filesystem::path dataFolder);

	// Stops and joins the worker. The last result stays readable.
	void Stop();

	// Called once the menus are up. Until then no package is read, so a loose header present at launch does not
	// compete with the game's own loading.
	void NoteMenuReached();

	// Any thread. Null before the first look at the folder, and a new object each time the loose headers changed.
	std::shared_ptr<const LiveHeaderEdits::Files> Latest() const;

	// Counts the objects Latest has had, so a per-frame caller can tell it is worth loading again.
	std::uint32_t Generation() const;

private:
	void Run(std::stop_token stop, std::filesystem::path dataFolder);

	std::jthread worker_;
	std::atomic<bool> menuReached_{ false };
	std::atomic<std::uint32_t> generation_{ 0 };
	Framework::AtomicSharedPtr<const LiveHeaderEdits::Files> latest_;
	std::mutex waitMutex_;
	std::condition_variable_any wake_;
};

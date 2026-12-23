#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

#include "RSModsSdk.hpp"

// What one script keeps between runs: numbers, texts and booleans by name, in one JSON file. MainThread only.
class SavedData {
public:
	// Reads the file. One that can't be read as saved data is set aside as <name>.broken, and the reason returned.
	std::optional<std::string> Open(std::filesystem::path file);

	// Null when nothing is saved under `key`.
	const nlohmann::json* Get(const std::string& key) const;

	// A null value removes the key. Returns why the value was refused.
	std::optional<std::string> Set(const std::string& key, nlohmann::json value);

	// Writes a change that has waited long enough, so a script may save on every note. Returns why it couldn't.
	std::optional<std::string> WriteIfDue();
	std::optional<std::string> Write();

private:
	std::filesystem::path file_;
	nlohmann::json values_ = nlohmann::json::object();
	bool changed_ = false;
	std::chrono::steady_clock::time_point nextWrite_{};
};

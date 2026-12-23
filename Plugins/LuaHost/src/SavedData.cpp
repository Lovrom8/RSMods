#include "SavedData.hpp"

#include <fstream>
#include <system_error>

namespace {
	constexpr auto kWriteInterval = std::chrono::seconds(10);
	constexpr std::size_t kMostKeys = 1000;
	constexpr std::size_t kLongestKey = 200;
	constexpr std::size_t kLongestText = 4096;

	bool IsUtf8(const nlohmann::json& text) {
		try {
			(void)text.dump();
			return true;
		}
		catch (const nlohmann::json::exception&) {
			return false;
		}
	}
}

std::optional<std::string> SavedData::Open(std::filesystem::path file) {
	file_ = std::move(file);
	std::error_code failed;
	if (!std::filesystem::exists(file_, failed))
		return std::nullopt;

	{
		std::ifstream in(file_, std::ios::binary);
		nlohmann::json read = nlohmann::json::parse(in, nullptr, false);
		if (read.is_object()) {
			values_ = std::move(read);
			return std::nullopt;
		}
	}

	std::filesystem::path broken = file_;
	broken += ".broken";
	std::filesystem::rename(file_, broken, failed);
	return "the saved data can't be read, so it was set aside as a .broken file";
}

const nlohmann::json* SavedData::Get(const std::string& key) const {
	const auto found = values_.find(key);
	return found != values_.end() ? &*found : nullptr;
}

std::optional<std::string> SavedData::Set(const std::string& key, nlohmann::json value) {
	if (value.is_null()) {
		changed_ |= values_.erase(key) != 0;
		return std::nullopt;
	}

	const bool tooLong = value.is_string() && value.get_ref<const std::string&>().size() > kLongestText;
	if (key.size() > kLongestKey || tooLong)
		return "that is too long to save";
	if (!IsUtf8(key) || !IsUtf8(value))
		return "only UTF-8 text can be saved";

	const auto found = values_.find(key);
	if (found == values_.end() && values_.size() >= kMostKeys)
		return "a script can save at most 1000 values";
	if (found != values_.end() && *found == value)
		return std::nullopt;

	values_[key] = std::move(value);
	changed_ = true;
	return std::nullopt;
}

std::optional<std::string> SavedData::WriteIfDue() {
	const bool due = changed_ && std::chrono::steady_clock::now() >= nextWrite_;
	return due ? Write() : std::nullopt;
}

// Through a second file, so a crash halfway leaves the old one whole.
std::optional<std::string> SavedData::Write() {
	if (!changed_ || file_.empty())
		return std::nullopt;

	nextWrite_ = std::chrono::steady_clock::now() + kWriteInterval;
	std::error_code failed;
	std::filesystem::create_directories(file_.parent_path(), failed);

	std::filesystem::path fresh = file_;
	fresh += ".new";
	{
		std::ofstream out(fresh, std::ios::binary);
		out << values_.dump(2) << '\n';
		out.close();
		if (!out)
			return "the saved data can't be written";
	}

	std::filesystem::rename(fresh, file_, failed);
	if (failed)
		return "the saved data can't be written";

	changed_ = false;
	return std::nullopt;
}

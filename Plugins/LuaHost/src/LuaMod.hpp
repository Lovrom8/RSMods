#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "SavedData.hpp"
#include "Script.hpp"

// A key a script asked for.
struct DeclaredHotkey {
	std::string name;
	// As RSMods.ini stores it, empty for none.
	std::string key;
	std::string label;
};

// One .lua file as a mod of its own. A script that fails stops and says why on screen; saving the file starts it again.
class LuaMod final : public RSModsSdk::Mod, private ScriptHost {
public:
	explicit LuaMod(std::filesystem::path file);

	std::string_view Id() const override { return id_; }
	RSModsSdk::SettingDefs Settings() const override;

	void OnInitialize(RSModsSdk::Context& ctx) override;
	void OnEnabled(RSModsSdk::Context& ctx) override;
	void OnDisabled(RSModsSdk::Context& ctx) override;
	void OnTick(RSModsSdk::Context& ctx) override;
	void OnSongEnter(RSModsSdk::Context& ctx) override;
	void OnSongTick(RSModsSdk::Context& ctx) override;
	void OnSongExit(RSModsSdk::Context& ctx) override;

private:
	using Clock = std::chrono::steady_clock;

	void Start();
	void ReloadIfSaved();
	void Run(const char* function);
	void OnNote(const RSNoteJudged& note);
	void StopOn(const std::optional<std::string>& error);
	void UndoEverything();
	void BindHotkey(RSModsSdk::Context& ctx, const DeclaredHotkey& hotkey);
	std::string SettingKeyOf(const DeclaredHotkey& hotkey) const;
	void WarnOf(const std::optional<std::string>& problem);

	void Log(std::string_view text) override;
	void SetHud(const std::string& id, std::string_view text, std::uint32_t colorRgb, int order) override;
	void ClearHud(const std::string& id) override;
	std::optional<RSModsSdk::GameState> State() override;
	std::optional<RSModsSdk::SongInfo> Song() override;
	void RequestFastTick() override;
	std::optional<float> SongTime() override;
	bool SeekSong(float seconds) override;
	bool ChangeObjects(const std::string& kind, RSObjectSetting setting, const std::array<float, 3>& amount) override;
	void RestoreObjects(const std::string& kind) override;
	std::optional<std::vector<RSObject>> Objects(const std::string& kind) override;
	bool FadeScreen(RSScreenEffect effect, const std::array<float, 3>& amount, float in, float hold, float out) override;
	std::optional<std::string> AddHotkey(const std::string& name, const std::string& key, const std::string& label) override;
	const nlohmann::json* Saved(const std::string& key) override;
	std::optional<std::string> Save(const std::string& key, nlohmann::json value) override;

	std::filesystem::path file_;
	std::string fileName_;
	std::string id_;
	// RSMods takes settings and key bindings only at startup, so these are the script's hotkeys as the game started.
	std::vector<DeclaredHotkey> hotkeys_;
	SavedData saved_;
	std::unique_ptr<Script> script_;
	bool loading_ = false;
	bool followsNotes_ = false;
	bool inSong_ = false;
	bool warnedOfObjects_ = false;
	std::filesystem::file_time_type savedAt_{};
	Clock::time_point nextCheck_{};
	// The lines on screen, so a reload can clear them.
	std::set<std::string> lines_;
	// Set only while one of the hooks above runs.
	const RSModsSdk::Context* ctx_ = nullptr;

	class ContextScope;
};

// The .lua files in `folder` whose names are plain ids, sorted. Empty when there is no such folder.
std::vector<std::filesystem::path> ScriptsIn(const std::filesystem::path& folder);

// The plugin's `scripts` folder. The tests provide their own.
std::filesystem::path ScriptsFolder();

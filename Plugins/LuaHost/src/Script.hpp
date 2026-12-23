#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RSModsSdk.hpp"

struct lua_State;
struct lua_Debug;

// What a script may do. Every call comes from inside Script::Load or Script::Call, on the same thread.
class ScriptHost {
public:
	virtual ~ScriptHost() = default;

	virtual void Log(std::string_view text) = 0;
	virtual void SetHud(const std::string& id, std::string_view text, std::uint32_t colorRgb, int order) = 0;
	virtual void ClearHud(const std::string& id) = 0;
	virtual std::optional<RSModsSdk::GameState> State() = 0;
	virtual std::optional<RSModsSdk::SongInfo> Song() = 0;
	virtual void RequestFastTick() = 0;

	// Seconds into the song, or nullopt outside one. SeekSong jumps back, and returns whether RSMods did it.
	virtual std::optional<float> SongTime() = 0;
	virtual bool SeekSong(float seconds) = 0;

	// Things in the game, by the kind the game calls them. Change returns whether this game allows it. Restore undoes the
	// script's changes to a kind. Objects are nullopt until the game has been asked.
	virtual bool ChangeObjects(const std::string& kind, RSObjectSetting setting, const std::array<float, 3>& amount) = 0;
	virtual void RestoreObjects(const std::string& kind) = 0;
	virtual std::optional<std::vector<RSObject>> Objects(const std::string& kind) = 0;

	// False while an earlier fade of the same effect still runs, and when this game can't.
	virtual bool FadeScreen(RSScreenEffect effect, const std::array<float, 3>& amount, float in, float hold, float out) = 0;

	// A key the player can rebind, `key` being its default or empty for none. Returns why it was refused.
	virtual std::optional<std::string> AddHotkey(const std::string& name, const std::string& key, const std::string& label) = 0;

	// Null when nothing is saved under `key`. Save removes it for a null value, and returns why it refused another.
	virtual const nlohmann::json* Saved(const std::string& key) = 0;
	virtual std::optional<std::string> Save(const std::string& key, nlohmann::json value) = 0;
};

// One script in a Lua of its own, without files, programs, native libraries or bytecode. A call that runs too many
// instructions or takes too much memory fails like any other error. No Lua error leaves this class except as text.
class Script {
public:
	explicit Script(ScriptHost& host);
	~Script();

	Script(const Script&) = delete;
	Script& operator=(const Script&) = delete;

	// Each returns what went wrong, or nullopt. After an error the script must not be called again.
	std::optional<std::string> Load(const std::string& fileName, std::string_view source);
	// Runs the script's global function `name`; a script without it is fine.
	std::optional<std::string> Call(const char* name);
	std::optional<std::string> CallWithNote(const char* name, const RSNoteJudged& note);

	// Runs the function given to hotkey(name, ...); one the script doesn't have is fine.
	std::optional<std::string> CallHotkey(const std::string& name);

	bool Has(const char* name);

private:
	std::optional<std::string> Protected(const std::function<void(lua_State*)>& body);

	static void* Allocate(void* user, void* block, std::size_t oldSize, std::size_t newSize);
	static void CountInstructions(lua_State* L, lua_Debug* where);

	ScriptHost& host_;
	std::size_t memoryUsed_ = 0;
	int instructionsLeft_ = 0;
	lua_State* lua_ = nullptr;
};

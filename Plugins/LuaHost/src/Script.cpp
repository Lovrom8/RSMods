#include "Script.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

// Lua is compiled as C++ here, so its errors are exceptions and destructors run on the way out.
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

namespace {
	constexpr std::size_t kMemoryLimit = 16 * 1024 * 1024;

	// Per call: a few tens of milliseconds at most.
	constexpr int kInstructionLimit = 2'000'000;
	constexpr int kInstructionStep = 1000;

	// Where the registry keeps the functions of the script's hotkeys, by name.
	constexpr const char* kHotkeys = "rsmods.hotkeys";

	ScriptHost& HostOf(lua_State* L) {
		ScriptHost* host = nullptr;
		std::memcpy(&host, static_cast<char*>(lua_getextraspace(L)), sizeof(host));
		return *host;
	}

	std::string_view TextArgument(lua_State* L, int index) {
		std::size_t length = 0;
		const char* text = luaL_checklstring(L, index, &length);
		return { text, length };
	}

	void SetField(lua_State* L, const char* name, bool value) {
		lua_pushboolean(L, value);
		lua_setfield(L, -2, name);
	}

	void SetField(lua_State* L, const char* name, double value) {
		lua_pushnumber(L, value);
		lua_setfield(L, -2, name);
	}

	void SetField(lua_State* L, const char* name, int value) {
		lua_pushinteger(L, value);
		lua_setfield(L, -2, name);
	}

	void SetField(lua_State* L, const char* name, std::string_view value) {
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, -2, name);
	}

	// --- What scripts can call ---

	// log(...), and print: the values as tostring gives them, separated by tabs.
	int Log(lua_State* L) {
		std::string line;
		const int count = lua_gettop(L);
		for (int i = 1; i <= count; ++i) {
			std::size_t length = 0;
			const char* text = luaL_tolstring(L, i, &length);
			if (i > 1)
				line += '\t';
			line.append(text, length);
			lua_pop(L, 1);
		}

		HostOf(L).Log(line);
		return 0;
	}

	int OptionalInteger(lua_State* L, int table, const char* field, int fallback) {
		if (lua_isnoneornil(L, table))
			return fallback;

		luaL_checktype(L, table, LUA_TTABLE);
		lua_getfield(L, table, field);
		const int value = static_cast<int>(luaL_optinteger(L, -1, fallback));
		lua_pop(L, 1);
		return value;
	}

	// hud.set(id, text, { color = 0xRRGGBB, order = 1 })
	int HudSet(lua_State* L) {
		// A missing options table becomes nil, before the text's copy could take its place.
		lua_settop(L, 3);
		const std::string id(TextArgument(L, 1));
		std::size_t length = 0;
		const char* text = luaL_tolstring(L, 2, &length);
		const int color = OptionalInteger(L, 3, "color", 0xFFFFFF);
		const int order = OptionalInteger(L, 3, "order", 50);
		HostOf(L).SetHud(id, { text, length }, static_cast<std::uint32_t>(color) & 0xFFFFFF, order);
		return 0;
	}

	int HudClear(lua_State* L) {
		HostOf(L).ClearHud(std::string(TextArgument(L, 1)));
		return 0;
	}

	const char* ModeName(RSGameMode mode) {
		switch (mode) {
		case RSModeLearnASong: return "learn_a_song";
		case RSModeScoreAttack: return "score_attack";
		case RSModeNonstopPlay: return "nonstop_play";
		case RSModeLessons: return "lessons";
		case RSModeGuitarcade: return "guitarcade";
		case RSModeSession: return "session";
		case RSModeTuner: return "tuner";
		case RSModeSongTuner: return "song_tuner";
		case RSModeScoreScreen: return "score_screen";
		case RSModeCalibration: return "calibration";
		default: return "other";
		}
	}

	const char* PathName(RSPath path) {
		switch (path) {
		case RSPathLead: return "lead";
		case RSPathRhythm: return "rhythm";
		case RSPathBass: return "bass";
		default: return "unknown";
		}
	}

	// game.state(): nil while the game loads.
	int StateOf(lua_State* L) {
		const auto state = HostOf(L).State();
		if (!state) {
			lua_pushnil(L);
			return 1;
		}

		lua_newtable(L);
		SetField(L, "mode", std::string_view(ModeName(state->mode)));
		SetField(L, "paused", state->paused);
		SetField(L, "multiplayer", state->multiplayer);
		SetField(L, "song_key", std::string_view(state->songKey));
		return 1;
	}

	// game.song(): nil outside a song.
	int SongOf(lua_State* L) {
		const auto song = HostOf(L).Song();
		if (!song) {
			lua_pushnil(L);
			return 1;
		}

		lua_newtable(L);
		SetField(L, "song_key", std::string_view(song->songKey));
		SetField(L, "path", std::string_view(PathName(song->path)));
		SetField(L, "reference_hz", static_cast<double>(song->referenceHz));

		lua_newtable(L);
		for (std::size_t string = 0; string < song->tuning.size(); ++string) {
			lua_pushinteger(L, song->tuning[string]);
			lua_rawseti(L, -2, static_cast<lua_Integer>(string) + 1);
		}
		lua_setfield(L, -2, "tuning");
		return 1;
	}

	// hotkey(name, default key, label, function)
	int Hotkey(lua_State* L) {
		const std::string name(TextArgument(L, 1));
		const std::string key(TextArgument(L, 2));
		const std::string label(TextArgument(L, 3));
		luaL_checktype(L, 4, LUA_TFUNCTION);
		if (const auto refused = HostOf(L).AddHotkey(name, key, label))
			return luaL_error(L, "%s", refused->c_str());

		luaL_getsubtable(L, LUA_REGISTRYINDEX, kHotkeys);
		lua_pushvalue(L, 4);
		lua_setfield(L, -2, name.c_str());
		return 0;
	}

	// store.get(key, default)
	int StoreGet(lua_State* L) {
		lua_settop(L, 2);
		const nlohmann::json* const value = HostOf(L).Saved(std::string(TextArgument(L, 1)));
		if (!value)
			return 1;

		if (value->is_boolean())
			lua_pushboolean(L, value->get<bool>());
		else if (value->is_number_integer())
			lua_pushinteger(L, value->get<lua_Integer>());
		else if (value->is_number())
			lua_pushnumber(L, value->get<double>());
		else if (value->is_string()) {
			const auto& text = value->get_ref<const std::string&>();
			lua_pushlstring(L, text.data(), text.size());
		}
		return 1;
	}

	nlohmann::json SavableArgument(lua_State* L, int index) {
		switch (lua_type(L, index)) {
		case LUA_TNONE:
		case LUA_TNIL:
			return nullptr;
		case LUA_TBOOLEAN:
			return lua_toboolean(L, index) != 0;
		case LUA_TSTRING:
			return std::string(TextArgument(L, index));
		case LUA_TNUMBER:
			if (lua_isinteger(L, index))
				return lua_tointeger(L, index);
			if (std::isfinite(lua_tonumber(L, index)))
				return lua_tonumber(L, index);
			luaL_error(L, "infinity and nan can't be saved");
			return nullptr;
		default:
			luaL_error(L, "only numbers, text and true or false can be saved, not a %s", luaL_typename(L, index));
			return nullptr;
		}
	}

	// store.set(key, value); nil removes it.
	int StoreSet(lua_State* L) {
		const std::string key(TextArgument(L, 1));
		if (const auto refused = HostOf(L).Save(key, SavableArgument(L, 2)))
			return luaL_error(L, "%s", refused->c_str());
		return 0;
	}

	// game.time(): seconds into the song, nil outside one.
	int TimeOf(lua_State* L) {
		if (const auto seconds = HostOf(L).SongTime())
			lua_pushnumber(L, *seconds);
		else
			lua_pushnil(L);
		return 1;
	}

	// game.seek(seconds): jumps back; false when RSMods refuses.
	int Seek(lua_State* L) {
		const auto seconds = static_cast<float>(luaL_checknumber(L, 1));
		lua_pushboolean(L, HostOf(L).SeekSong(seconds));
		return 1;
	}

	// --- game.objects ---

	constexpr const char* kObjectGroup = "rsmods.objects";

	const std::string& KindArgument(lua_State* L) {
		return *static_cast<const std::string*>(luaL_checkudata(L, 1, kObjectGroup));
	}

	float NumberArgument(lua_State* L, int index) {
		const auto number = static_cast<float>(luaL_checknumber(L, index));
		luaL_argcheck(L, std::isfinite(number), index, "a finite number expected");
		return number;
	}

	int Change(lua_State* L, RSObjectSetting setting, const std::array<float, 3>& amount) {
		lua_pushboolean(L, HostOf(L).ChangeObjects(KindArgument(L), setting, amount));
		return 1;
	}

	// group:resize(times)
	int Resize(lua_State* L) {
		const float times = NumberArgument(L, 2);
		luaL_argcheck(L, times >= 0, 2, "a size of 0 or more expected");
		return Change(L, RSObjectSize, { times });
	}

	// group:hide()
	int Hide(lua_State* L) {
		return Change(L, RSObjectSize, { 0 });
	}

	// group:rotate(x, y, z)
	int Rotate(lua_State* L) {
		return Change(L, RSObjectRotation, { NumberArgument(L, 2), NumberArgument(L, 3), NumberArgument(L, 4) });
	}

	// group:move(x, y, z)
	int Move(lua_State* L) {
		return Change(L, RSObjectPosition, { NumberArgument(L, 2), NumberArgument(L, 3), NumberArgument(L, 4) });
	}

	// group:color(red, green, blue)
	int Color(lua_State* L) {
		return Change(L, RSObjectColor, { NumberArgument(L, 2), NumberArgument(L, 3), NumberArgument(L, 4) });
	}

	// group:ambient_color(red, green, blue)
	int AmbientColor(lua_State* L) {
		return Change(L, RSObjectAmbientColor, { NumberArgument(L, 2), NumberArgument(L, 3), NumberArgument(L, 4) });
	}

	// group:tint(red, green, blue)
	int Tint(lua_State* L) {
		return Change(L, RSObjectSurfaceColor, { NumberArgument(L, 2), NumberArgument(L, 3), NumberArgument(L, 4) });
	}

	// group:zoom(times)
	int Zoom(lua_State* L) {
		const float times = NumberArgument(L, 2);
		luaL_argcheck(L, times > 0, 2, "a zoom above 0 expected");
		return Change(L, RSObjectFieldOfView, { 1 / times });
	}

	int RestoreGroup(lua_State* L) {
		HostOf(L).RestoreObjects(KindArgument(L));
		return 0;
	}

	void SetField(lua_State* L, const char* name, const float (&values)[3]) {
		lua_createtable(L, 3, 0);
		for (int i = 0; i < 3; ++i) {
			lua_pushnumber(L, values[i]);
			lua_rawseti(L, -2, i + 1);
		}
		lua_setfield(L, -2, name);
	}

	// group:list(): nil until the game has been asked. What an object doesn't have stays nil.
	int ListGroup(lua_State* L) {
		const auto objects = HostOf(L).Objects(KindArgument(L));
		if (!objects) {
			lua_pushnil(L);
			return 1;
		}

		lua_newtable(L);
		for (std::size_t i = 0; i < objects->size(); ++i) {
			const RSObject& object = (*objects)[i];
			const auto has = [&](RSObjectSetting setting) { return (object.has >> setting & 1u) != 0; };
			lua_newtable(L);
			SetField(L, "kind", std::string_view(object.kind));
			if (has(RSObjectSize))
				SetField(L, "size", static_cast<double>(object.size));
			if (has(RSObjectPosition))
				SetField(L, "position", object.position);
			if (has(RSObjectColor))
				SetField(L, "color", object.color);
			if (has(RSObjectAmbientColor))
				SetField(L, "ambient_color", object.ambientColor);
			if (has(RSObjectRotation))
				SetField(L, "rotation", object.rotation);
			if (has(RSObjectSurfaceColor))
				SetField(L, "tint", object.surfaceColor);
			if (has(RSObjectFieldOfView))
				SetField(L, "field_of_view", static_cast<double>(object.fieldOfView));
			lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
		return 1;
	}

	int ForgetGroup(lua_State* L) {
		static_cast<std::string*>(luaL_checkudata(L, 1, kObjectGroup))->~basic_string();
		return 0;
	}

	// game.objects(kind): a group to change, such as "MeshGuitarNumber*".
	int ObjectsOf(lua_State* L) {
		const std::string_view kind = TextArgument(L, 1);
		luaL_argcheck(L, !kind.empty(), 1, "the name of a kind expected");
		new (lua_newuserdatauv(L, sizeof(std::string), 0)) std::string(kind);
		luaL_setmetatable(L, kObjectGroup);
		return 1;
	}

	void AddObjectGroups(lua_State* L) {
		const luaL_Reg methods[] = { { "resize", &Resize }, { "hide", &Hide }, { "tint", &Tint }, { "zoom", &Zoom }, { "move", &Move }, { "rotate", &Rotate }, { "color", &Color },
			{ "ambient_color", &AmbientColor }, { "restore", &RestoreGroup }, { "list", &ListGroup }, { nullptr, nullptr } };
		luaL_newmetatable(L, kObjectGroup);
		luaL_newlib(L, methods);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, &ForgetGroup);
		lua_setfield(L, -2, "__gc");
		// Out of the script's reach, so it can't call __gc itself.
		SetField(L, "__metatable", false);
		lua_pop(L, 1);
	}

	// --- screen ---

	// The last three arguments of a fade: seconds to get there, to stay and to come back.
	int Fade(lua_State* L, RSScreenEffect effect, const std::array<float, 3>& amount, int secondsAt) {
		constexpr float kLongest = 60;
		const std::array<float, 3> seconds{ NumberArgument(L, secondsAt), NumberArgument(L, secondsAt + 1),
			NumberArgument(L, secondsAt + 2) };
		for (int i = 0; i < 3; ++i)
			luaL_argcheck(L, seconds[i] >= 0, secondsAt + i, "0 seconds or more expected");
		luaL_argcheck(L, seconds[0] + seconds[1] + seconds[2] <= kLongest, secondsAt, "a fade may last 60 seconds at most");

		lua_pushboolean(L, HostOf(L).FadeScreen(effect, amount, seconds[0], seconds[1], seconds[2]));
		return 1;
	}

	// screen.saturation(amount, in, hold, out)
	int FadeSaturation(lua_State* L) {
		return Fade(L, RSScreenSaturation, { NumberArgument(L, 1) }, 2);
	}

	// screen.color(red, green, blue, in, hold, out)
	int FadeColor(lua_State* L) {
		return Fade(L, RSScreenColor, { NumberArgument(L, 1), NumberArgument(L, 2), NumberArgument(L, 3) }, 4);
	}

	int FastTick(lua_State* L) {
		HostOf(L).RequestFastTick();
		return 0;
	}

	// Lua runs __gc without the instruction limit, so a script can't have one.
	int SetMetatable(lua_State* L) {
		if (lua_istable(L, 2)) {
			lua_pushliteral(L, "__gc");
			const bool finalizer = lua_rawget(L, 2) != LUA_TNIL;
			if (finalizer)
				return luaL_error(L, "__gc isn't available to scripts");
			lua_pop(L, 1);
		}

		lua_settop(L, 2);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_insert(L, 1);
		lua_call(L, 2, 1);
		return 1;
	}

	// --- Setting up ---

	void OpenLibraries(lua_State* L) {
		const luaL_Reg libraries[] = {
			{ LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table },
			{ LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 },
		};
		for (const luaL_Reg& library : libraries) {
			luaL_requiref(L, library.name, library.func, 1);
			lua_pop(L, 1);
		}
	}

	// Files, and load, which would accept bytecode: Lua doesn't check that, so it could crash the game.
	void RemoveUnsafe(lua_State* L) {
		for (const char* name : { "dofile", "loadfile", "load", "collectgarbage" }) {
			lua_pushnil(L);
			lua_setglobal(L, name);
		}

		lua_getglobal(L, "setmetatable");
		lua_pushcclosure(L, &SetMetatable, 1);
		lua_setglobal(L, "setmetatable");
	}

	void AddFunctions(lua_State* L) {
		lua_register(L, "log", &Log);
		lua_register(L, "print", &Log);
		lua_register(L, "request_fast_tick", &FastTick);
		lua_register(L, "hotkey", &Hotkey);

		const luaL_Reg store[] = { { "get", &StoreGet }, { "set", &StoreSet }, { nullptr, nullptr } };
		luaL_newlib(L, store);
		lua_setglobal(L, "store");

		const luaL_Reg hud[] = { { "set", &HudSet }, { "clear", &HudClear }, { nullptr, nullptr } };
		luaL_newlib(L, hud);
		lua_setglobal(L, "hud");

		const luaL_Reg game[] = { { "state", &StateOf }, { "song", &SongOf }, { "time", &TimeOf }, { "seek", &Seek },
			{ "objects", &ObjectsOf }, { nullptr, nullptr } };
		luaL_newlib(L, game);
		lua_setglobal(L, "game");
		AddObjectGroups(L);

		const luaL_Reg screen[] = { { "saturation", &FadeSaturation }, { "color", &FadeColor }, { nullptr, nullptr } };
		luaL_newlib(L, screen);
		lua_setglobal(L, "screen");
	}

	void PushNote(lua_State* L, const RSNoteJudged& note) {
		lua_newtable(L);
		SetField(L, "player", static_cast<int>(note.player) + 1);
		SetField(L, "hit", note.hit != 0);
		SetField(L, "counted", note.counted != 0);
		SetField(L, "note_time", static_cast<double>(note.noteTime));

		// What a note doesn't have stays nil.
		if (note.hit)
			SetField(L, "hit_time", static_cast<double>(note.hitTime));
		if (note.string >= 0)
			SetField(L, "string", note.string);
		if (note.fret >= 0)
			SetField(L, "fret", note.fret);
		if (note.chord >= 0)
			SetField(L, "chord", note.chord);
	}

	// Past any metatable the script gave its globals. Leaves the function, or nothing when there is none.
	bool PushFunction(lua_State* L, const char* name) {
		lua_pushglobaltable(L);
		lua_pushstring(L, name);
		lua_rawget(L, -2);
		lua_remove(L, -2);
		if (lua_isfunction(L, -1))
			return true;

		lua_pop(L, 1);
		return false;
	}

	int RunBody(lua_State* L) {
		const auto& body = *static_cast<const std::function<void(lua_State*)>*>(lua_touserdata(L, 1));
		lua_settop(L, 0);
		body(L);
		return 0;
	}

	// Reads only what is already text: converting could fail again, outside any protection.
	std::string ErrorText(lua_State* L) {
		if (lua_type(L, -1) != LUA_TSTRING)
			return "an error that isn't text";

		std::size_t length = 0;
		const char* text = lua_tolstring(L, -1, &length);
		return { text, length };
	}

	std::string_view WithoutByteOrderMark(std::string_view source) {
		constexpr std::string_view kMark = "\xEF\xBB\xBF";
		return source.starts_with(kMark) ? source.substr(kMark.size()) : source;
	}
}

Script::Script(ScriptHost& host)
	: host_(host), lua_(lua_newstate(&Allocate, this)) {
	if (!lua_)
		return;

	static_assert(LUA_EXTRASPACE >= sizeof(ScriptHost*));
	ScriptHost* const pointer = &host_;
	std::memcpy(lua_getextraspace(lua_), &pointer, sizeof(pointer));
}

Script::~Script() {
	if (lua_)
		lua_close(lua_);
}

std::optional<std::string> Script::Load(const std::string& fileName, std::string_view source) {
	return Protected([&](lua_State* L) {
		OpenLibraries(L);
		RemoveUnsafe(L);
		AddFunctions(L);

		const std::string_view text = WithoutByteOrderMark(source);
		const std::string chunk = "@" + fileName;
		if (luaL_loadbufferx(L, text.data(), text.size(), chunk.c_str(), "t") != LUA_OK)
			lua_error(L);
		lua_call(L, 0, 0);
	});
}

std::optional<std::string> Script::Call(const char* name) {
	return Protected([&](lua_State* L) {
		if (PushFunction(L, name))
			lua_call(L, 0, 0);
	});
}

std::optional<std::string> Script::CallWithNote(const char* name, const RSNoteJudged& note) {
	return Protected([&](lua_State* L) {
		if (!PushFunction(L, name))
			return;

		PushNote(L, note);
		lua_call(L, 1, 0);
	});
}

std::optional<std::string> Script::CallHotkey(const std::string& name) {
	return Protected([&](lua_State* L) {
		luaL_getsubtable(L, LUA_REGISTRYINDEX, kHotkeys);
		if (lua_getfield(L, -1, name.c_str()) == LUA_TFUNCTION)
			lua_call(L, 0, 0);
	});
}

bool Script::Has(const char* name) {
	bool found = false;
	Protected([&](lua_State* L) { found = PushFunction(L, name); });
	return found;
}

// Everything that can allocate runs in here: an error outside a protected call would end the game.
std::optional<std::string> Script::Protected(const std::function<void(lua_State*)>& body) {
	if (!lua_)
		return "Lua couldn't start";

	instructionsLeft_ = kInstructionLimit;
	lua_sethook(lua_, &CountInstructions, LUA_MASKCOUNT, kInstructionStep);

	// Neither push allocates.
	lua_pushcfunction(lua_, &RunBody);
	lua_pushlightuserdata(lua_, const_cast<std::function<void(lua_State*)>*>(&body));
	const int status = lua_pcall(lua_, 1, 0, 0);

	std::optional<std::string> error;
	if (status != LUA_OK)
		error = ErrorText(lua_);
	else if (instructionsLeft_ <= 0)
		error = "ran for too long";
	lua_settop(lua_, 0);
	return error;
}

void* Script::Allocate(void* user, void* block, std::size_t oldSize, std::size_t newSize) {
	Script& script = *static_cast<Script*>(user);
	// For a new block, oldSize says what kind of object it is.
	const std::size_t replaced = block ? oldSize : 0;
	if (newSize == 0) {
		std::free(block);
		script.memoryUsed_ -= replaced;
		return nullptr;
	}

	const bool grows = newSize > replaced;
	if (grows && script.memoryUsed_ - replaced + newSize > kMemoryLimit)
		return nullptr;

	void* const moved = std::realloc(block, newSize);
	if (moved)
		script.memoryUsed_ += newSize - replaced;
	return moved;
}

void Script::CountInstructions(lua_State* L, lua_Debug* where) {
	void* user = nullptr;
	lua_getallocf(L, &user);
	Script& script = *static_cast<Script*>(user);

	script.instructionsLeft_ -= kInstructionStep;
	if (script.instructionsLeft_ > 0)
		return;

	// From here every instruction fails, so a pcall around the loop can't keep it going.
	lua_sethook(L, &CountInstructions, LUA_MASKCOUNT, 1);
	lua_getinfo(L, "Sl", where);
	luaL_error(L, "%s:%d: ran for too long", where->short_src, where->currentline);
}

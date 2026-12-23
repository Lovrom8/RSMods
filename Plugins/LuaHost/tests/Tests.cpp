// The Lua scripts run by RSMods' own plugin host, with a fake game behind it: notes, songs and ticks come from here.
#include "Framework/Framework.hpp"
#include "Framework/ObjectChanges.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/SettingsStore.hpp"
#include "LuaMod.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <thread>

using namespace Framework;
namespace fs = std::filesystem;

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host);

namespace {
	int failures = 0;
	const fs::path kPlugin = fs::temp_directory_path() / ("rsmods-lua-tests-" + std::to_string(std::random_device{}()));
	const fs::path kScripts = kPlugin / "scripts";
	const fs::path kStreakFile = kPlugin / "saves" / "note_streak.json";

#define CHECK(condition) Check((condition), #condition, __LINE__)
	void Check(bool passed, const char* what, int line) {
		std::printf("%s line %d: %s\n", passed ? "ok  " : "FAIL", line, what);
		failures += passed ? 0 : 1;
	}

	void Save(const std::string& name, const std::string& source) {
		const fs::path file = kScripts / name;
		const bool existed = fs::exists(file);
		const auto before = existed ? fs::last_write_time(file) : fs::file_time_type{};
		std::ofstream(file, std::ios::binary) << source;
		if (existed)
			fs::last_write_time(file, before + std::chrono::seconds(1));
	}

	std::string Line(const std::string& id, const std::string& owner = "") {
		std::string all;
		for (const HudElement& element : Hud().SnapshotVisible()) {
			const bool wanted = element.id == id && (owner.empty() || element.owner->Id() == owner);
			if (wanted)
				all += element.snapshot.text;
		}
		return all;
	}

	std::uint32_t LineColor(const std::string& id) {
		for (const HudElement& element : Hud().SnapshotVisible()) {
			if (element.id == id)
				return static_cast<std::uint32_t>(element.snapshot.colorHex);
		}
		return 0;
	}

	RSNoteJudged Note(bool hit, float noteTime, float hitTime) {
		return { sizeof(RSNoteJudged), 0, hit ? 1 : 0, 1, noteTime, hitTime, 2, 7, -1 };
	}

	void Tick(GamePhase phase, const std::vector<RSNoteJudged>& notes = {}) {
		PluginHost::PublishNotes(notes);
		Registry().Tick(phase);
	}

	struct FakeIni {
		std::map<std::string, std::string> entries;

		const char* GetValue(const char* section, const char* name, const char* def) const {
			const auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? it->second.c_str() : def;
		}

		long GetLongValue(const char* section, const char* name, long def) const {
			const auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? std::strtol(it->second.c_str(), nullptr, 10) : def;
		}
	};

	void Press(const char* key, GamePhase phase) {
		KeyEvent event;
		event.virtualKey = VirtualKeyFromName(key);
		event.edge = KeyEdge::Down;
		Inbox().PostKeyEvent(event);
		Inbox().WaitUntil(std::chrono::steady_clock::now());
		Registry().DispatchCommands(phase, true);
	}

	std::string Contents(const fs::path& file) {
		std::ifstream in(file, std::ios::binary);
		return { std::istreambuf_iterator<char>(in), {} };
	}

	void WaitForSaveCheck() {
		std::this_thread::sleep_for(std::chrono::milliseconds(550));
	}

	ModStatusKind StatusOf(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return status.kind;
		}
		return ModStatusKind::Registered;
	}

	// A host that only remembers, for running one script by itself.
	class Recorder final : public ScriptHost {
	public:
		std::string log;
		void Log(std::string_view text) override { log += std::string(text) + "\n"; }
		void SetHud(const std::string&, std::string_view, std::uint32_t, int) override {}
		void ClearHud(const std::string&) override {}
		std::optional<RSModsSdk::GameState> State() override { return std::nullopt; }
		std::optional<RSModsSdk::SongInfo> Song() override { return std::nullopt; }
		void RequestFastTick() override {}
		std::optional<float> SongTime() override { return std::nullopt; }
		bool SeekSong(float) override { return false; }

		std::string changes;
		std::optional<std::vector<RSObject>> objects;
		bool ChangeObjects(const std::string& kind, RSObjectSetting setting, const std::array<float, 3>& amount) override {
			changes += kind + " " + std::to_string(setting);
			for (const float number : amount)
				changes += " " + std::to_string(static_cast<int>(number));
			changes += ";";
			return true;
		}
		void RestoreObjects(const std::string& kind) override { changes += kind + " back;"; }
		std::optional<std::vector<RSObject>> Objects(const std::string&) override { return objects; }

		std::vector<RSScreenFade> fades;
		bool FadeScreen(RSScreenEffect effect, const std::array<float, 3>& amount, float in, float hold, float out) override {
			fades.push_back({ sizeof(RSScreenFade), effect, { amount[0], amount[1], amount[2] }, in, hold, out });
			return fades.size() == 1;
		}

		std::string hotkeys;
		SavedData saved;
		std::optional<std::string> AddHotkey(const std::string& name, const std::string& key, const std::string&) override {
			hotkeys += name + "=" + key + ";";
			return std::nullopt;
		}
		const nlohmann::json* Saved(const std::string& key) override { return saved.Get(key); }
		std::optional<std::string> Save(const std::string& key, nlohmann::json value) override {
			return saved.Set(key, std::move(value));
		}
	};

	struct Outcome {
		std::string error;
		std::string log;
	};

	Outcome RunAlone(const std::string& source) {
		Recorder host;
		Script script(host);
		const auto error = script.Load("t.lua", source);
		return { error.value_or(""), host.log };
	}

	bool Mentions(const std::string& text, std::string_view part) {
		return text.find(part) != std::string::npos;
	}

	void SandboxTests() {
		std::puts("-- sandbox");
		CHECK(RunAlone("print(io, os, package, require, debug, load, loadfile, dofile)").log == "nil\tnil\tnil\tnil\tnil\tnil\tnil\tnil\n");
		CHECK(Mentions(RunAlone("\x1bLuaT").error, "binary"));
		CHECK(Mentions(RunAlone("x = = 1").error, "t.lua:1:"));
		CHECK(Mentions(RunAlone("\nerror('mine')").error, "t.lua:2: mine"));
		CHECK(RunAlone("error({})").error == "an error that isn't text");
		CHECK(RunAlone("\xEF\xBB\xBFlog('marked')").log == "marked\n");
		CHECK(Mentions(RunAlone("setmetatable({}, { __gc = function() end })").error, "__gc"));
		CHECK(RunAlone("print(getmetatable(setmetatable({}, { __metatable = 'm' })))").log == "m\n");

		std::puts("-- runaway scripts");
		CHECK(Mentions(RunAlone("while true do end").error, "t.lua:1: ran for too long"));
		CHECK(Mentions(RunAlone("while true do pcall(function() while true do end end) end").error, "too long"));
		CHECK(Mentions(RunAlone("return pcall(function() while true do end end)").error, "too long"));
		CHECK(Mentions(RunAlone("while true do pcall(coroutine.wrap(function() while true do end end)) end").error, "too long"));
		CHECK(Mentions(RunAlone("local t = {} while true do t[#t + 1] = ('x'):rep(100000) .. #t end").error, "not enough memory"));
		CHECK(Mentions(RunAlone("('x'):rep(1 << 30)").error, "not enough memory"));
		// Endless recursion runs into the stack's limit or the memory's, whichever comes first.
		CHECK(!RunAlone("local function f() return f() + 1 end f()").error.empty());

		// Filling memory to the brim and going on must fail as an error too, not end the process.
		Recorder host;
		Script full(host);
		CHECK(!full.Load("t.lua", "kept = {} pcall(function() while true do kept[#kept + 1] = ('x'):rep(500) .. #kept end end) "
			"pcall(function() while true do kept[#kept + 1] = {} end end) function on_note(n) end"));
		for (int i = 0; i < 50; ++i)
			full.CallWithNote("on_note", Note(true, 1, 1));
		full.Call("absent");
		CHECK(true);

		const auto start = std::chrono::steady_clock::now();
		RunAlone("while true do end");
		const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
		std::printf("     a runaway loop is stopped after %lld ms\n", static_cast<long long>(took.count()));
		CHECK(took.count() < 250);
	}

	void SavedDataTests() {
		std::puts("-- saved data");
		CHECK(RunAlone("store.set('n', 5) store.set('f', 0.5) store.set('b', false) store.set('t', 'a\\0b') "
			"print(store.get('n'), math.type(store.get('n')), store.get('f'), store.get('b', true), #store.get('t'), store.get('x'), store.get('x', 7))").log
			== "5\tinteger\t0.5\tfalse\t3\tnil\t7\n");
		CHECK(RunAlone("store.set('n', 5) store.set('n', nil) print(store.get('n', 'gone'))").log == "gone\n");
		CHECK(Mentions(RunAlone("store.set('n', {})").error, "not a table"));
		CHECK(Mentions(RunAlone("store.set('n', 0/0)").error, "nan"));
		CHECK(Mentions(RunAlone("store.set('n', '\\xFF')").error, "UTF-8"));
		CHECK(Mentions(RunAlone("store.set('n', ('x'):rep(5000))").error, "too long"));
		CHECK(Mentions(RunAlone("for i = 1, 1001 do store.set('k' .. i, i) end").error, "1000"));

		const fs::path file = kPlugin / "saves" / "test.json";
		SavedData first;
		CHECK(!first.Open(file) && !first.Set("record", 41) && !first.Write());
		CHECK(!first.Set("record", 57) && !first.Write());
		SavedData second;
		CHECK(!second.Open(file) && *second.Get("record") == 57);

		std::ofstream(file) << "{ half";
		SavedData third;
		CHECK(third.Open(file).has_value() && !third.Get("record"));
		CHECK(fs::exists(file.string() + ".broken") && !fs::exists(file));
	}

	void ObjectTests() {
		std::puts("-- game.objects");
		Recorder host;
		Script script(host);
		CHECK(!script.Load("t.lua", "local n = game.objects('Num*') n:resize(3) n:move(1, 2, 3) n:color(4, 0, 0) "
			"n:ambient_color(0, 5, 0) n:rotate(0, 0, 45) n:tint(1, 0, 0) n:zoom(0.5) n:hide() n:restore() print(n:list(), getmetatable(n)) "
			"function show() local o = n:list()[1] print(#n:list(), o.kind, o.size, o.position[3], o.color) end"));
		CHECK(host.changes == "Num* 0 3 0 0;Num* 1 1 2 3;Num* 2 4 0 0;Num* 3 0 5 0;Num* 4 0 0 45;Num* 5 1 0 0;Num* 6 2 0 0;Num* 0 0 0 0;Num* back;");
		CHECK(host.log == "nil\tfalse\n");

		RSObject object{ sizeof(RSObject), 1u << RSObjectSize | 1u << RSObjectPosition, "Num1", 0.5f, { 1, 2, 9 }, {}, {}, {}, {}, 0 };
		host.objects = std::vector<RSObject>{ object, object };
		host.log.clear();
		CHECK(!script.Call("show") && host.log == "2\tNum1\t0.5\t9.0\tnil\n");

		CHECK(Mentions(RunAlone("game.objects('')").error, "name of a kind"));
		CHECK(Mentions(RunAlone("game.objects('a'):resize(-1)").error, "0 or more"));
		CHECK(Mentions(RunAlone("game.objects('a'):zoom(0)").error, "above 0"));
		CHECK(Mentions(RunAlone("game.objects('a'):move(1, 2)").error, "number expected"));
		CHECK(Mentions(RunAlone("game.objects('a'):color(0/0, 0, 0)").error, "finite"));
		CHECK(Mentions(RunAlone("local a = game.objects('a') a.resize('b', 2)").error, "rsmods.objects"));
	}

	void ScreenTests() {
		std::puts("-- screen");
		Recorder host;
		Script script(host);
		CHECK(!script.Load("t.lua", "print(screen.saturation(0, 1, 2, 3), screen.color(1, 0.5, 0, 0, 0, 4))"));
		CHECK(host.log == "true\tfalse\n" && host.fades.size() == 2);
		CHECK(host.fades[0].effect == RSScreenSaturation && host.fades[0].amount[0] == 0 && host.fades[0].out == 3);
		CHECK(host.fades[1].effect == RSScreenColor && host.fades[1].amount[1] == 0.5f && host.fades[1].out == 4);
		CHECK(Mentions(RunAlone("screen.saturation(0, 1, -2, 3)").error, "0 seconds or more"));
		CHECK(Mentions(RunAlone("screen.saturation(0, 50, 50, 3)").error, "60 seconds"));
		CHECK(Mentions(RunAlone("screen.color(1, 0, 0)").error, "number expected"));
	}

	// The game's objects, with their settings by kind.
	class FakeObjects final : public GameObjects {
	public:
		std::map<std::pair<std::string, ObjectSetting>, ObjectValue> values;

		bool List(std::vector<GameObject>& objects) override {
			std::int64_t id = 0;
			for (const auto& [key, value] : values) {
				GameObject object{ ++id, 0, {} };
				key.first.copy(object.kind.data(), object.kind.size() - 1);
				objects.push_back(object);
			}
			return true;
		}
		bool Exists(const Framework::GameObject&) override { return true; }
		int Parts(const Framework::GameObject&, Framework::ObjectSetting) override { return 1; }
		std::optional<ObjectValue> Read(const GameObject& object, ObjectSetting setting, int) override {
			const auto found = values.find({ object.kind.data(), setting });
			return found != values.end() ? std::optional(found->second) : std::nullopt;
		}
		bool Write(const GameObject& object, ObjectSetting setting, int, const ObjectValue& value) override {
			values[{ object.kind.data(), setting }] = value;
			return true;
		}
	};

	FakeObjects gameObjects;

	ObjectValue& NumberSize() {
		return gameObjects.values[{ "MeshGuitarNumber1", ObjectSetting::Size }];
	}

	ObjectValue& LightColor() {
		return gameObjects.values[{ "GRVenuePointLight", ObjectSetting::Color }];
	}

	void Frame() {
		static auto now = ObjectChanges::Clock::time_point{} + std::chrono::hours(1);
		now += std::chrono::seconds(1);
		Objects().Apply(gameObjects, now);
	}

	bool ObjectsChangeable() {
		return true;
	}

	std::optional<float> songTime;
	std::optional<float> soughtTo;
	bool learnASong = true;

	std::optional<float> ReadSongTime() {
		return songTime;
	}

	bool TakeSeek(float seconds) {
		if (learnASong)
			soughtTo = seconds;
		return learnASong;
	}

	bool ScoringHooked() {
		return true;
	}

	void HostTests() {
		std::puts("-- in the plugin host");
		Registry().InstantiatePending();
		CHECK(PluginHost::RunPluginMain(&RSModsPluginMain, "LuaHost", "RSMods test host", kPlugin.generic_string()));
		PluginHost::ProvideNotes({ &ScoringHooked });
		PluginHost::PlaybackAccess playback;
		playback.songTime = &ReadSongTime;
		playback.seekSong = &TakeSeek;
		PluginHost::ProvidePlayback(playback);
		PluginHost::ProvideObjects({ &ObjectsChangeable });
		NumberSize() = { 1.5f };
		LightColor() = { 1, 1, 1 };
		SettingValues().LoadDefaults();
		Commands().SetKeyResolver([](std::string_view setting) { return VirtualKeyFromName(SettingValues().Value(setting)); });
		FakeIni ini;
		ini.entries["Plugin.Lua-note_streak|forget_record"] = "VK_F5";
		SettingValues().Load(ini);
		CHECK(SettingValues().Value("Lua-note_streak_toggle") == "VK_F6");
		Registry().DispatchInitialize();
		CHECK(Registry().StatusSnapshot().size() == 9);

		PluginHost::PublishGame(PluginHost::GameReading{ RSModeScoreAttack, false, false, "MySong" },
			PluginHost::SongReading{ "MySong", RSPathLead, { -2, 0, 0, 0, 0, 0 }, 440.0f });
		Tick(GamePhase::Menu);
		Tick(GamePhase::Song);
		CHECK(Line("last") == "Lua: waiting for a note");
		CHECK(Line("info") == "score_attack MySong lead -2");

		Tick(GamePhase::Song, { Note(true, 10.0f, 10.01f), Note(true, 11.0f, 10.95f), Note(false, 12.0f, 0) });
		CHECK(Line("last") == "Missed");
		CHECK(Line("total") == "2 hit, 1 missed, average -20 ms");
		Tick(GamePhase::Song, { Note(true, 13.0f, 12.95f) });
		CHECK(Line("last") == "Early (-50 ms)");
		CHECK(Registry().Tick(GamePhase::Song));

		std::puts("-- note_streak.lua");
		CHECK(Line("streak") == "Streak: 1 (best 2, record 5)");
		RSNoteJudged uncounted = Note(false, 14.0f, 0);
		uncounted.counted = 0;
		RSNoteJudged playerTwo = Note(false, 14.0f, 0);
		playerTwo.player = 1;
		Tick(GamePhase::Song, { uncounted, playerTwo });
		CHECK(Line("streak") == "Streak: 1 (best 2, record 5)");
		Tick(GamePhase::Song, std::vector<RSNoteJudged>(9, Note(true, 15.0f, 15.0f)));
		CHECK(Line("streak") == "Streak: 10 (best 10, new record!)");
		CHECK(LineColor("streak") == 0xFFFFD040);
		Tick(GamePhase::Song, { Note(false, 16.0f, 0) });
		CHECK(Line("streak") == "Streak: 0 (best 10, new record!)");

		std::puts("-- hotkeys");
		Press("VK_F6", GamePhase::Song);
		CHECK(Line("streak").empty());
		Tick(GamePhase::Song, { Note(true, 17.0f, 17.0f) });
		CHECK(Line("streak").empty());
		Press("VK_F6", GamePhase::Song);
		CHECK(Line("streak") == "Streak: 1 (best 10, new record!)");

		std::puts("-- bookmark.lua");
		CHECK(Line("mark").empty());
		Press("VK_F8", GamePhase::Song);
		CHECK(!soughtTo && Line("mark").empty());
		songTime = 83.5f;
		Press("VK_F7", GamePhase::Song);
		CHECK(Line("mark") == "Mark at 1:23");
		songTime = 95.0f;
		Press("VK_F8", GamePhase::Song);
		CHECK(soughtTo == 81.5f);
		soughtTo.reset();
		songTime = 40.0f;
		Press("VK_F8", GamePhase::Song);
		CHECK(!soughtTo && Mentions(Line("mark"), "Can't jump"));
		songTime = 95.0f;
		learnASong = false;
		Press("VK_F8", GamePhase::Song);
		CHECK(!soughtTo && Mentions(Line("mark"), "Can't jump"));
		learnASong = true;
		Press("VK_F8", GamePhase::Song);
		CHECK(soughtTo == 81.5f && Line("mark") == "Mark at 1:23");
		songTime = 60.0f;
		Press("VK_F7", GamePhase::Menu);
		CHECK(Line("mark") == "Mark at 1:23");
		CHECK(Mentions(RunAlone("game.seek('here')").error, "number expected"));

		std::puts("-- big_fret_numbers.lua");
		Frame();
		CHECK(NumberSize()[0] == 3.0f);
		Press("VK_F4", GamePhase::Song);
		Frame();
		CHECK(NumberSize()[0] == 1.5f);
		Press("VK_F4", GamePhase::Song);
		Frame();
		CHECK(NumberSize()[0] == 3.0f);

		std::puts("-- miss_lights.lua");
		const ObjectValue white{ 1, 1, 1 }, red{ 4, 0, 0 }, green{ 0, 3, 0 };
		songTime = 100.0f;
		Tick(GamePhase::Song, { Note(false, 100.0f, 0) });
		Frame();
		CHECK(LightColor() == red);
		songTime = 100.7f;
		Tick(GamePhase::Song);
		Frame();
		CHECK(LightColor() == white);
		Tick(GamePhase::Song, std::vector<RSNoteJudged>(10, Note(true, 101.0f, 101.0f)));
		Frame();
		CHECK(LightColor() == green);

		std::puts("-- a script that fails, and is fixed");
		CHECK(Mentions(Line("error", "Lua-broken"), "broken.lua stopped: broken.lua:2:"));
		CHECK(Mentions(Line("error", "Lua-bad_key"), "F1 to F10"));
		CHECK(StatusOf("Lua-broken") == ModStatusKind::Active);
		CHECK(StatusOf("Lua-note_timing") == ModStatusKind::Active);
		Save("broken.lua", "function on_song_enter() hud.set('fixed', 'works now') end");
		WaitForSaveCheck();
		Tick(GamePhase::Song);
		CHECK(Line("error", "Lua-broken").empty());
		CHECK(Line("fixed") == "works now");

		std::puts("-- saving a running script");
		Save("info.lua", "hud.set('other', 'new version')");
		WaitForSaveCheck();
		Tick(GamePhase::Song);
		CHECK(Line("info").empty());
		CHECK(Line("other") == "new version");
		fs::remove(kScripts / "info.lua");
		WaitForSaveCheck();
		Tick(GamePhase::Song);
		CHECK(Line("other") == "new version");

		std::puts("-- a failing script gives the game back");
		const std::string numbersScript = Contents(kScripts / "big_fret_numbers.lua");
		Save("big_fret_numbers.lua", "game.objects('MeshGuitarNumber*'):resize(5)\nerror('mine')");
		WaitForSaveCheck();
		Tick(GamePhase::Song);
		Frame();
		CHECK(NumberSize()[0] == 1.5f);
		Save("big_fret_numbers.lua", numbersScript);
		fs::last_write_time(kScripts / "big_fret_numbers.lua", fs::last_write_time(kScripts / "big_fret_numbers.lua") + std::chrono::seconds(5));
		WaitForSaveCheck();
		Tick(GamePhase::Song);
		Frame();
		CHECK(NumberSize()[0] == 3.0f);

		Tick(GamePhase::Menu, { Note(false, 14.0f, 0) });
		Frame();
		CHECK(NumberSize()[0] == 1.5f && LightColor() == white);
		CHECK(Line("last").empty() && Line("total").empty() && Line("streak").empty());
		Tick(GamePhase::Song);
		CHECK(Mentions(Contents(kStreakFile), "\"record MySong lead\": 10"));
		CHECK(Line("streak") == "Streak: 0 (best 0, record 10)");
		Press("VK_F5", GamePhase::Song);
		CHECK(Line("streak") == "Streak: 0 (best 0)");
		Tick(GamePhase::Menu);
		CHECK(!Mentions(Contents(kStreakFile), "MySong"));
		Press("VK_F6", GamePhase::Menu);
		Press("VK_F6", GamePhase::Menu);
		CHECK(Line("streak").empty());

		CHECK(Mentions(Contents(kPlugin / "saves" / "bookmark.json"), "\"mark MySong\": 83.5"));

		std::puts("-- a hotkey added by a save");
		Save("weak_spots.lua", "hotkey('late', 'F8', 'Late', function() end)\nfunction on_tick() hotkey('x', 'F8', 'X', print) end");
		WaitForSaveCheck();
		Tick(GamePhase::Menu);
		CHECK(Mentions(Line("error", "Lua-weak_spots"), "while the script loads"));
		Registry().Shutdown();
	}
}

fs::path ScriptsFolder() {
	return kScripts;
}

int main(int, char** arguments) {
	fs::remove_all(kPlugin);
	fs::create_directories(kScripts);
	fs::create_directories(kStreakFile.parent_path());
	std::ofstream(kStreakFile) << "{ \"record MySong lead\": 5 }";
	for (const auto& example : fs::directory_iterator(arguments[1]))
		fs::copy_file(example.path(), kScripts / example.path().filename());
	Save("broken.lua", "function on_song_enter()\n  nothing.here = 1\nend");
	Save("info.lua", "function on_song_enter()\n local s, g = game.song(), game.state()\n"
		" hud.set('info', g.mode .. ' ' .. s.song_key .. ' ' .. s.path .. ' ' .. s.tuning[1])\nend");
	Save("bad_key.lua", "hotkey('go', 'F12', 'Go', function() end)");
	Save("not a plain name.lua", "error('must not run')");

	SandboxTests();
	SavedDataTests();
	ObjectTests();
	ScreenTests();
	HostTests();
	fs::remove_all(kPlugin);
	std::printf(failures ? "%d CHECKS FAILED\n" : "ALL LUA HOST TESTS PASSED\n", failures);
	return failures ? 1 : 0;
}

#include "LuaMod.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace {
	constexpr auto kSaveCheckInterval = std::chrono::milliseconds(500);
	constexpr std::uint32_t kErrorColor = 0xFF6060;
	constexpr std::size_t kLongestErrorOnScreen = 120;
	constexpr const char* kErrorLine = "error";

	std::string Utf8(const std::filesystem::path& path) {
		const std::u8string text = path.u8string();
		return { text.begin(), text.end() };
	}

	std::optional<std::string> ReadFile(const std::filesystem::path& file) {
		std::ifstream in(file, std::ios::binary);
		if (!in)
			return std::nullopt;

		return std::string(std::istreambuf_iterator<char>(in), {});
	}

	bool IsPlainName(const std::string& name) {
		const auto plain = [](char c) {
			const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
			return letter || (c >= '0' && c <= '9') || c == '_' || c == '-';
		};
		return !name.empty() && std::ranges::all_of(name, plain);
	}

	// The default as RSMods.ini stores it. Only letters, digits and F1 to F10: Windows, Steam and the game use many of the
	// others. The player may pick any key.
	std::optional<std::string> DefaultKey(const std::string& key) {
		const bool letterOrDigit = key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9'));
		if (key.empty() || letterOrDigit)
			return key;

		for (int number = 1; number <= 10; ++number) {
			if (key == "F" + std::to_string(number))
				return "VK_" + key;
		}
		return std::nullopt;
	}

	std::optional<std::string> HotkeyProblem(const std::string& name, const std::string& key) {
		if (!IsPlainName(name))
			return "a hotkey's name may hold only letters, digits, - and _";
		if (!DefaultKey(key))
			return "a hotkey's default is A to Z, 0 to 9, F1 to F10, or \"\" for none";
		return std::nullopt;
	}

	// Runs a script's first pass only to learn its hotkeys. Nothing it does reaches the game.
	class HotkeyCollector final : public ScriptHost {
	public:
		std::vector<DeclaredHotkey> hotkeys;

		std::optional<std::string> AddHotkey(const std::string& name, const std::string& key, const std::string& label) override {
			if (auto problem = HotkeyProblem(name, key))
				return problem;
			if (std::ranges::find(hotkeys, name, &DeclaredHotkey::name) == hotkeys.end())
				hotkeys.push_back({ name, *DefaultKey(key), label });
			return std::nullopt;
		}

		void Log(std::string_view) override {}
		void SetHud(const std::string&, std::string_view, std::uint32_t, int) override {}
		void ClearHud(const std::string&) override {}
		std::optional<RSModsSdk::GameState> State() override { return std::nullopt; }
		std::optional<RSModsSdk::SongInfo> Song() override { return std::nullopt; }
		void RequestFastTick() override {}
		std::optional<float> SongTime() override { return std::nullopt; }
		bool SeekSong(float) override { return false; }
		bool ChangeObjects(const std::string&, RSObjectSetting, const std::array<float, 3>&) override { return true; }
		void RestoreObjects(const std::string&) override {}
		std::optional<std::vector<RSObject>> Objects(const std::string&) override { return std::nullopt; }
		bool FadeScreen(RSScreenEffect, const std::array<float, 3>&, float, float, float) override { return true; }
		const nlohmann::json* Saved(const std::string&) override { return nullptr; }
		std::optional<std::string> Save(const std::string&, nlohmann::json) override { return std::nullopt; }
	};

	// A script that fails halfway keeps the hotkeys it had already asked for.
	std::vector<DeclaredHotkey> HotkeysOf(const std::filesystem::path& file) {
		const auto source = ReadFile(file);
		if (!source)
			return {};

		HotkeyCollector collector;
		Script script(collector);
		script.Load(Utf8(file.filename()), *source);
		return std::move(collector.hotkeys);
	}
}

// Lets the script reach the host while one of the mod's hooks runs.
class LuaMod::ContextScope {
public:
	ContextScope(LuaMod& mod, const RSModsSdk::Context& ctx)
		: mod_(mod) {
		mod_.ctx_ = &ctx;
	}

	~ContextScope() { mod_.ctx_ = nullptr; }

	ContextScope(const ContextScope&) = delete;
	ContextScope& operator=(const ContextScope&) = delete;

private:
	LuaMod& mod_;
};

LuaMod::LuaMod(std::filesystem::path file)
	: file_(std::move(file)), fileName_(Utf8(file_.filename())), id_("Lua-" + Utf8(file_.stem())), hotkeys_(HotkeysOf(file_)) {}

std::string LuaMod::SettingKeyOf(const DeclaredHotkey& hotkey) const {
	return id_ + "_" + hotkey.name;
}

RSModsSdk::SettingDefs LuaMod::Settings() const {
	RSModsSdk::SettingDefs settings;
	for (const DeclaredHotkey& hotkey : hotkeys_)
		settings.push_back(Framework::KeyBind(SettingKeyOf(hotkey), hotkey.label, hotkey.key).Ini("Plugin." + id_, hotkey.name));

	return settings;
}

void LuaMod::OnInitialize(RSModsSdk::Context& ctx) {
	const bool following = ctx.OnNoteJudged([this](RSModsSdk::Context& c, const RSNoteJudged& note) {
		const ContextScope scope(*this, c);
		OnNote(note);
	});
	if (!following)
		ctx.Log("Notes can't be followed on this game, so on_note won't run", RSLogWarning);

	const ContextScope scope(*this, ctx);
	WarnOf(saved_.Open(ctx.Folder() / "saves" / (Utf8(file_.stem()) + ".json")));
	for (const DeclaredHotkey& hotkey : hotkeys_)
		BindHotkey(ctx, hotkey);
}

void LuaMod::BindHotkey(RSModsSdk::Context& ctx, const DeclaredHotkey& hotkey) {
	const bool bound = ctx.BindKey(SettingKeyOf(hotkey), [this, name = hotkey.name](RSModsSdk::Context& c) {
		const ContextScope scope(*this, c);
		if (script_)
			StopOn(script_->CallHotkey(name));
	});
	if (!bound)
		ctx.Log("The hotkey " + hotkey.name + " can't be used", RSLogWarning);
}

void LuaMod::OnEnabled(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	Start();
}

void LuaMod::OnDisabled(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	WarnOf(saved_.Write());
	script_.reset();
	lines_.clear();
}

void LuaMod::OnTick(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	ReloadIfSaved();
	Run("on_tick");
	WarnOf(saved_.WriteIfDue());
}

void LuaMod::OnSongEnter(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	inSong_ = true;
	Run("on_song_enter");
}

void LuaMod::OnSongTick(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	Run("on_song_tick");

	// So a note reaches the script soon after it is played.
	if (script_ && followsNotes_)
		ctx.RequestFastTick();
}

void LuaMod::OnSongExit(RSModsSdk::Context& ctx) {
	const ContextScope scope(*this, ctx);
	inSong_ = false;
	Run("on_song_exit");
	WarnOf(saved_.Write());
}

void LuaMod::Start() {
	std::error_code failed;
	savedAt_ = std::filesystem::last_write_time(file_, failed);

	const auto source = ReadFile(file_);
	if (!source) {
		StopOn("can't read " + fileName_);
		return;
	}

	script_ = std::make_unique<Script>(static_cast<ScriptHost&>(*this));
	loading_ = true;
	const auto error = script_->Load(fileName_, *source);
	loading_ = false;
	StopOn(error);
	if (!script_)
		return;

	followsNotes_ = script_->Has("on_note");
	Log("Running " + fileName_);
	if (inSong_)
		Run("on_song_enter");
}

void LuaMod::ReloadIfSaved() {
	const auto now = Clock::now();
	if (now < nextCheck_)
		return;

	nextCheck_ = now + kSaveCheckInterval;
	std::error_code failed;
	const auto savedAt = std::filesystem::last_write_time(file_, failed);
	if (failed || savedAt == savedAt_)
		return;

	script_.reset();
	UndoEverything();
	Start();
}

void LuaMod::Run(const char* function) {
	if (script_)
		StopOn(script_->Call(function));
}

void LuaMod::OnNote(const RSNoteJudged& note) {
	if (script_ && followsNotes_)
		StopOn(script_->CallWithNote("on_note", note));
}

void LuaMod::StopOn(const std::optional<std::string>& error) {
	if (!error)
		return;

	script_.reset();
	UndoEverything();
	ctx_->Log(fileName_ + " stopped: " + *error, RSLogError);
	SetHud(kErrorLine, (fileName_ + " stopped: " + *error).substr(0, kLongestErrorOnScreen), kErrorColor, 0);
}

void LuaMod::WarnOf(const std::optional<std::string>& problem) {
	if (problem)
		ctx_->Log(fileName_ + ": " + *problem, RSLogWarning);
}

// What the script put on screen or changed in the game.
void LuaMod::UndoEverything() {
	for (const std::string& id : std::set<std::string>(lines_))
		ClearHud(id);
	ctx_->RestoreObjects();
}

void LuaMod::Log(std::string_view text) {
	ctx_->Log(text);
}

void LuaMod::SetHud(const std::string& id, std::string_view text, std::uint32_t colorRgb, int order) {
	lines_.insert(id);
	ctx_->SetHud(id, { .anchor = RSHudTopLeft, .text = text, .order = order, .colorArgb = 0xFF000000 | colorRgb });
}

void LuaMod::ClearHud(const std::string& id) {
	if (lines_.erase(id) != 0)
		ctx_->SetHud(id, { .anchor = RSHudTopLeft, .text = " ", .visible = false });
}

std::optional<RSModsSdk::GameState> LuaMod::State() {
	return ctx_->State();
}

std::optional<RSModsSdk::SongInfo> LuaMod::Song() {
	return ctx_->Song();
}

void LuaMod::RequestFastTick() {
	ctx_->RequestFastTick();
}

std::optional<float> LuaMod::SongTime() {
	return ctx_->SongTime();
}

bool LuaMod::SeekSong(float seconds) {
	return ctx_->SeekSong(seconds);
}

bool LuaMod::ChangeObjects(const std::string& kind, RSObjectSetting setting, const std::array<float, 3>& amount) {
	const bool changed = ctx_->ChangeObjects(kind, setting, amount);
	if (!changed && !warnedOfObjects_) {
		warnedOfObjects_ = true;
		WarnOf("things in the game can't be changed here; RSMods_debug.txt says why under GAME OBJECTS");
	}
	return changed;
}

void LuaMod::RestoreObjects(const std::string& kind) {
	ctx_->RestoreObjects(kind);
}

std::optional<std::vector<RSObject>> LuaMod::Objects(const std::string& kind) {
	return ctx_->Objects(kind);
}

bool LuaMod::FadeScreen(RSScreenEffect effect, const std::array<float, 3>& amount, float in, float hold, float out) {
	return ctx_->FadeScreen(effect, amount, in, hold, out);
}

std::optional<std::string> LuaMod::AddHotkey(const std::string& name, const std::string& key, const std::string&) {
	if (!loading_)
		return "hotkey can only be called while the script loads, outside any function";
	if (auto problem = HotkeyProblem(name, key))
		return problem;

	if (std::ranges::find(hotkeys_, name, &DeclaredHotkey::name) == hotkeys_.end())
		ctx_->Log(fileName_ + ": the new hotkey " + name + " works after the game restarts", RSLogWarning);
	return std::nullopt;
}

const nlohmann::json* LuaMod::Saved(const std::string& key) {
	return saved_.Get(key);
}

std::optional<std::string> LuaMod::Save(const std::string& key, nlohmann::json value) {
	return saved_.Set(key, std::move(value));
}

std::vector<std::filesystem::path> ScriptsIn(const std::filesystem::path& folder) {
	std::vector<std::filesystem::path> scripts;
	std::error_code failed;
	for (const auto& entry : std::filesystem::directory_iterator(folder, failed)) {
		const bool isScript = entry.path().extension() == ".lua";
		if (isScript && IsPlainName(Utf8(entry.path().stem())))
			scripts.push_back(entry.path());
	}

	std::ranges::sort(scripts);
	return scripts;
}

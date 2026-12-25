#include "PluginHost.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#include "../Log.hpp"
#include "../Plugin/include/RSModsMods.h"
#include "../Plugin/include/RSModsSettings.h"
#include "../Plugin/include/RSModsCommands.h"
#include "../Plugin/include/RSModsHud.h"
#include "../Plugin/include/RSModsAudio.h"
#include "../Plugin/include/RSModsImGui.h"
#include "../Plugin/include/RSModsGame.h"
#include "../Plugin/include/RSModsChart.h"
#include "../Plugin/include/RSModsDetection.h"
#include "../Plugin/include/RSModsDevices.h"
#include "../Plugin/include/RSModsDraw.h"
#include "../Plugin/include/RSModsFeatures.h"
#include "../Plugin/include/RSModsShared.h"
#include "../Plugin/include/RSModsHooks.h"
#include "../Plugin/include/RSModsMemory.h"
#include "../Plugin/include/RSModsNotes.h"
#include "../Plugin/include/RSModsObjects.h"
#include "../Plugin/include/RSModsPatch.h"
#include "../Plugin/include/RSModsPlayback.h"
#include "../Plugin/include/RSModsScreen.h"
// Every build of the host checks the layout plugins are built against; the DLL's Win32 build checks the offsets.
#include "../Plugin/Tests/AbiLayout.h"
#include "AudioInput.hpp"
#include "CrashGuard.hpp"
#include "DetectionReference.hpp"
#include "GameMemory.hpp"
#include "InputCapture.hpp"
#include "KeyNames.hpp"
#include "ModContext.hpp"
#include "ModRegistry.hpp"
#include "ObjectChanges.hpp"
#include "PatchGroups.hpp"
#include "PlaybackChain.hpp"
#include "RefusedCalls.hpp"
#include "ScreenFades.hpp"
#include "SettingJson.hpp"
#include "SettingsStore.hpp"

namespace Framework::PluginHost {
	namespace {
		// The plugin whose RSModsPluginMain is running, the only time registerMod is allowed. MainThread only.
		std::optional<std::string> g_loadingPlugin;
		std::string g_loadingFolder;
		PluginRun* g_loadingRun = nullptr;
		bool g_loadingBuiltIn = false;
		// The plugin mod inside OnInitialize, the only hook that may bind keys, processors, menus and fonts.
		const IMod* g_initializing = nullptr;
		// The plugin mod inside OnEnabled, which may already patch though it isn't Active yet.
		const IMod* g_enabling = nullptr;
		// The plugin mod inside OnDisabled or OnShutdown. The host has taken back what it held by then, so it may take nothing
		// more.
		const IMod* g_leaving = nullptr;
		ImGuiAccess g_imgui;
		SettingsAccess g_settings;
		std::string g_hostVersion;

		std::string_view View(RSStr text) {
			return text.ptr ? std::string_view(text.ptr, text.len) : std::string_view();
		}

		// A plugin's RSCtx is the ModContext the registry passed to the hook, valid only during that call.
		ModContext& FromCtx(RSCtx ctx) {
			return *reinterpret_cast<ModContext*>(ctx);
		}

		RSCtx ToCtx(const ModContext& ctx) {
			return reinterpret_cast<RSCtx>(const_cast<ModContext*>(&ctx));
		}

		// Whether `mod` may take something the host takes back when it stops being Active.
		bool IsRunning(const IMod* mod) {
			return mod != g_leaving && Registry().IsOwnerAvailable(mod);
		}

		// The same for what a mod may already take in its OnEnabled.
		bool MayChangeGame(const IMod* mod) {
			return mod && (mod == g_enabling || IsRunning(mod));
		}

		// RSErr from a plugin becomes the throw the registry and its sub-registries already fault a mod for.
		class PluginFailure : public std::runtime_error {
		public:
			using std::runtime_error::runtime_error;
		};

		void ThrowIfFailed(RSResult result, std::string_view what) {
			if (result != RSOk)
				throw PluginFailure(std::string(what) + " returned RSErr");
		}

		// Nothing may throw back into a plugin: a C caller can't unwind it.
		template <typename Result, typename Body>
		Result Guarded(const char* what, Result failed, Body body) noexcept {
			try {
				return body();
			}
			catch (const std::exception& e) {
				LOG_ERROR("[Plugins] " << what << " failed: " << e.what() << std::endl);
			}
			catch (...) {
				LOG_ERROR("[Plugins] " << what << " failed with an unknown exception" << std::endl);
			}
			return failed;
		}

		// Fills a plugin's struct of `size` bytes, keeping that size. It may be shorter than ours, which leaves out our last
		// fields, or longer, and then the fields only the plugin knows become zero, as RSModsPlugin.h promises.
		template <typename Struct>
		void FillSized(const Struct& filled, std::uint32_t size, void* out) {
			const std::size_t known = (std::min)(static_cast<std::size_t>(size), sizeof(Struct));
			std::memcpy(out, &filled, known);
			std::memset(static_cast<char*>(out) + known, 0, size - known);
			std::memcpy(out, &size, sizeof(size));
		}

		// No struct gets near this size, so a larger one was never set.
		constexpr std::uint32_t kMaxStructSize = 64 * 1024;

		bool IsStructSize(std::uint32_t size) {
			return size >= sizeof(std::uint32_t) && size <= kMaxStructSize;
		}

		template <typename Struct>
		RSResult CopyOut(const Struct& filled, Struct* out) {
			if (!out || !IsStructSize(out->structSize))
				return RSErr;

			FillSized(filled, out->structSize, out);
			return RSOk;
		}

		// Fills up to `capacity` elements, which are as far apart as the first one's structSize says, and sets `count` to how
		// many there are.
		template <typename Element>
		RSResult CopyList(const std::vector<Element>& list, Element* elements, std::uint32_t capacity, std::uint32_t* count) {
			const bool described = capacity == 0 || (elements && IsStructSize(elements->structSize));
			if (!count || !described)
				return RSErr;

			const std::uint32_t stride = capacity != 0 ? elements->structSize : 0;
			const std::size_t filled = (std::min)(list.size(), static_cast<std::size_t>(capacity));
			auto* const start = reinterpret_cast<char*>(elements);
			for (std::size_t i = 0; i < filled; ++i)
				FillSized(list[i], stride, start + i * stride);

			*count = static_cast<std::uint32_t>(list.size());
			return RSOk;
		}

		// --- Which thread a call comes from ---

		// The thread that runs the plugins' RSModsPluginMain, every hook and the ticks.
		std::atomic<std::thread::id> g_mainThread{};
		RefusedCalls g_refusedCalls;

		// A string literal as a template argument.
		template <std::size_t Length>
		struct FunctionName {
			char text[Length]{};

			consteval FunctionName(const char (&name)[Length]) {
				std::copy_n(name, Length, text);
			}
		};

		template <FunctionName Name, auto Function>
		struct MainThreadOnly;

		// Stands in a table for a function that belongs to MainThread. On any other thread it answers RSErr, 0 or null and
		// does nothing else.
		template <FunctionName Name, typename Result, typename... Args, Result (RSCALL* Function)(Args...)>
		struct MainThreadOnly<Name, Function> {
			static Result RSCALL Call(Args... args) {
				if (std::this_thread::get_id() == g_mainThread.load())
					return Function(args...);

#if defined(_MSC_VER)
				g_refusedCalls.Add(Name.text, _ReturnAddress());
#else
				g_refusedCalls.Add(Name.text, __builtin_return_address(0));
#endif
				if constexpr (std::is_same_v<Result, RSResult>)
					return RSErr;
				else
					return Result();
			}
		};

		template <FunctionName Name, auto Function>
		constexpr auto OnMainThread = &MainThreadOnly<Name, Function>::Call;

		// --- rsmods.audio tap holders ---

		static_assert(RS_MAX_AUDIO_INPUTS == kMaxAudioInputs);

		// The plugin mod feeding each input. Written on MainThread and by the tap's own release; read on that input's audio
		// thread.
		struct TapHolder {
			std::atomic<const IMod*> mod{ nullptr };
			// Held while an input is let go of and closed. Never taken on an audio thread.
			std::mutex release;
		};

		std::array<TapHolder, kMaxAudioInputs> g_tapHolders;

		// Closes `input` only if `mod` holds it, so a mod can't close another's input. A release already under way on another
		// thread is through when this returns: it would close the input under whoever taps next.
		void ReleaseTapIfHeld(const IMod* mod, std::uint32_t input) {
			TapHolder& holder = g_tapHolders[input];
			const std::lock_guard lock(holder.release);

			const IMod* expected = mod;
			if (holder.mod.compare_exchange_strong(expected, nullptr))
				AudioInput().ReleaseTap(input);
		}

		void ReleaseTapsHeldBy(const IMod* mod) {
			for (std::uint32_t input = 0; input < kMaxAudioInputs; ++input)
				ReleaseTapIfHeld(mod, input);
		}

		// --- rsmods.detection holder ---

		static_assert(RS_DETECTION_PLAYERS == kDetectionPlayers);
		static_assert(RS_DETECTION_MAX_SHIFT == kMaxDetectionShift);

		// The mod whose shifts are set, so they go back to 0 when it stops being Active. MainThread only.
		const IMod* g_shiftHolder = nullptr;

		void ResetShiftsOf(const IMod* mod) {
			if (g_shiftHolder != mod)
				return;

			for (std::uint32_t player = 0; player < kDetectionPlayers; ++player)
				Detection().SetShift(player, 0);
			g_shiftHolder = nullptr;
		}

		// --- rsmods.playback holder ---

		PlaybackAccess g_playback;

		// The mod that paused the song, so the song goes on when it stops being Active. MainThread only.
		const IMod* g_songPauser = nullptr;

		void ResumeSongPausedBy(const IMod* mod) {
			if (g_songPauser != mod)
				return;

			g_songPauser = nullptr;
			g_playback.pauseSong(false);
		}

		// --- rsmods.notes listeners ---

		NotesAccess g_notesAccess;

		struct NoteListener {
			const IMod* mod = nullptr;
			RSNoteJudgedFn listener = nullptr;
			void* user = nullptr;
		};

		// MainThread only. A mod's listeners are added while it initializes.
		std::vector<NoteListener> g_noteListeners;

		// This tick's notes. Each mod remembers the last batch it was given, since two of its hooks may deliver it.
		std::vector<RSNoteJudged> g_notes;
		std::uint32_t g_notesBatch = 0;

		// MainThread. Never cleared: the game reaches its main menu once.
		bool g_mainMenuReached = false;

		// --- rsmods.features holds ---

		// Every mod hears of it on the next tick, as of any settings change.
		void AnnounceSettingsChange() {
			Registry().EnqueueSettingsUpdate([] {});
		}

		void ReleaseHoldsOf(const IMod& mod) {
			if (SettingValues().ReleaseAll(mod.Id()))
				AnnounceSettingsChange();
		}

		// --- rsmods.shared values ---

		// By mod id, then name. MainThread.
		std::map<std::string, std::map<std::string, double, std::less<>>, std::less<>> g_sharedValues;

		// --- rsmods.devices ---

		constexpr const char* kDevicesFailure = " crashed or failed when the game asked for its sound devices";

		// Never freed: the game's thread may still be asking it after its mod let go.
		struct DeviceProvider {
			const IMod* mod = nullptr;
			RSDevicesFn fn = nullptr;
			void* user = nullptr;
			// Set by the game's thread, collected on MainThread.
			std::atomic<bool> failed{ false };
		};

		DevicesAccess g_devicesAccess;
		std::atomic<DeviceProvider*> g_deviceProvider{ nullptr };

		bool ProvidesDevices(const IMod& mod) {
			const DeviceProvider* provider = g_deviceProvider.load();
			return provider && provider->mod == &mod;
		}

		// Stops asking `mod`, and says whether its function had failed.
		bool StopProvidingDevices(const IMod& mod) {
			if (!ProvidesDevices(mod))
				return false;

			return g_deviceProvider.exchange(nullptr)->failed;
		}

		bool DevicesFailed(const IMod& mod) {
			return ProvidesDevices(mod) && g_deviceProvider.load()->failed;
		}

		// --- rsmods.patch and rsmods.hooks groups ---

		GameSites g_gameSites;
		PatchGroups g_patches(g_gameSites);
		// Never destroyed: the game's threads run through its hooks until the process ends.
		HookGroups& g_hooks = *new HookGroups(g_gameSites);

		// The registry tells the audio and render threads who is Active only once a tick ends, which is after OnDisabled.
		void StopCallbacksOf(const IMod* mod) {
			Playback().Deactivate(mod);
			AudioInput().Deactivate(mod);
			Draw().Deactivate(mod);
			Menus().Deactivate(mod);
		}

		// Marks `mod` as inside one of its hooks while the hook runs.
		class HookScope {
		public:
			HookScope(const IMod*& inHook, const IMod* mod)
				: inHook_(inHook) {
				inHook_ = mod;
			}

			~HookScope() {
				inHook_ = nullptr;
			}

			HookScope(const HookScope&) = delete;
			HookScope& operator=(const HookScope&) = delete;

		private:
			const IMod*& inHook_;
		};

		// One mod a plugin registered, driven by the registry like any in-tree mod.
		class PluginMod final : public IMod {
		public:
			PluginMod(const RSModDesc& desc, void* self, SettingDefs settings, std::string folder, PluginRun* run,
				bool builtIn)
				: desc_(desc), self_(self), id_(View(desc.id)), settings_(std::move(settings)), folder_(std::move(folder)),
				run_(run), builtIn_(builtIn) {
				for (std::uint32_t i = 0; i < desc.claimCount; ++i)
					claims_.emplace_back(View(desc.claims[i]));

				// They pointed into the plugin's memory, valid only during registerMod; the copies above replace them.
				desc_.id = {};
				desc_.claims = nullptr;
				desc_.claimCount = 0;
				desc_.settingsJson = {};
			}

			std::string_view Id() const override { return id_; }
			SettingDefs Settings() const override { return settings_; }
			int Priority() const override { return desc_.priority; }
			const std::string& Folder() const { return folder_; }
			PluginRun* Run() const { return run_; }
			// Whether it is one of RSMods' own.
			bool IsBuiltIn() const { return builtIn_; }

			std::vector<std::string_view> ClaimsExclusive() const override {
				return std::vector<std::string_view>(claims_.begin(), claims_.end());
			}

			bool Claims(std::string_view resource) const {
				return std::ranges::find(claims_, resource) != claims_.end();
			}

			// Any thread: the declarations never change.
			const SettingDef* FindSetting(std::string_view key) const {
				const auto found = std::ranges::find(settings_, key, &SettingDef::key);
				return found != settings_.end() ? &*found : nullptr;
			}

			bool IsEnabled(const ModContext& ctx) const override {
				if (!desc_.isEnabled)
					return true;

				const PluginRunScope running(run_, PluginStage::Running);
				const std::int32_t enabled = desc_.isEnabled(self_, ToCtx(ctx));
				if (enabled < 0)
					throw PluginFailure(id_ + "::isEnabled failed");

				return enabled != 0;
			}

			void OnInitialize(ModContext& ctx) override {
				const HookScope initializing(g_initializing, this);
				// A retried mod adds its listeners again.
				std::erase_if(g_noteListeners, [this](const NoteListener& entry) { return entry.mod == this; });
				Call(desc_.onInitialize, ctx, "onInitialize", PluginStage::Starting);
			}

			void OnShutdown(ModContext& ctx) override {
				const HookScope leaving(g_leaving, this);
				Call(desc_.onShutdown, ctx, "onShutdown");
			}

			void OnSettingsChanged(ModContext& ctx) override { Call(desc_.onSettingsChanged, ctx, "onSettingsChanged"); }

			// The registry doesn't call OnDisabled after a failed OnEnabled, so what that one patched, hooked, held or paused is
			// taken back here.
			void OnEnabled(ModContext& ctx) override {
				const HookScope enabling(g_enabling, this);
				toldMainMenu_ = false;
				try {
					Call(desc_.onEnabled, ctx, "onEnabled", PluginStage::Starting);
				}
				catch (...) {
					ResumeSongPausedBy(this);
					g_hooks.RemoveAll(*this);
					g_patches.RevertAll(*this);
					ReleaseHoldsOf(*this);
					g_sharedValues.erase(id_);
					StopProvidingDevices(*this);
					throw;
				}
			}

			// Callbacks, a tap, a shift, a pause, held features, shared values, hooks and patches stop with their mod, as its
			// HUD lines do, before the plugin's own hook runs. A patch that can't be taken out faults the mod, and so does a
			// hook that failed since the last tick.
			void OnDisabled(ModContext& ctx) override {
				const HookScope leaving(g_leaving, this);
				StopCallbacksOf(this);
				ReleaseTapsHeldBy(this);
				ResetShiftsOf(this);
				ResumeSongPausedBy(this);
				ReleaseHoldsOf(*this);
				g_sharedValues.erase(id_);
				const bool devicesFailed = StopProvidingDevices(*this);
				const auto hookFailure = g_hooks.TakeFailure(*this);
				g_hooks.RemoveAll(*this);
				const bool patchesReverted = g_patches.RevertAll(*this);

				Call(desc_.onDisabled, ctx, "onDisabled");
				if (!patchesReverted)
					throw PluginFailure(id_ + " left a patch in the game that couldn't be reverted");
				if (hookFailure)
					throw PluginFailure(id_ + "'s " + *hookFailure);
				if (devicesFailed)
					throw PluginFailure(id_ + kDevicesFailure);
			}

			// A hook that failed has already stopped running. Its mod faults here, since it failed on a thread of the game's.
			void OnTick(ModContext& ctx) override {
				if (const auto failure = g_hooks.TakeFailure(*this))
					throw PluginFailure(id_ + "'s " + *failure);
				if (DevicesFailed(*this))
					throw PluginFailure(id_ + kDevicesFailure);

				DeliverNotes(ctx);
				if (g_mainMenuReached && !std::exchange(toldMainMenu_, true))
					Call(desc_.onMainMenu, ctx, "onMainMenu");
				Call(desc_.onTick, ctx, "onTick");
			}

			void OnMenuTick(ModContext& ctx) override { Call(desc_.onMenuTick, ctx, "onMenuTick"); }
			void OnSongEnter(ModContext& ctx) override { Call(desc_.onSongEnter, ctx, "onSongEnter"); }
			void OnSongTick(ModContext& ctx) override { Call(desc_.onSongTick, ctx, "onSongTick"); }

			// The registry reports a song's end before it ticks, and the song's last notes belong before both. A pause ends with
			// its song.
			void OnSongExit(ModContext& ctx) override {
				DeliverNotes(ctx);
				ResumeSongPausedBy(this);
				Call(desc_.onSongExit, ctx, "onSongExit");
			}

		private:
			void Call(RSHookFn hook, ModContext& ctx, const char* name, PluginStage stage = PluginStage::Running) const {
				if (!hook)
					return;

				const PluginRunScope running(run_, stage);
				ThrowIfFailed(hook(self_, ToCtx(ctx)), id_ + "::" + name);
			}

			void DeliverNotes(ModContext& ctx) {
				if (deliveredNotes_ == g_notesBatch)
					return;

				// Marked first, so a listener that fails isn't given the same notes again.
				deliveredNotes_ = g_notesBatch;
				const PluginRunScope running(run_, PluginStage::Running);
				for (const RSNoteJudged& note : g_notes) {
					for (const NoteListener& entry : g_noteListeners) {
						if (entry.mod == this)
							ThrowIfFailed(entry.listener(entry.user, ToCtx(ctx), &note), id_ + "'s note listener");
					}
				}
			}

			RSModDesc desc_;
			bool toldMainMenu_ = false;
			void* self_;
			std::string id_;
			std::vector<std::string> claims_;
			SettingDefs settings_;
			std::string folder_;
			PluginRun* run_;
			bool builtIn_;
			std::uint32_t deliveredNotes_ = 0;
		};

		// --- Settings declarations ---

		// What an older host doesn't know is ignored; listing it once per mod tells the plugin's author.
		void LogUnknownFields(std::string_view id, const nlohmann::json& items) {
			static const std::set<std::string, std::less<>> known = {
				"key", "ini", "type", "default", "label", "hint", "category", "min", "max", "scale", "choices",
				"choicesSource", "visibleWhen", "editor", "editedBy", "migratesFrom", "valueLabels", "heading",
				"entryTitle", "listedUnder"
			};

			std::set<std::string> unknown;
			for (const nlohmann::json& item : items) {
				for (const auto& [field, value] : item.items()) {
					if (!known.contains(field))
						unknown.insert(field);
				}
			}

			for (const std::string& field : unknown)
				LOG_WARNING("[Plugins] " << id << ": ignoring the setting field '" << field << "', which this RSMods doesn't know" << std::endl);
		}

		// Where RSMods.ini keeps a mod's settings.
		std::string OwnSection(std::string_view id) {
			return "Plugin." + std::string(id);
		}

		// Only core ships the GUI controls a named editor opens, so a plugin may name only its own setup program
		// ("exe:Setup.exe"), which the configurator starts from the plugin's folder.
		std::optional<SettingDef> ReadSetting(std::string_view id, const nlohmann::json& item) {
			SettingDef setting;
			try {
				setting = SettingFromDeclaration(item);
			}
			catch (const std::exception& e) {
				LOG_ERROR("[Plugins] " << id << ": a setting can't be read: " << e.what() << std::endl);
				return std::nullopt;
			}

			const bool setupProgram = setting.editor.starts_with("exe:");
			const bool coreEditor = !setting.editor.empty() && !setupProgram;
			if (coreEditor || !setting.editedBy.empty()) {
				LOG_ERROR("[Plugins] " << id << ": setting " << setting.key
					<< " names an editor other than its own setup program, which plugins can't" << std::endl);
				return std::nullopt;
			}

			const std::string heading = SettingJsonDetail::StringOrEmpty(item, "heading");
			if (!heading.empty() && !setting.heading)
				LOG_WARNING("[Plugins] " << id << ": ignoring the heading '" << heading << "' of setting " << setting.key
					<< ", which this RSMods doesn't know" << std::endl);

			return setting;
		}

		// Whether every setting is in its mod's own section, where it can't change another mod's. Logs how to move each other one.
		bool AreInOwnSection(std::string_view id, const SettingDefs& settings) {
			const std::string ownSection = OwnSection(id);
			bool allOwn = true;
			for (const SettingDef& setting : settings) {
				if (setting.ini.section == ownSection)
					continue;

				LOG_ERROR("[Plugins] " << id << ": the setting " << setting.key << " is in [" << setting.ini.section
					<< "], so the mod is left out. A plugin's settings belong in [" << ownSection << "]: add .Ini(\"" << ownSection
					<< "\", \"" << setting.ini.name << "\") to it" << std::endl);
				allOwn = false;
			}
			return allOwn;
		}

		// nullopt when the declarations are rejected, so the mod isn't registered.
		std::optional<SettingDefs> ReadSettings(std::string_view id, std::string_view text) {
			if (text.empty())
				return SettingDefs{};

			const nlohmann::json items = nlohmann::json::parse(text, nullptr, false);
			if (items.is_discarded() || !items.is_array()) {
				LOG_ERROR("[Plugins] " << id << ": the settings aren't a JSON array" << std::endl);
				return std::nullopt;
			}

			SettingDefs settings;
			for (const nlohmann::json& item : items) {
				std::optional<SettingDef> setting = ReadSetting(id, item);
				if (!setting)
					return std::nullopt;
				settings.push_back(std::move(*setting));
			}

			if (!g_loadingBuiltIn && !AreInOwnSection(id, settings))
				return std::nullopt;

			LogUnknownFields(id, items);
			return settings;
		}

		// --- rsmods.mods ---

		// Where RSModDesc ended in the first v1 headers.
		constexpr std::size_t kFirstModDescSize = offsetof(RSModDesc, onMainMenu);

		// The fields the plugin's headers had, the rest empty. Nullopt when even the first ones are missing.
		std::optional<RSModDesc> CompleteDesc(const RSModDesc* given) {
			if (!given || given->structSize < kFirstModDescSize)
				return std::nullopt;

			RSModDesc desc{};
			std::memcpy(&desc, given, std::min<std::size_t>(given->structSize, sizeof(desc)));
			return desc;
		}

		RSMod RSCALL RegisterMod(const RSModDesc* given, void* self) {
			return Guarded<RSMod>("registerMod", nullptr, [&]() -> RSMod {
				if (!g_loadingPlugin) {
					LOG_ERROR("[Plugins] registerMod outside RSModsPluginMain is ignored" << std::endl);
					return nullptr;
				}

				const auto desc = CompleteDesc(given);
				if (!desc || desc->id.len == 0) {
					LOG_ERROR("[Plugins] " << *g_loadingPlugin << ": registerMod needs a full description with an id" << std::endl);
					return nullptr;
				}

				const std::string id(View(desc->id));
				if (!IsPlainId(id)) {
					LOG_ERROR("[Plugins] " << *g_loadingPlugin << ": the mod id '" << id
						<< "' isn't up to 64 letters, digits, _ and -, so the mod is left out" << std::endl);
					return nullptr;
				}
				if (desc->claimCount > 0 && !desc->claims) {
					LOG_ERROR("[Plugins] " << id << ": claimCount is " << desc->claimCount << ", but claims is NULL" << std::endl);
					return nullptr;
				}

				std::optional<SettingDefs> settings = ReadSettings(id, View(desc->settingsJson));
				if (!settings)
					return nullptr;

				auto mod = std::make_unique<PluginMod>(*desc, self, std::move(*settings), g_loadingFolder,
					g_loadingRun, g_loadingBuiltIn);
				PluginMod* handle = mod.get();
				if (!Registry().Register(std::move(mod)))
					return nullptr;

				LOG_INFO("[Plugins] " << *g_loadingPlugin << " registered " << id << std::endl);
				return reinterpret_cast<RSMod>(handle);
			});
		}

		void RSCALL LogAt(RSMod mod, RSLogLevel level, RSStr message) {
			Guarded("logAt", 0, [&] {
				const std::string_view name = mod ? reinterpret_cast<const PluginMod*>(mod)->Id() : std::string_view("plugin");
				switch (level) {
				case RSLogWarning:
					LOG_WARNING("[Plugin] " << name << ": " << View(message) << std::endl);
					break;
				case RSLogError:
					LOG_ERROR("[Plugin] " << name << ": " << View(message) << std::endl);
					break;
				default:
					LOG_INFO("[Plugin] " << name << ": " << View(message) << std::endl);
					break;
				}
				return 0;
			});
		}

		void RSCALL Log(RSMod mod, RSStr message) {
			LogAt(mod, RSLogInfo, message);
		}

		RSGamePhase RSCALL Phase(RSCtx ctx) {
			constexpr std::array<RSGamePhase, 3> phases = { RSPhaseLoading, RSPhaseMenu, RSPhaseSong };
			return phases[static_cast<std::size_t>(FromCtx(ctx).phase)];
		}

		void RSCALL RequestFastTick(RSCtx ctx) {
			FromCtx(ctx).RequestFastTick();
		}

		uint32_t RSCALL Folder(RSMod mod, char* buf, uint32_t cap) {
			if (!mod)
				return 0;

			const std::string& folder = reinterpret_cast<const PluginMod*>(mod)->Folder();
			if (buf)
				folder.copy(buf, cap);

			return static_cast<uint32_t>(folder.size());
		}

		// --- rsmods.settings ---

		int32_t RSCALL IsOn(RSCtx ctx, RSStr key) {
			return Guarded("settings.isOn", 0, [&] {
				return FromCtx(ctx).IsOn(View(key)) ? 1 : 0;
			});
		}

		int32_t RSCALL GetInt(RSCtx ctx, RSStr key) {
			return Guarded("settings.getInt", 0, [&] {
				return FromCtx(ctx).Int(View(key));
			});
		}

		uint32_t RSCALL GetString(RSCtx ctx, RSStr key, char* buf, uint32_t cap) {
			return Guarded<uint32_t>("settings.getString", 0, [&] {
				const SettingDef* setting = SettingsSchema().Find(View(key));
				const bool isInt = setting && setting->type == SettingType::Int;
				const std::string value = isInt ? std::to_string(FromCtx(ctx).Int(View(key))) : FromCtx(ctx).Value(View(key));
				if (buf)
					value.copy(buf, value.size() < cap ? value.size() : cap);

				return static_cast<uint32_t>(value.size());
			});
		}

		bool IsNumberFor(const SettingDef& setting, std::string_view value) {
			int number = 0;
			const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
			if (error != std::errc() || end != value.data() + value.size())
				return false;

			return (!setting.min || number >= *setting.min) && (!setting.max || number <= *setting.max);
		}

		// A switch is stored in the form its default has.
		bool IsSwitchValueFor(const SettingDef& setting, std::string_view value) {
			const bool numeric = setting.def == "0" || setting.def == "1";
			return numeric ? value == "0" || value == "1" : value == "on" || value == "off";
		}

		// Choices from a source, such as the installed fonts, are known only to the configurator.
		bool IsChoiceOf(const SettingDef& setting, std::string_view value) {
			return !setting.choicesSource.empty() || std::ranges::find(setting.choices, value) != setting.choices.end();
		}

		// The file keeps one line per value and loses spaces around it.
		bool FitsOnItsLine(std::string_view value) {
			if (value.find_first_of(std::string_view("\r\n\0", 3)) != std::string_view::npos)
				return false;

			const auto isSpace = [](char c) { return c == ' ' || c == '\t'; };
			return value.empty() || (!isSpace(value.front()) && !isSpace(value.back()));
		}

		// Why `value` can't be saved for `setting`, or nullptr when it can.
		const char* SaveRefusal(const SettingDef* setting, std::string_view value) {
			if (!setting)
				return "the mod didn't declare it";
			if (!g_settings.save)
				return "this host doesn't save settings";
			if (!FitsOnItsLine(value))
				return "the value isn't one line without spaces at its ends";

			switch (setting->type) {
			case SettingType::Bool:
				return IsSwitchValueFor(*setting, value) ? nullptr : "the value isn't on or off";
			case SettingType::Int:
				return IsNumberFor(*setting, value) ? nullptr : "the value isn't a whole number in its range";
			case SettingType::Enum:
				return IsChoiceOf(*setting, value) ? nullptr : "the value isn't one of its choices";
			case SettingType::Key:
				return VirtualKeyFromName(value) != 0 ? nullptr : "the value isn't a key's name";
			default:
				return nullptr;
			}
		}

		RSResult RSCALL SaveSetting(RSMod handle, RSStr key, RSStr value) {
			return Guarded("settings.save", RSErr, [&] {
				if (!handle) {
					LOG_ERROR("[Plugins] settings.save needs a mod" << std::endl);
					return RSErr;
				}

				const auto& mod = *reinterpret_cast<const PluginMod*>(handle);
				const SettingDef* setting = mod.FindSetting(View(key));
				if (const char* refusal = SaveRefusal(setting, View(value))) {
					LOG_ERROR("[Plugins] " << mod.Id() << " can't save " << View(key) << ": " << refusal << std::endl);
					return RSErr;
				}

				g_settings.save(*setting, std::string(View(value)));
				return RSOk;
			});
		}

		// --- rsmods.commands ---

		// Bindings, processors, menus and fonts come from onInitialize only, as for in-tree mods.
		bool InInitialize(RSCtx ctx, const char* what) {
			const bool initializing = ctx && g_initializing && FromCtx(ctx).currentMod == g_initializing;
			if (!initializing)
				LOG_ERROR("[Plugins] " << what << " is only allowed from onInitialize" << std::endl);
			return initializing;
		}

		// The run of the plugin that is binding, from its onInitialize.
		PluginRun* InitializingRun() {
			return static_cast<const PluginMod*>(g_initializing)->Run();
		}

		bool KnownAvailability(RSAvailability availability) {
			return availability == RSAvailActive || availability == RSAvailInitialized;
		}

		Availability ToAvailability(RSAvailability availability) {
			return availability == RSAvailInitialized ? Availability::Initialized : Availability::Active;
		}

		bool ValidBinding(RSCtx ctx, const RSKeyBinding* binding, const char* what) {
			const bool complete = binding && binding->structSize >= sizeof(RSKeyBinding) && binding->action;
			const bool knownEdge = complete && (binding->edge == RSEdgeDown || binding->edge == RSEdgeUp);
			const bool knownAvailability = complete && KnownAvailability(binding->availability);
			if (!knownEdge || !knownAvailability) {
				LOG_ERROR("[Plugins] " << what << " needs a full binding with an action and known enums" << std::endl);
				return false;
			}

			return InInitialize(ctx, what);
		}

		RSKeyEvent ToEvent(const KeyEvent& event) {
			RSKeyEvent converted{};
			converted.structSize = sizeof(converted);
			converted.virtualKey = event.virtualKey;
			converted.edge = event.edge == KeyEdge::Down ? RSEdgeDown : RSEdgeUp;
			converted.control = event.control ? 1 : 0;
			converted.shift = event.shift ? 1 : 0;
			converted.alt = event.alt ? 1 : 0;
			converted.repeat = event.repeat ? 1 : 0;
			return converted;
		}

		KeyAction ActionFor(const RSKeyBinding& binding) {
			return [action = binding.action, user = binding.user, run = InitializingRun()](ModContext& ctx, const KeyEvent& event) {
				const RSKeyEvent converted = ToEvent(event);
				const PluginRunScope running(run, PluginStage::Running);
				ThrowIfFailed(action(user, ToCtx(ctx), &converted), "A key action");
			};
		}

		KeyPredicate PredicateFor(const RSKeyBinding& binding) {
			if (!binding.predicate)
				return {};

			return [predicate = binding.predicate, user = binding.user, run = InitializingRun()](const ModContext& ctx,
				const KeyEvent& event) {
				const RSKeyEvent converted = ToEvent(event);
				const PluginRunScope running(run, PluginStage::Running);
				return predicate(user, ToCtx(ctx), &converted) != 0;
			};
		}

		KeyEdge ToEdge(RSKeyEdge edge) {
			return edge == RSEdgeUp ? KeyEdge::Up : KeyEdge::Down;
		}

		RSResult RSCALL BindSetting(RSCtx ctx, const RSKeyBinding* binding) {
			return Guarded("commands.bindSetting", RSErr, [&] {
				if (!ValidBinding(ctx, binding, "commands.bindSetting"))
					return RSErr;

				const bool bound = FromCtx(ctx).Commands().BindSetting(std::string(View(binding->keySetting)),
					ToEdge(binding->edge), ToAvailability(binding->availability), ActionFor(*binding), PredicateFor(*binding),
					std::string(View(binding->logMessage)));
				return bound ? RSOk : RSErr;
			});
		}

		RSResult RSCALL BindKey(RSCtx ctx, const RSKeyBinding* binding) {
			return Guarded("commands.bindKey", RSErr, [&] {
				if (!ValidBinding(ctx, binding, "commands.bindKey"))
					return RSErr;

				const bool bound = FromCtx(ctx).Commands().BindKey(std::string(View(binding->name)), binding->virtualKey,
					ToEdge(binding->edge), ToAvailability(binding->availability), ActionFor(*binding), PredicateFor(*binding),
					std::string(View(binding->logMessage)));
				return bound ? RSOk : RSErr;
			});
		}

		// --- rsmods.hud ---

		// Indexed by RSHudAnchor.
		constexpr std::array<HudAnchor, 7> kAnchors = {
			HudAnchor::TopLeft, HudAnchor::TopCenter, HudAnchor::TopRight, HudAnchor::TopTuning,
			HudAnchor::HighwayLeft, HudAnchor::MenuBanner, HudAnchor::BottomRight
		};

		RSResult RSCALL SetHud(RSCtx ctx, RSStr id, const RSHudText* snapshot) {
			return Guarded("hud.set", RSErr, [&] {
				const bool complete = snapshot && snapshot->structSize >= sizeof(RSHudText);
				const bool knownAnchor = complete && static_cast<std::size_t>(snapshot->anchor) < kAnchors.size();
				if (!knownAnchor) {
					LOG_ERROR("[Plugins] hud.set needs a full snapshot with a known anchor" << std::endl);
					return RSErr;
				}

				HudText text;
				text.visible = snapshot->visible != 0;
				text.text = std::string(View(snapshot->text));
				text.colorHex = static_cast<int>(snapshot->colorArgb);
				text.fontHeight = snapshot->fontHeight;

				const HudPlacement placement{ kAnchors[static_cast<std::size_t>(snapshot->anchor)], snapshot->order };
				FromCtx(ctx).Hud().Set(std::string(View(id)), placement, std::move(text));
				return RSOk;
			});
		}

		// --- rsmods.audio ---

		// The processor `owner` added with `vt` and `self`, made on the first call. A retried mod adds its own again. Never
		// freed: the audio threads may still run it while the game exits.
		template <typename Processor, typename Table>
		Processor& ProcessorFor(const IMod* owner, const Table& vt, void* self) {
			static auto& processors = *new std::vector<Processor*>();
			for (Processor* processor : processors) {
				if (processor->Is(owner, vt, self))
					return *processor;
			}

			return *processors.emplace_back(new Processor(owner, vt, self));
		}

		// Whether a plugin's audio function changed any sample, or nullopt when it failed.
		std::optional<bool> Edited(int32_t result) {
			if (result < 0)
				return std::nullopt;
			return result != RSAudioUnchanged;
		}

		// A plugin's processor in the input chain.
		class PluginInputProcessor final : public IInputProcessor {
		public:
			PluginInputProcessor(const IMod* owner, const RSInputProcessor& vt, void* self)
				: owner_(owner), vt_(vt), self_(self) {}

			bool Is(const IMod* owner, const RSInputProcessor& vt, const void* self) const {
				const bool sameFunctions = vt_.prepare == vt.prepare && vt_.process == vt.process
					&& vt_.latencyFrames == vt.latencyFrames;
				return owner_ == owner && self_ == self && sameFunctions;
			}

			void Prepare(std::uint32_t input, const CaptureFormat& format) override {
				const RSCaptureFormat converted{ sizeof(RSCaptureFormat), format.sampleRate, format.channelCount, format.maxFrames };
				ThrowIfFailed(vt_.prepare(self_, input, &converted), "An input processor's prepare");
			}

			bool Process(std::uint32_t input, float* const* channels, std::uint32_t channelCount, std::uint32_t frames,
				bool active) override {
				return TryProcess(input, channels, channelCount, frames, active).value_or(false);
			}

			std::optional<bool> TryProcess(std::uint32_t input, float* const* channels, std::uint32_t channelCount,
				std::uint32_t frames, bool active) override {
				return Edited(vt_.process(self_, input, channels, channelCount, frames, active ? 1 : 0));
			}

			std::uint32_t GetLatencyFrames(std::uint32_t input) const override {
				return vt_.latencyFrames(self_, input);
			}

		private:
			const IMod* owner_;
			RSInputProcessor vt_;
			void* self_;
		};

		RSResult RSCALL AddProcessor(RSCtx ctx, const RSInputProcessor* vt, void* self, int32_t order) {
			return Guarded("audio.addProcessor", RSErr, [&] {
				const bool complete = vt && vt->structSize >= sizeof(RSInputProcessor) && vt->prepare && vt->process
					&& vt->latencyFrames;
				if (!complete) {
					LOG_ERROR("[Plugins] audio.addProcessor needs a full processor table" << std::endl);
					return RSErr;
				}
				if (!InInitialize(ctx, "audio.addProcessor"))
					return RSErr;

				auto& processor = ProcessorFor<PluginInputProcessor>(g_initializing, *vt, self);
				return FromCtx(ctx).Audio().AddInputProcessor(processor, order) ? RSOk : RSErr;
			});
		}

		int32_t RSCALL TapLive(int32_t input) {
			return Guarded("audio.tapLive", 0, [&] {
				const bool live = input < 0 ? AudioInput().TapLive() : AudioInput().TapLive(static_cast<std::uint32_t>(input));
				return live ? 1 : 0;
			});
		}

		// Why `mod` may not prepare `input`, or nullptr when it may.
		const char* TapRefusal(const PluginMod& mod, std::uint32_t input) {
			if (!mod.Claims(kInputTapClaim))
				return "it doesn't claim audio-input-tap";
			if (!IsRunning(&mod))
				return "it isn't Active";

			const IMod* holder = g_tapHolders[input].mod.load();
			if (holder && holder != &mod)
				return "another mod holds the input";

			return nullptr;
		}

		RSResult RSCALL PrepareTap(RSMod handle, uint32_t input, const RSCaptureFormat* fmt, uint32_t* latencyFrames) {
			return Guarded("audio.prepareTap", RSErr, [&] {
				const auto* mod = reinterpret_cast<const PluginMod*>(handle);
				const bool complete = mod && fmt && fmt->structSize >= sizeof(RSCaptureFormat) && latencyFrames;
				if (!complete || input >= kMaxAudioInputs) {
					LOG_ERROR("[Plugins] audio.prepareTap needs a mod, an input below " << kMaxAudioInputs
						<< ", a full format and somewhere for the latency" << std::endl);
					return RSErr;
				}

				if (const char* refusal = TapRefusal(*mod, input)) {
					LOG_ERROR("[Plugins] " << mod->Id() << " can't tap input " << input << ": " << refusal << std::endl);
					return RSErr;
				}

				// The holder is cleared until the stream has prepared, so a failure leaves the input to nobody.
				g_tapHolders[input].mod.store(nullptr);
				const CaptureFormat format{ fmt->sampleRate, fmt->channelCount, fmt->maxFrames };
				const std::uint32_t latency = AudioInput().PrepareTap(input, format);
				if (!AudioInput().TapLive(input)) {
					AudioInput().ReleaseTap(input);
					return RSErr;
				}

				g_tapHolders[input].mod.store(mod);
				*latencyFrames = latency;
				return RSOk;
			});
		}

		// No Guarded: it would log, and nothing here throws.
		int32_t RSCALL ProcessTap(RSMod handle, uint32_t input, float* const* channels, uint32_t channelCount,
			uint32_t frames) {
			if (input >= kMaxAudioInputs)
				return 0;

			const bool held = handle && g_tapHolders[input].mod.load() == reinterpret_cast<const PluginMod*>(handle);
			return held && AudioInput().ProcessTap(input, channels, channelCount, frames) ? 1 : 0;
		}

		void RSCALL ReleaseTap(RSMod handle, uint32_t input) {
			Guarded("audio.releaseTap", 0, [&] {
				if (handle && input < kMaxAudioInputs)
					ReleaseTapIfHeld(reinterpret_cast<const PluginMod*>(handle), input);
				return 0;
			});
		}

		// --- rsmods.detection ---

		constexpr std::string_view kTuningClaim = "tuning-controller";

		DetectionAccess g_detection;
		bool g_builderHooked = false;

		// The hook goes in on the first shift, so a game nobody shifts is never patched.
		bool HookBuilder() {
			if (!g_builderHooked && g_detection.install)
				g_builderHooked = g_detection.install();

			return g_builderHooked;
		}

		// Why `mod` may not shift detection by `cents`, or nullptr when it may.
		const char* ShiftRefusal(const IMod* mod, std::int32_t cents) {
			if (!mod)
				return "it isn't a mod's hook";

			const std::vector<std::string_view> claims = mod->ClaimsExclusive();
			if (std::ranges::find(claims, kTuningClaim) == claims.end())
				return "it doesn't claim tuning-controller";
			if (!IsRunning(mod))
				return "it isn't Active";
			if (cents < -kMaxDetectionShift || cents > kMaxDetectionShift)
				return "a shift is at most 2400 cents either way";
			if (cents != 0 && !HookBuilder())
				return "this game build's reference builder doesn't match";

			return nullptr;
		}

		RSResult RSCALL SetShift(RSCtx ctx, uint32_t player, int32_t cents) {
			return Guarded("detection.setShift", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				if (player >= kDetectionPlayers) {
					LOG_ERROR("[Plugins] detection.setShift needs a player below " << kDetectionPlayers << std::endl);
					return RSErr;
				}

				if (const char* refusal = ShiftRefusal(mod, cents)) {
					const std::string_view name = mod ? mod->Id() : std::string_view("a mod");
					LOG_ERROR("[Plugins] " << name << " can't shift detection: " << refusal << std::endl);
					return RSErr;
				}

				g_shiftHolder = mod;
				Detection().SetShift(player, cents);
				return RSOk;
			});
		}

		RSResult RSCALL AuthoredHz(RSCtx, uint32_t player, float* hz) {
			const std::optional<float> authored = Detection().AuthoredHz(player);
			if (!authored || !hz)
				return RSErr;

			*hz = *authored;
			return RSOk;
		}

		RSResult RSCALL Heard(RSCtx, uint32_t player, RSHeardNote* out) {
			return Guarded("detection.heard", RSErr, [&] {
				if (player >= kDetectionPlayers || !g_detection.heard)
					return RSErr;

				const std::optional<RSHeardNote> heard = g_detection.heard(player);
				return heard ? CopyOut(*heard, out) : RSErr;
			});
		}

		bool IsChord(std::span<const std::int32_t> notes) {
			const bool sized = notes.size() >= RS_CHORD_MIN_NOTES && notes.size() <= RS_CHORD_MAX_NOTES;
			const bool playable = std::ranges::all_of(notes, [](std::int32_t note) { return note >= 0 && note < 128; });
			const bool different = std::ranges::all_of(notes, [&](std::int32_t note) { return std::ranges::count(notes, note) == 1; });
			return sized && playable && different;
		}

		RSResult RSCALL ChordPlayed(RSCtx, uint32_t player, const int32_t* notes, uint32_t count, int32_t* played) {
			return Guarded("detection.chordPlayed", RSErr, [&] {
				const bool askable = player < kDetectionPlayers && g_detection.chordPlayed && notes && played;
				if (!askable || !IsChord({ notes, count }))
					return RSErr;

				const std::optional<bool> answer = g_detection.chordPlayed(player, { notes, count });
				if (!answer)
					return RSErr;

				*played = *answer ? 1 : 0;
				return RSOk;
			});
		}

		// --- rsmods.patch and rsmods.hooks ---

		// The array and count a plugin passed as a span. Nullopt when there are too many or none where it promised some.
		template <typename Item>
		std::optional<std::span<const Item>> ReadArray(const Item* items, std::uint32_t count, std::uint32_t most) {
			const bool missing = count > 0 && !items;
			if (missing || count > most)
				return std::nullopt;

			return std::span<const Item>(items, count);
		}

		// The sites of an RSPatchGroup or an RSHookGroup for the game that runs, or nullopt when the group is incomplete.
		template <typename Group>
		auto SitesForThisGame(const Group* group, std::uint32_t most) {
			using Sites = decltype(ReadArray(group->september2022, group->september2022Count, most));
			if (!group || group->structSize < sizeof(Group) || View(group->name).empty())
				return Sites();

			switch (g_gameSites.Build()) {
			case GameVersion::Build::September2022:
				return ReadArray(group->september2022, group->september2022Count, most);
			case GameVersion::Build::LearnAndPlayDec2024:
				return ReadArray(group->learnAndPlayDec2024, group->learnAndPlayDec2024Count, most);
			default:
				return Sites(std::in_place);
			}
		}

		// The sites as views of what the plugin passed, or nullopt when there are too many or one is incomplete.
		std::optional<std::vector<PatchSite>> ReadPatchSites(const RSPatchGroup* group) {
			const auto listed = SitesForThisGame(group, RS_PATCH_MAX_SITES);
			if (!listed)
				return std::nullopt;

			std::vector<PatchSite> sites;
			for (const RSPatchSite& site : *listed) {
				const std::string_view expected = View(site.expected);
				if (expected.empty() || !site.replacement)
					return std::nullopt;

				sites.push_back({ site.address, expected, { site.replacement, site.replacementSize } });
			}
			return sites;
		}

		std::optional<std::vector<HookSite>> ReadHookSites(const RSHookGroup* group) {
			const auto listed = SitesForThisGame(group, RS_HOOKS_MAX_SITES);
			if (!listed)
				return std::nullopt;

			std::vector<HookSite> sites;
			for (const RSHookSite& site : *listed) {
				const std::string_view expected = View(site.expected);
				const auto exits = ReadArray(site.exits, site.exitCount, RS_HOOKS_MAX_EXITS);
				if (expected.empty() || !site.callback || !exits)
					return std::nullopt;

				sites.push_back({ site.address, expected, site.callback, site.user, site.argumentBytes, *exits });
			}
			return sites;
		}

		RSResult RSCALL ApplyPatch(RSCtx ctx, const RSPatchGroup* group) {
			return Guarded("patch.apply", RSErr, [&] {
				const auto sites = ReadPatchSites(group);
				if (!sites) {
					LOG_ERROR("[Plugins] patch.apply needs a full group with a name, at most " << RS_PATCH_MAX_SITES
						<< " sites and the bytes of each" << std::endl);
					return RSErr;
				}

				const IMod* mod = FromCtx(ctx).currentMod;
				const std::string_view name = View(group->name);
				std::optional<std::string> refusal = "the mod isn't Active";
				if (MayChangeGame(mod))
					refusal = g_patches.Apply(*mod, name, *sites);

				if (refusal) {
					LOG_ERROR("[Plugins] " << (mod ? mod->Id() : "a mod") << "'s patch " << name << " is refused: " << *refusal << std::endl);
					return RSErr;
				}

				return RSOk;
			});
		}

		RSResult RSCALL RevertPatch(RSCtx ctx, RSStr name) {
			return Guarded("patch.revert", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				return mod && g_patches.Revert(*mod, View(name)) ? RSOk : RSErr;
			});
		}

		RSResult RSCALL PlaceHookGroup(RSCtx ctx, const RSHookGroup* group) {
			return Guarded("hooks.place", RSErr, [&] {
				const auto sites = ReadHookSites(group);
				if (!sites) {
					LOG_ERROR("[Plugins] hooks.place needs a full group with a name, at most " << RS_HOOKS_MAX_SITES
						<< " sites, the bytes and callback of each and at most " << RS_HOOKS_MAX_EXITS << " exits" << std::endl);
					return RSErr;
				}

				const IMod* mod = FromCtx(ctx).currentMod;
				const std::string_view name = View(group->name);
				std::optional<std::string> refusal = "the mod isn't Active";
				if (MayChangeGame(mod))
					refusal = g_hooks.Place(*mod, name, *sites);

				if (refusal) {
					LOG_ERROR("[Plugins] " << (mod ? mod->Id() : "a mod") << "'s hook " << name << " is refused: " << *refusal << std::endl);
					return RSErr;
				}

				return RSOk;
			});
		}

		RSResult RSCALL RemoveHookGroup(RSCtx ctx, RSStr name) {
			return Guarded("hooks.remove", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				return mod && g_hooks.Remove(*mod, View(name)) ? RSOk : RSErr;
			});
		}

		// --- rsmods.playback ---

		constexpr std::uint32_t kMaxFadeOutMs = 5000;

		// A plugin's processor on the game's playback.
		class PluginPlaybackProcessor final : public IPlaybackProcessor {
		public:
			PluginPlaybackProcessor(const IMod* owner, const RSPlaybackProcessor& vt, void* self)
				: owner_(owner), vt_(vt), self_(self) {}

			bool Is(const IMod* owner, const RSPlaybackProcessor& vt, const void* self) const {
				const bool sameFunctions = vt_.music == vt.music && vt_.mix == vt.mix;
				return owner_ == owner && self_ == self && sameFunctions;
			}

			std::optional<bool> ProcessMusic(const PlaybackBlock& block, float* const* channels) override {
				return Run(vt_.music, block, channels);
			}

			std::optional<bool> ProcessMix(const PlaybackBlock& block, float* const* channels) override {
				return Run(vt_.mix, block, channels);
			}

			std::chrono::milliseconds FadeOut() const override { return std::chrono::milliseconds(vt_.fadeOutMs); }

		private:
			using ProcessFn = decltype(RSPlaybackProcessor::music);

			std::optional<bool> Run(ProcessFn process, const PlaybackBlock& block, float* const* channels) const {
				if (!process)
					return false;

				const RSPlaybackBlock converted{ sizeof(RSPlaybackBlock), block.sampleRate, block.channelCount,
					block.frames, block.stream, block.position, block.length, block.channelMask, block.active ? 1 : 0 };
				return Edited(process(self_, &converted, channels));
			}

			const IMod* owner_;
			RSPlaybackProcessor vt_;
			void* self_;
		};

		RSResult RSCALL AddPlaybackProcessor(RSCtx ctx, const RSPlaybackProcessor* vt, void* self) {
			return Guarded("playback.addProcessor", RSErr, [&] {
				if (!vt || vt->structSize < sizeof(RSPlaybackProcessor)) {
					LOG_ERROR("[Plugins] playback.addProcessor needs a full processor table" << std::endl);
					return RSErr;
				}
				if (vt->fadeOutMs > kMaxFadeOutMs) {
					LOG_ERROR("[Plugins] playback.addProcessor takes a fade-out of " << kMaxFadeOutMs << " ms at most, not " << vt->fadeOutMs << std::endl);
					return RSErr;
				}
				if (!InInitialize(ctx, "playback.addProcessor"))
					return RSErr;

				const bool hooked = g_playback.install && g_playback.install();
				if (!hooked) {
					LOG_ERROR("[Plugins] " << g_initializing->Id() << " can't process playback: the game's playback isn't hooked" << std::endl);
					return RSErr;
				}

				if (!Playback().Add(g_initializing, ProcessorFor<PluginPlaybackProcessor>(g_initializing, *vt, self))) {
					LOG_ERROR("[Plugins] " << g_initializing->Id() << " can't process playback: too many processors" << std::endl);
					return RSErr;
				}
				return RSOk;
			});
		}

		RSResult RSCALL PauseSong(RSCtx ctx, int32_t paused) {
			return Guarded("playback.pauseSong", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				const bool inSong = FromCtx(ctx).phase == GamePhase::Song;
				// The host resumes the song when the mod stops, so only one that hasn't yet may pause it.
				const bool allowed = !paused || MayChangeGame(mod);
				if (!inSong || !allowed || !g_playback.pauseSong || !g_playback.pauseSong(paused != 0))
					return RSErr;

				g_songPauser = paused ? mod : nullptr;
				return RSOk;
			});
		}

		RSResult RSCALL RestartSong(RSCtx ctx) {
			return Guarded("playback.restartSong", RSErr, [&] {
				const bool inSong = FromCtx(ctx).phase == GamePhase::Song;
				return inSong && g_playback.restartSong && g_playback.restartSong() ? RSOk : RSErr;
			});
		}

		std::optional<float> CurrentSongTime(const ModContext& ctx) {
			const bool inSong = ctx.phase == GamePhase::Song;
			return inSong && g_playback.songTime ? g_playback.songTime() : std::nullopt;
		}

		RSResult RSCALL SongTime(RSCtx ctx, float* seconds) {
			return Guarded("playback.songTime", RSErr, [&] {
				const auto now = CurrentSongTime(FromCtx(ctx));
				if (!now || !seconds)
					return RSErr;

				*seconds = *now;
				return RSOk;
			});
		}

		RSResult RSCALL SeekSong(RSCtx ctx, float seconds) {
			return Guarded("playback.seekSong", RSErr, [&] {
				// Written so that a target that isn't a number is refused too.
				const auto now = CurrentSongTime(FromCtx(ctx));
				const bool behind = now && seconds <= *now;
				if (!behind || !g_playback.seekSong)
					return RSErr;

				return g_playback.seekSong((std::max)(seconds, 0.0f)) ? RSOk : RSErr;
			});
		}

		// --- rsmods.notes ---

		RSResult RSCALL AddNoteListener(RSCtx ctx, RSNoteJudgedFn listener, void* user) {
			return Guarded("notes.addListener", RSErr, [&] {
				if (!listener) {
					LOG_ERROR("[Plugins] notes.addListener needs a function" << std::endl);
					return RSErr;
				}
				if (!InInitialize(ctx, "notes.addListener"))
					return RSErr;

				const bool hooked = g_notesAccess.install && g_notesAccess.install();
				if (!hooked) {
					LOG_ERROR("[Plugins] " << g_initializing->Id() << " can't follow notes: the game's scoring isn't hooked" << std::endl);
					return RSErr;
				}

				g_noteListeners.push_back({ g_initializing, listener, user });
				return RSOk;
			});
		}

		// --- rsmods.objects ---

		ObjectsAccess g_objectsAccess;

		bool ObjectsReachable() {
			return g_objectsAccess.available && g_objectsAccess.available();
		}

		std::optional<ObjectSetting> KnownSetting(RSObjectSetting setting) {
			switch (setting) {
			case RSObjectSize: return ObjectSetting::Size;
			case RSObjectPosition: return ObjectSetting::Position;
			case RSObjectColor: return ObjectSetting::Color;
			case RSObjectAmbientColor: return ObjectSetting::AmbientColor;
			case RSObjectRotation: return ObjectSetting::Rotation;
			case RSObjectSurfaceColor: return ObjectSetting::SurfaceColor;
			case RSObjectFieldOfView: return ObjectSetting::FieldOfView;
			default: return std::nullopt;
			}
		}

		bool IsUsableAmount(ObjectSetting setting, const ObjectValue& amount) {
			const bool finite = std::ranges::all_of(amount, [](float number) { return std::isfinite(number); });
			const bool hasSize = setting != ObjectSetting::Size || amount[0] >= 0.0f;
			const bool hasView = setting != ObjectSetting::FieldOfView || amount[0] > 0.0f;
			return finite && hasSize && hasView;
		}

		RSResult RSCALL ChangeObjects(RSCtx ctx, RSStr kind, RSObjectSetting setting, const float* amount) {
			return Guarded("objects.change", RSErr, [&] {
				const IMod* const mod = FromCtx(ctx).currentMod;
				const auto known = KnownSetting(setting);
				const bool described = known && amount && !View(kind).empty();
				if (!described || !MayChangeGame(mod) || !ObjectsReachable())
					return RSErr;

				ObjectValue value{ amount[0] };
				if (*known != ObjectSetting::Size && *known != ObjectSetting::FieldOfView)
					value = { amount[0], amount[1], amount[2] };
				if (!IsUsableAmount(*known, value))
					return RSErr;

				Objects().Change(mod, View(kind), *known, value);
				return RSOk;
			});
		}

		RSResult RSCALL RestoreObjects(RSCtx ctx, RSStr kind) {
			return Guarded("objects.restore", RSErr, [&] {
				const IMod* const mod = FromCtx(ctx).currentMod;
				if (!mod)
					return RSErr;

				Objects().Restore(mod, View(kind));
				return RSOk;
			});
		}

		RSObject Described(const ObjectReading& reading) {
			RSObject out{};
			const auto copy = [&](ObjectSetting setting, std::span<float> numbers) {
				const auto& value = reading.values[static_cast<std::size_t>(setting)];
				if (!value)
					return;

				std::copy_n(value->begin(), numbers.size(), numbers.begin());
				out.has |= 1u << static_cast<std::uint32_t>(setting);
			};

			reading.kind.copy(out.kind, sizeof(out.kind) - 1);
			copy(ObjectSetting::Size, { &out.size, 1 });
			copy(ObjectSetting::Position, out.position);
			copy(ObjectSetting::Color, out.color);
			copy(ObjectSetting::AmbientColor, out.ambientColor);
			copy(ObjectSetting::Rotation, out.rotation);
			copy(ObjectSetting::SurfaceColor, out.surfaceColor);
			copy(ObjectSetting::FieldOfView, { &out.fieldOfView, 1 });
			return out;
		}

		RSResult RSCALL ListObjects(RSCtx ctx, RSStr kind, RSObject* objects, std::uint32_t capacity, std::uint32_t* count) {
			return Guarded("objects.list", RSErr, [&] {
				const ModContext& context = FromCtx(ctx);
				const bool asked = context.currentMod && !View(kind).empty();
				if (!asked || context.phase != GamePhase::Song || !ObjectsReachable())
					return RSErr;

				const auto readings = Objects().Read(context.currentMod, View(kind));
				if (!readings)
					return RSErr;

				std::vector<RSObject> listed;
				for (const ObjectReading& reading : *readings)
					listed.push_back(Described(reading));

				return CopyList(listed, objects, capacity, count);
			});
		}

		// --- rsmods.screen ---

		constexpr float kLongestFade = 60.0f;

		ScreenAccess g_screenAccess;

		std::optional<ScreenEffect> KnownEffect(RSScreenEffect effect) {
			switch (effect) {
			case RSScreenSaturation: return ScreenEffect::Saturation;
			case RSScreenColor: return ScreenEffect::Color;
			default: return std::nullopt;
			}
		}

		bool IsUsableFade(const RSScreenFade& fade) {
			const bool finite = std::ranges::all_of(fade.amount, [](float number) { return std::isfinite(number); });
			const bool forward = fade.in >= 0.0f && fade.hold >= 0.0f && fade.out >= 0.0f;
			return finite && forward && fade.in + fade.hold + fade.out <= kLongestFade;
		}

		RSResult RSCALL FadeScreen(RSCtx ctx, const RSScreenFade* fade) {
			return Guarded("screen.fade", RSErr, [&] {
				const bool described = fade && fade->structSize >= sizeof(RSScreenFade) && IsUsableFade(*fade);
				const auto effect = described ? KnownEffect(fade->effect) : std::nullopt;
				const bool reachable = g_screenAccess.available && g_screenAccess.available();
				if (!effect || !reachable || !MayChangeGame(FromCtx(ctx).currentMod))
					return RSErr;

				const ScreenFade wanted{ *effect, { fade->amount[0], fade->amount[1], fade->amount[2] },
					fade->in, fade->hold, fade->out };
				return Screen().Request(wanted, ScreenFades::Clock::now()) ? RSOk : RSErr;
			});
		}

		// --- rsmods.features ---

		bool IsOfPlugin(const IMod* mod) {
			const auto* hosted = dynamic_cast<const PluginMod*>(mod);
			return hosted && !hosted->IsBuiltIn();
		}

		// Holds the setting, or returns why it can't.
		std::optional<std::string> HoldSetting(const IMod& mod, std::string_view key, bool on) {
			const SettingDef* setting = SettingsSchema().Find(key);
			const bool ofRsMods = setting && !IsOfPlugin(SettingsSchema().OwnerOf(key));
			if (!ofRsMods || setting->type != SettingType::Bool)
				return "it isn't an on/off setting of RSMods' own";
			if (setting->holdable == Holdable::Never)
				return "it is read only as the game starts, or left to the player";
			if (setting->holdable == Holdable::OffOnly && on)
				return "turning it on takes a restart";

			switch (SettingValues().Hold(key, on, mod.Id())) {
			case HoldAnswer::Held:
				AnnounceSettingsChange();
				return std::nullopt;
			case HoldAnswer::AlreadyHeld:
				return std::nullopt;
			case HoldAnswer::TakenBack:
				return "the player took it back";
			case HoldAnswer::HeldTheOtherWay:
				break;
			}

			const auto hold = SettingValues().HeldAs(key);
			return (hold ? hold->holders.front() : "another mod") + " holds it " + (on ? "off" : "on");
		}

		// Once each: a mod may well ask on every tick.
		void LogRefusedHold(const IMod* mod, std::string_view key, const std::string& refusal) {
			static std::set<std::string> logged;
			const std::string line = std::string(mod ? mod->Id() : "a mod") + " can't hold " + std::string(key) + ": " + refusal;
			if (logged.insert(line).second)
				LOG_WARNING("[Plugins] " << line << std::endl);
		}

		RSResult RSCALL HoldFeature(RSCtx ctx, RSStr key, int32_t on) {
			return Guarded("features.hold", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				std::optional<std::string> refusal = "the mod isn't Active";
				if (MayChangeGame(mod))
					refusal = HoldSetting(*mod, View(key), on != 0);

				if (refusal) {
					LogRefusedHold(mod, View(key), *refusal);
					return RSErr;
				}

				return RSOk;
			});
		}

		RSResult RSCALL ReleaseFeature(RSCtx ctx, RSStr key) {
			return Guarded("features.release", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				if (!mod || !SettingValues().Release(View(key), mod->Id()))
					return RSErr;

				AnnounceSettingsChange();
				return RSOk;
			});
		}

		// --- rsmods.shared ---

		RSResult RSCALL PublishValue(RSCtx ctx, RSStr name, double value) {
			return Guarded("shared.publish", RSErr, [&] {
				const IMod* mod = FromCtx(ctx).currentMod;
				if (!MayChangeGame(mod) || View(name).empty())
					return RSErr;

				g_sharedValues[std::string(mod->Id())][std::string(View(name))] = value;
				return RSOk;
			});
		}

		RSResult RSCALL ReadValue(RSCtx, RSStr mod, RSStr name, double* value) {
			return Guarded("shared.read", RSErr, [&] {
				const auto values = g_sharedValues.find(View(mod));
				if (!value || values == g_sharedValues.end())
					return RSErr;

				const auto found = values->second.find(View(name));
				if (found == values->second.end())
					return RSErr;

				*value = found->second;
				return RSOk;
			});
		}

		// --- rsmods.draw ---

		constexpr std::uint32_t kDrawPaths = RSDrawIndexed | RSDrawPrimitive | RSDrawIndexedUP | RSDrawPrimitiveUP;
		static_assert(kDrawPaths == static_cast<std::uint32_t>(DrawPath::All) && RSDrawIndexed == static_cast<int>(DrawPath::Indexed)
			&& RSDrawPrimitive == static_cast<int>(DrawPath::Primitive) && RSDrawIndexedUP == static_cast<int>(DrawPath::IndexedUP));

		// The draw a plugin is deciding about on this thread.
		thread_local const DrawContext* g_drawing = nullptr;

		class DecidingScope {
		public:
			explicit DecidingScope(const DrawContext& draw) {
				g_drawing = &draw;
			}

			~DecidingScope() {
				g_drawing = nullptr;
			}

			DecidingScope(const DecidingScope&) = delete;
			DecidingScope& operator=(const DecidingScope&) = delete;
		};

		// The UP functions take their vertices from the call, not from stream 0.
		bool BringsItsVertices(DrawPath path) {
			return path == DrawPath::IndexedUP || path == DrawPath::PrimitiveUP;
		}

		RSDrawCall ToDrawCall(const DrawContext& draw) {
			const DrawCall& call = draw.call;
			return {
				.structSize = sizeof(RSDrawCall),
				.primitiveType = call.primitiveType,
				.primitiveCount = call.primitiveCount,
				.baseVertexIndex = call.baseVertexIndex,
				.minVertexIndex = call.minVertexIndex,
				.vertexCount = call.numVertices,
				.startIndex = draw.path == DrawPath::Indexed ? call.startIndex : 0,
				.startVertex = draw.path == DrawPath::Primitive ? call.startIndex : 0,
				.vertexData = call.vertexData,
				.vertexStride = BringsItsVertices(draw.path) ? call.stream0Stride : 0,
				.indexData = call.indexData,
				.indexFormat = call.indexFormat,
			};
		}

		RSDrawContext ToDrawContext(const DrawContext& draw) {
			const DrawCall& call = draw.call;
			return {
				.structSize = sizeof(RSDrawContext),
				.path = static_cast<RSDrawPath>(draw.path),
				.caller = g_gameSites.AsWritten(reinterpret_cast<std::uintptr_t>(call.returnAddress)),
				.inSong = draw.inSong ? 1 : 0,
				.stream0 = call.stream0,
				.stream0Offset = call.stream0Offset,
				.stream0Stride = BringsItsVertices(draw.path) ? 0 : call.stream0Stride,
			};
		}

		DrawCall FromDrawCall(const RSDrawCall& call, DrawPath path) {
			return {
				.primitiveType = call.primitiveType,
				.baseVertexIndex = call.baseVertexIndex,
				.minVertexIndex = call.minVertexIndex,
				.numVertices = call.vertexCount,
				.startIndex = path == DrawPath::Primitive ? call.startVertex : call.startIndex,
				.primitiveCount = call.primitiveCount,
				.stream0Stride = call.vertexStride,
				.vertexData = call.vertexData,
				.indexData = call.indexData,
				.indexFormat = call.indexFormat,
			};
		}

		DrawResult ToDrawResult(RSDrawOutcome outcome) {
			switch (outcome) {
			case RSDrawPass:
				return { DrawOutcome::Pass };
			case RSDrawShow:
				return { DrawOutcome::Show };
			case RSDrawHide:
				return { DrawOutcome::Hide };
			default:
				throw PluginFailure("A draw interceptor returned RSDrawFailed");
			}
		}

		DrawResult AskPlugin(DrawContext& draw, RSDrawFn fn, void* user, PluginRun* run) {
			const RSDrawCall call = ToDrawCall(draw);
			const RSDrawContext context = ToDrawContext(draw);
			const PluginRunScope drawing(run, PluginStage::Drawing);

			const DecidingScope deciding(draw);
			return ToDrawResult(fn(user, draw.device, &call, &context));
		}

		RSResult RSCALL InterceptDraws(RSCtx ctx, uint32_t paths, int32_t priority, RSDrawFn fn, void* user) {
			return Guarded("draw.intercept", RSErr, [&] {
				const bool knownPaths = paths != 0 && (paths & ~kDrawPaths) == 0;
				if (!fn || !knownPaths) {
					LOG_ERROR("[Plugins] draw.intercept needs a function and RSDrawPath flags" << std::endl);
					return RSErr;
				}
				if (!InInitialize(ctx, "draw.intercept"))
					return RSErr;

				static int registered = 0;
				FromCtx(ctx).Draw().Register("plugin-" + std::to_string(++registered), priority, static_cast<DrawPath>(paths),
					[fn, user, run = InitializingRun()](DrawContext& draw) { return AskPlugin(draw, fn, user, run); });
				return RSOk;
			});
		}

		RSResult RSCALL DrawNow(const RSDrawCall* changed) {
			if (!g_drawing)
				return RSErr;
			if (!changed)
				return g_drawing->DrawOriginal() >= 0 ? RSOk : RSErr;

			// A shorter struct is an older plugin's, whose missing fields stay as the game made them.
			RSDrawCall call = ToDrawCall(*g_drawing);
			std::memcpy(&call, changed, (std::min)(static_cast<std::size_t>(changed->structSize), sizeof(call)));
			return g_drawing->DrawOriginal(FromDrawCall(call, g_drawing->path)) >= 0 ? RSOk : RSErr;
		}

		// --- rsmods.devices calls ---

		// Why `mod` can't replace the devices, or nullopt.
		std::optional<std::string> DevicesRefusal(const IMod* mod) {
			if (!MayChangeGame(mod))
				return "the mod isn't Active";

			const DeviceProvider* provider = g_deviceProvider.load();
			if (provider && provider->mod != mod)
				return std::string(provider->mod->Id()) + " replaces them already";
			if (!g_devicesAccess.install || !g_devicesAccess.install())
				return "the game's call for them can't be hooked";

			return std::nullopt;
		}

		RSResult RSCALL ReplaceDevices(RSCtx ctx, RSDevicesFn fn, void* user) {
			return Guarded("devices.replace", RSErr, [&] {
				if (!fn)
					return RSErr;

				const IMod* mod = FromCtx(ctx).currentMod;
				if (const auto refusal = DevicesRefusal(mod)) {
					LOG_WARNING("[Plugins] " << (mod ? mod->Id() : "A mod") << " can't replace the sound devices: " << *refusal << std::endl);
					return RSErr;
				}

				auto* provider = new DeviceProvider;
				provider->mod = mod;
				provider->fn = fn;
				provider->user = user;
				g_deviceProvider = provider;
				return RSOk;
			});
		}

		// --- rsmods.memory ---

		// The running game, through the DLL's checked read. Set before any plugin runs.
		class RunningGame final : public GameMemory {
		public:
			ReadGame read = nullptr;

			bool ReadBytes(GameAddress address, void* out, std::size_t size) const override {
				return read && read(address, out, size);
			}
		};

		RunningGame g_gameMemory;

		// None of these is Guarded: hook callbacks call them, so they can't log, and nothing here throws.

		RSResult RSCALL LocateInGame(uint32_t september2022, uint32_t learnAndPlayDec2024, uint32_t* out) {
			const bool learnAndPlay = g_gameSites.Build() == GameVersion::Build::LearnAndPlayDec2024;
			const std::uint32_t written = learnAndPlay ? learnAndPlayDec2024 : september2022;
			if (!out || written == 0)
				return RSErr;

			const std::uintptr_t address = g_gameSites.Locate(written);
			if (!g_gameSites.Contains(address, 1))
				return RSErr;

			*out = static_cast<uint32_t>(address);
			return RSOk;
		}

		RSResult RSCALL ReadGameMemory(uint32_t address, void* out, uint32_t size) {
			return out && g_gameMemory.ReadBytes(address, out, size) ? RSOk : RSErr;
		}

		RSResult RSCALL FollowPointers(uint32_t base, const uint32_t* offsets, uint32_t offsetCount, uint32_t* out) {
			const bool described = out && (offsets || offsetCount == 0);
			if (!described)
				return RSErr;

			const auto address = g_gameMemory.FollowChain(base, { offsets, offsetCount });
			if (!address)
				return RSErr;

			*out = *address;
			return RSOk;
		}

		// --- rsmods.imgui ---

		constexpr std::uint32_t kKnownMenuFlags = RSMenuStandalone | RSMenuPlayerFacing;

		bool ValidMenu(RSCtx ctx, const RSMenuDesc* menu, const char* what) {
			const bool complete = menu && menu->structSize >= sizeof(RSMenuDesc) && menu->draw;
			const bool known = complete && KnownAvailability(menu->availability) && (menu->flags & ~kKnownMenuFlags) == 0;
			if (!known) {
				LOG_ERROR("[Plugins] " << what << " needs a full description with a draw function and known flags" << std::endl);
				return false;
			}

			return InInitialize(ctx, what);
		}

		MenuDrawFn DrawFor(const RSMenuDesc& menu) {
			return [draw = menu.draw, user = menu.user, run = InitializingRun()] {
				const PluginRunScope drawing(run, PluginStage::Drawing);
				ThrowIfFailed(draw(user), "A menu draw");
			};
		}

		RSResult RSCALL RegisterMenu(RSCtx ctx, const RSMenuDesc* menu) {
			return Guarded("imgui.registerMenu", RSErr, [&] {
				if (!ValidMenu(ctx, menu, "imgui.registerMenu"))
					return RSErr;

				const bool standalone = (menu->flags & RSMenuStandalone) != 0;
				const bool playerFacing = (menu->flags & RSMenuPlayerFacing) != 0;
				FromCtx(ctx).Menu().Register(std::string(View(menu->id)), std::string(View(menu->title)), menu->order,
					DrawFor(*menu), ToAvailability(menu->availability), standalone, playerFacing);
				return RSOk;
			});
		}

		RSResult RSCALL RegisterOverlay(RSCtx ctx, const RSMenuDesc* overlay) {
			return Guarded("imgui.registerOverlay", RSErr, [&] {
				if (!ValidMenu(ctx, overlay, "imgui.registerOverlay"))
					return RSErr;

				FromCtx(ctx).Menu().RegisterOverlay(std::string(View(overlay->id)), overlay->order, DrawFor(*overlay));
				return RSOk;
			});
		}

		RSResult RSCALL RegisterFonts(RSCtx ctx, RSFontLoadFn addFonts, void* user) {
			return Guarded("imgui.registerFonts", RSErr, [&] {
				if (!addFonts || !InInitialize(ctx, "imgui.registerFonts"))
					return RSErr;

				FromCtx(ctx).Menu().RegisterFonts([addFonts, user, run = InitializingRun()] {
					const PluginRunScope drawing(run, PluginStage::Drawing);
					ThrowIfFailed(addFonts(user), "A font load");
				});
				return RSOk;
			});
		}

		void* RSCALL ImGuiContext() {
			return g_imgui.context ? g_imgui.context() : nullptr;
		}

		void RSCALL ImGuiAllocators(void** allocFn, void** freeFn, void** user) {
			if (g_imgui.allocators)
				g_imgui.allocators(allocFn, freeFn, user);
		}

		void RSCALL ClaimInput() {
			Input().ClaimForOverlay();
		}

		void* RSCALL ImGuiDevice() {
			return g_imgui.device ? g_imgui.device() : nullptr;
		}

		// --- The tables ---
		//
		// Every function that takes an RSCtx belongs to MainThread and goes in through OnMainThread.

		const RSModsV1 kMods{ { sizeof(RSModsV1), RS_MODS_VERSION }, OnMainThread<"mods.registerMod", &RegisterMod>, &Log,
			OnMainThread<"mods.phase", &Phase>, OnMainThread<"mods.requestFastTick", &RequestFastTick>, &Folder, &LogAt };
		const RSSettingsV1 kSettings{ { sizeof(RSSettingsV1), RS_SETTINGS_VERSION },
			OnMainThread<"settings.isOn", &IsOn>, OnMainThread<"settings.getInt", &GetInt>,
			OnMainThread<"settings.getString", &GetString>, &SaveSetting };
		const RSCommandsV1 kCommands{ { sizeof(RSCommandsV1), RS_COMMANDS_VERSION },
			OnMainThread<"commands.bindSetting", &BindSetting>, OnMainThread<"commands.bindKey", &BindKey> };
		const RSHudV1 kHud{ { sizeof(RSHudV1), RS_HUD_VERSION }, OnMainThread<"hud.set", &SetHud> };
		const RSAudioV1 kAudio{ { sizeof(RSAudioV1), RS_AUDIO_VERSION },
			OnMainThread<"audio.addProcessor", &AddProcessor>, &TapLive, OnMainThread<"audio.prepareTap", &PrepareTap>,
			&ProcessTap, &ReleaseTap };
		// The version and the sizes are filled in by ProvideImGui.
		RSImGuiV1 g_imguiTable{ { sizeof(RSImGuiV1), RS_IMGUI_VERSION }, 0, &ImGuiContext, &ImGuiAllocators,
			OnMainThread<"imgui.registerMenu", &RegisterMenu>, OnMainThread<"imgui.registerOverlay", &RegisterOverlay>,
			OnMainThread<"imgui.registerFonts", &RegisterFonts>, &ClaimInput, &ImGuiDevice, 0, 0, 0 };

		struct InterfaceEntry {
			std::string_view name;
			std::uint32_t version;
			const RSInterfaceHeader* table;
		};

		// rsmods.game. MainThread: PublishGame writes these and the plugins' hooks read them, on the same thread.
		std::optional<GameReading> g_game;
		std::optional<SongReading> g_song;
		std::atomic<bool> g_gameWanted{ false };
		RSGameBuild g_gameBuild = RSBuildUnknown;

		RSResult RSCALL GameStateOf(RSCtx, RSGameState* out) {
			if (!g_game)
				return RSErr;

			RSGameState filled{};
			filled.structSize = sizeof(filled);
			filled.mode = g_game->mode;
			filled.paused = g_game->paused ? 1 : 0;
			filled.multiplayer = g_game->multiplayer ? 1 : 0;
			filled.songKey = RSStr{ g_game->songKey.data(), static_cast<std::uint32_t>(g_game->songKey.size()) };
			return CopyOut(filled, out);
		}

		RSResult RSCALL SongOf(RSCtx, RSSongInfo* out) {
			if (!g_song)
				return RSErr;

			RSSongInfo filled{};
			filled.structSize = sizeof(filled);
			filled.songKey = RSStr{ g_song->songKey.data(), static_cast<std::uint32_t>(g_song->songKey.size()) };
			filled.path = g_song->path;
			std::memcpy(filled.tuning, g_song->tuning.data(), sizeof(filled.tuning));
			filled.referenceHz = g_song->referenceHz;
			return CopyOut(filled, out);
		}

		RSGameBuild RSCALL GameBuildOf() {
			return g_gameBuild;
		}

		// --- rsmods.chart ---

		// MainThread: PublishChart writes these and the plugins' hooks read them, on the same thread.
		struct PublishedChart {
			std::shared_ptr<const SongChart> chart;
			std::uint32_t number = 0;
			// By phrase; empty while it isn't known.
			std::vector<std::int32_t> shownLevels;
			std::vector<RSChartNote> shownNotes;
			std::uint32_t shownNumber = 0;
		};

		std::array<PublishedChart, 2> g_charts;
		std::uint32_t g_chartsPublished = 0;
		std::uint32_t g_shownPublished = 0;
		std::atomic<bool> g_chartWanted{ false };

		// Every plugin made with the SDK gets the table, so being asked is what tells that a chart is wanted.
		const PublishedChart* ChartOf(std::uint32_t player) {
			g_chartWanted = true;
			const bool hasChart = player < g_charts.size() && g_charts[player].chart;
			return hasChart ? &g_charts[player] : nullptr;
		}

		RSResult RSCALL ChartInfoOf(RSCtx, std::uint32_t player, RSChartInfo* out) {
			const PublishedChart* const published = ChartOf(player);
			if (!published)
				return RSErr;

			return CopyOut(RSChartInfo{ sizeof(RSChartInfo), published->number, published->chart->length, published->shownNumber }, out);
		}

		template <typename Element, std::vector<Element> SongChart::*List>
		RSResult RSCALL ListOfChart(RSCtx, std::uint32_t player, Element* elements, std::uint32_t capacity, std::uint32_t* count) {
			const PublishedChart* const published = ChartOf(player);
			return published ? CopyList(published->chart.get()->*List, elements, capacity, count) : RSErr;
		}

		const PublishedChart* ShownChartOf(std::uint32_t player) {
			const PublishedChart* const published = ChartOf(player);
			return published && published->shownNumber != 0 ? published : nullptr;
		}

		RSResult RSCALL ShownLevels(RSCtx, std::uint32_t player, std::int32_t* levels, std::uint32_t capacity, std::uint32_t* count) {
			const PublishedChart* const published = ShownChartOf(player);
			if (!published || !count || (capacity != 0 && !levels))
				return RSErr;

			const std::vector<std::int32_t>& shown = published->shownLevels;
			std::copy_n(shown.begin(), (std::min)(shown.size(), static_cast<std::size_t>(capacity)), levels);
			*count = static_cast<std::uint32_t>(shown.size());
			return RSOk;
		}

		RSResult RSCALL ShownNotes(RSCtx, std::uint32_t player, RSChartNote* notes, std::uint32_t capacity, std::uint32_t* count) {
			const PublishedChart* const published = ShownChartOf(player);
			return published ? CopyList(published->shownNotes, notes, capacity, count) : RSErr;
		}

		const RSGameV1 kGame{ { sizeof(RSGameV1), RS_GAME_VERSION }, OnMainThread<"game.state", &GameStateOf>,
			OnMainThread<"game.song", &SongOf>, &GameBuildOf };
		const RSDetectionV1 kDetection{ { sizeof(RSDetectionV1), RS_DETECTION_VERSION },
			OnMainThread<"detection.setShift", &SetShift>, OnMainThread<"detection.authoredHz", &AuthoredHz>,
			OnMainThread<"detection.heard", &Heard>, OnMainThread<"detection.chordPlayed", &ChordPlayed> };
		const RSPatchV1 kPatch{ { sizeof(RSPatchV1), RS_PATCH_VERSION }, OnMainThread<"patch.apply", &ApplyPatch>,
			OnMainThread<"patch.revert", &RevertPatch> };
		const RSHooksV1 kHooks{ { sizeof(RSHooksV1), RS_HOOKS_VERSION }, OnMainThread<"hooks.place", &PlaceHookGroup>,
			OnMainThread<"hooks.remove", &RemoveHookGroup> };
		const RSPlaybackV1 kPlayback{ { sizeof(RSPlaybackV1), RS_PLAYBACK_VERSION },
			OnMainThread<"playback.addProcessor", &AddPlaybackProcessor>, OnMainThread<"playback.pauseSong", &PauseSong>,
			OnMainThread<"playback.restartSong", &RestartSong>, OnMainThread<"playback.songTime", &SongTime>,
			OnMainThread<"playback.seekSong", &SeekSong> };
		const RSNotesV1 kNotes{ { sizeof(RSNotesV1), RS_NOTES_VERSION }, OnMainThread<"notes.addListener", &AddNoteListener> };
		const RSObjectsV1 kObjects{ { sizeof(RSObjectsV1), RS_OBJECTS_VERSION },
			OnMainThread<"objects.change", &ChangeObjects>, OnMainThread<"objects.restore", &RestoreObjects>,
			OnMainThread<"objects.list", &ListObjects> };
		const RSScreenV1 kScreen{ { sizeof(RSScreenV1), RS_SCREEN_VERSION }, OnMainThread<"screen.fade", &FadeScreen> };
		const RSMemoryV1 kMemory{ { sizeof(RSMemoryV1), RS_MEMORY_VERSION }, &LocateInGame, &ReadGameMemory, &FollowPointers };
		const RSChartV1 kChart{ { sizeof(RSChartV1), RS_CHART_VERSION }, OnMainThread<"chart.info", &ChartInfoOf>,
			OnMainThread<"chart.beats", &ListOfChart<RSChartBeat, &SongChart::beats>>,
			OnMainThread<"chart.sections", &ListOfChart<RSChartSection, &SongChart::sections>>,
			OnMainThread<"chart.phrases", &ListOfChart<RSChartPhrase, &SongChart::phrases>>,
			OnMainThread<"chart.notes", &ListOfChart<RSChartNote, &SongChart::notes>>,
			OnMainThread<"chart.chords", &ListOfChart<RSChartChord, &SongChart::chords>>,
			OnMainThread<"chart.levels", &ShownLevels>, OnMainThread<"chart.shownNotes", &ShownNotes> };
		const RSFeaturesV1 kFeatures{ { sizeof(RSFeaturesV1), RS_FEATURES_VERSION },
			OnMainThread<"features.hold", &HoldFeature>, OnMainThread<"features.release", &ReleaseFeature> };
		const RSSharedV1 kShared{ { sizeof(RSSharedV1), RS_SHARED_VERSION },
			OnMainThread<"shared.publish", &PublishValue>, OnMainThread<"shared.read", &ReadValue> };
		const RSDrawV1 kDraw{ { sizeof(RSDrawV1), RS_DRAW_VERSION }, OnMainThread<"draw.intercept", &InterceptDraws>, &DrawNow };
		const RSDevicesV1 kDevices{ { sizeof(RSDevicesV1), RS_DEVICES_VERSION }, OnMainThread<"devices.replace", &ReplaceDevices> };

		// Set only while RSModsPluginMain runs, to the thread running it; g_granted is touched only from that thread.
		std::atomic<std::thread::id> g_recordingThread{};
		std::vector<InterfaceVersion> g_granted;

		const RSInterfaceHeader* Find(std::string_view wanted, std::uint32_t version) {
			const RSInterfaceHeader* imgui = g_imgui.context ? &g_imguiTable.hdr : nullptr;
			const std::array<InterfaceEntry, 20> interfaces = { {
				{ RS_MODS_INTERFACE, RS_MODS_VERSION, &kMods.hdr },
				{ RS_SETTINGS_INTERFACE, RS_SETTINGS_VERSION, &kSettings.hdr },
				{ RS_COMMANDS_INTERFACE, RS_COMMANDS_VERSION, &kCommands.hdr },
				{ RS_HUD_INTERFACE, RS_HUD_VERSION, &kHud.hdr },
				{ RS_AUDIO_INTERFACE, RS_AUDIO_VERSION, &kAudio.hdr },
				{ RS_IMGUI_INTERFACE, RS_IMGUI_VERSION, imgui },
				{ RS_GAME_INTERFACE, RS_GAME_VERSION, &kGame.hdr },
				{ RS_DETECTION_INTERFACE, RS_DETECTION_VERSION, &kDetection.hdr },
				{ RS_PATCH_INTERFACE, RS_PATCH_VERSION, &kPatch.hdr },
				{ RS_HOOKS_INTERFACE, RS_HOOKS_VERSION, &kHooks.hdr },
				{ RS_PLAYBACK_INTERFACE, RS_PLAYBACK_VERSION, &kPlayback.hdr },
				{ RS_NOTES_INTERFACE, RS_NOTES_VERSION, &kNotes.hdr },
				{ RS_OBJECTS_INTERFACE, RS_OBJECTS_VERSION, &kObjects.hdr },
				{ RS_SCREEN_INTERFACE, RS_SCREEN_VERSION, &kScreen.hdr },
				{ RS_MEMORY_INTERFACE, RS_MEMORY_VERSION, &kMemory.hdr },
				{ RS_FEATURES_INTERFACE, RS_FEATURES_VERSION, &kFeatures.hdr },
				{ RS_CHART_INTERFACE, RS_CHART_VERSION, &kChart.hdr },
				{ RS_SHARED_INTERFACE, RS_SHARED_VERSION, &kShared.hdr },
				{ RS_DRAW_INTERFACE, RS_DRAW_VERSION, &kDraw.hdr },
				{ RS_DEVICES_INTERFACE, RS_DEVICES_VERSION, &kDevices.hdr },
			} };

			for (const InterfaceEntry& entry : interfaces) {
				if (entry.name == wanted && entry.version == version)
					return entry.table;
			}
			return nullptr;
		}

		// One entry per interface, at the largest size asked for.
		void Record(std::string_view name, std::uint32_t version, std::uint32_t minSize) {
			for (InterfaceVersion& granted : g_granted) {
				if (granted.name == name && granted.version == version) {
					granted.minSize = (std::max)(granted.minSize, minSize);
					return;
				}
			}

			g_granted.push_back({ std::string(name), version, minSize });
		}

		const RSInterfaceHeader* RSCALL QueryInterface(RSStr name, uint32_t version) {
			const RSInterfaceHeader* table = Find(View(name), version);
			if (table == &kGame.hdr)
				g_gameWanted = true;

			return table;
		}

		const RSInterfaceHeader* RSCALL GetInterfaceSized(RSStr name, uint32_t version, uint32_t minSize) {
			const RSInterfaceHeader* table = QueryInterface(name, version);
			if (!table || table->structSize < minSize)
				return nullptr;

			const bool recording = std::this_thread::get_id() == g_recordingThread.load();
			if (recording)
				Record(View(name), version, minSize);

			return table;
		}

		const RSInterfaceHeader* RSCALL GetInterface(RSStr name, uint32_t version) {
			return GetInterfaceSized(name, version, 0);
		}

		// Static, since a plugin may keep the pointer.
		RSHost g_host{ sizeof(RSHost), {}, &GetInterface, &QueryInterface, &GetInterfaceSized };
	}

	void ProvideImGui(const ImGuiAccess& access) {
		g_imgui = access;
		g_imguiTable.imguiVersionNum = access.versionNum;
		g_imguiTable.contextSize = access.contextSize;
		g_imguiTable.drawVertSize = access.drawVertSize;
		g_imguiTable.drawIdxSize = access.drawIdxSize;
	}

	void ProvideSettings(const SettingsAccess& access) {
		g_settings = access;
	}

	void ProvideDetection(const DetectionAccess& access) {
		g_detection = access;
	}

	void ProvideGameBuild(GameVersion::Build build) {
		switch (build) {
		case GameVersion::Build::September2022:
			g_gameBuild = RSBuildSeptember2022;
			break;
		case GameVersion::Build::LearnAndPlayDec2024:
			g_gameBuild = RSBuildLearnAndPlayDec2024;
			break;
		case GameVersion::Build::Unknown:
			g_gameBuild = RSBuildUnknown;
			break;
		}
	}

	void ProvidePatching(const PatchAccess& access) {
		g_gameSites.Provide(access.image, access.read);
		g_gameMemory.read = access.read;
		g_patches.Provide(access.open);
		g_hooks.Provide(access.hook);
	}

	void ProvidePlayback(const PlaybackAccess& access) {
		g_playback = access;
	}

	void ProvideNotes(const NotesAccess& access) {
		g_notesAccess = access;
	}

	void ProvideObjects(const ObjectsAccess& access) {
		g_objectsAccess = access;
	}

	void ProvideScreen(const ScreenAccess& access) {
		g_screenAccess = access;
	}

	void ProvideDevices(const DevicesAccess& access) {
		g_devicesAccess = access;
	}

	void* DevicesInPlaceOf(void* enumerator) {
		DeviceProvider* provider = g_deviceProvider.load();
		if (!provider || provider->failed)
			return nullptr;

		RSDevicesAnswer answer = RSDevicesFailed;
		void* replacement = nullptr;
		const bool finished = RanWithoutCrash([&] { answer = provider->fn(provider->user, enumerator, &replacement); });
		if (finished && answer == RSDevicesKeep)
			return nullptr;
		if (finished && answer == RSDevicesReplace && replacement)
			return replacement;

		provider->failed = true;
		return nullptr;
	}

	void LogRefusedCalls(ModuleNameAt moduleNameAt) {
		g_refusedCalls.TakeNew([&](const char* function, const void* caller) {
			const std::string module = moduleNameAt(caller);
			LOG_ERROR("[Plugins] " << (module.empty() ? "A plugin" : module) << " called " << function
				<< " from a thread of its own or the game's, so it was refused. It belongs to MainThread, where a mod's hooks and"
				<< " key actions run" << std::endl);
		});
	}

	void PublishNotes(std::span<const RSNoteJudged> notes) {
		g_notes.assign(notes.begin(), notes.end());
		++g_notesBatch;
	}

	// Returns whether it accepted the host.
	static bool RunMain(RSPluginMainFn main, std::string_view name) {
		g_loadingPlugin = std::string(name);
		g_granted.clear();
		g_mainThread.store(std::this_thread::get_id());
		g_recordingThread.store(std::this_thread::get_id());
		const std::int32_t accepted = main(&g_host);
		g_recordingThread.store(std::thread::id{});
		g_loadingPlugin.reset();

		if (!accepted)
			LOG_WARNING("[Plugins] " << name << " refused to load; any mods it registered first stay registered" << std::endl);
		return accepted != 0;
	}

	bool IsPlainId(std::string_view id) {
		constexpr std::size_t kMaxLength = 64;
		const auto isPlain = [](char c) {
			const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
			const bool digit = c >= '0' && c <= '9';
			return letter || digit || c == '_' || c == '-';
		};
		return !id.empty() && id.size() <= kMaxLength && std::ranges::all_of(id, isPlain);
	}

	bool RunPluginMain(RSPluginMainFn main, std::string_view pluginName, std::string_view hostVersion,
		std::string_view folder, PluginRun* run) {
		g_hostVersion = std::string(hostVersion);
		g_host.hostVersion = RSStr{ g_hostVersion.data(), static_cast<std::uint32_t>(g_hostVersion.size()) };

		g_loadingFolder = std::string(folder);
		g_loadingRun = run;
		const bool accepted = RunMain(main, pluginName);
		g_loadingFolder.clear();
		g_loadingRun = nullptr;
		return accepted;
	}

	bool RunBuiltInMain(RSPluginMainFn main) {
		g_loadingBuiltIn = true;
		const bool accepted = RunMain(main, "RSMods");
		g_loadingBuiltIn = false;
		return accepted;
	}

	void PublishGame(std::optional<GameReading> game, std::optional<SongReading> song) {
		g_game = std::move(game);
		g_song = std::move(song);
	}

	void PublishChart(std::uint32_t player, std::shared_ptr<const SongChart> chart, std::span<const std::int32_t> shownLevels) {
		PublishedChart& published = g_charts.at(player);
		const bool sameChart = chart == published.chart;
		if (chart && !sameChart)
			published.number = ++g_chartsPublished;
		published.chart = std::move(chart);

		const bool sameLevels = std::ranges::equal(shownLevels, published.shownLevels);
		if (sameChart && sameLevels)
			return;

		const bool known = published.chart && !shownLevels.empty();
		published.shownLevels.assign(shownLevels.begin(), shownLevels.end());
		published.shownNotes = known ? NotesAt(*published.chart, shownLevels) : std::vector<RSChartNote>{};
		published.shownNumber = known ? ++g_shownPublished : 0;
	}

	bool ChartWanted() {
		return g_chartWanted;
	}

	void NoteMainMenu() {
		g_mainMenuReached = true;
	}

	bool GameWanted() {
		return g_gameWanted;
	}

	bool Offers(std::string_view name, std::uint32_t version, std::uint32_t minSize) {
		const RSInterfaceHeader* table = Find(name, version);
		return table && table->structSize >= minSize;
	}

	const std::vector<InterfaceVersion>& LastGranted() {
		return g_granted;
	}
}

#include "ModRegistry.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <exception>
#include <iomanip>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../Log.hpp"
#include "AudioInput.hpp"
#include "ObjectChanges.hpp"
#include "PlaybackChain.hpp"
#include "ConflictResolver.hpp"
#include "HookWatchdog.hpp"
#include "HudRegistry.hpp"
#include "MenuRegistry.hpp"
#include "MainThreadInbox.hpp"
#include "ModContext.hpp"
#include "ResourceLedger.hpp"
#include "SettingsSchema.hpp"
#include "StallMonitor.hpp"

namespace Framework {
	PendingRegistration* g_modPendingHead = nullptr;

	// Registered initializes into Inactive; resolution moves Inactive <-> Active. A mod leaving
	// Active reverts synchronously on MainThread without waiting for the render thread, which may still be
	// in a draw or frame callback of the mod; so anything those callbacks touch (textures) is freed through
	// the deferred render-thread release, never here. Faulted is terminal.
	// The complete lifecycle contract and transition diagram live in README.md.
	enum class ModState {
		Registered,
		Inactive,
		Active,
		Faulted,
	};

	enum class DeactivationReason {
		Disabled,
		Suppressed,
		Faulted,
	};

	// Stable identity token for the registry's ledger slot. Pointer used as owner key.
	static const char registryOwner = 0;

	// Generous: no honest per-tick hook nears 50ms, so a warning means real trouble.
	static constexpr auto kHookBudget = std::chrono::milliseconds(50);
	static constexpr auto kHookWarnCooldown = std::chrono::seconds(5);

	namespace {
		ModState TeardownTargetState(DeactivationReason reason) {
			return reason == DeactivationReason::Faulted ? ModState::Faulted : ModState::Inactive;
		}

		const char* TeardownLogOutcome(DeactivationReason reason) {
			switch (reason) {
			case DeactivationReason::Disabled:   return " disabled";
			case DeactivationReason::Suppressed: return " suppressed by a higher-priority conflicting mod";
			case DeactivationReason::Faulted:    return " faulted";
			}

			return " deactivated";
		}

		// Inactive collapses two cases: requested-but-not-Active means it lost a conflict (Suppressed).
		ModStatusKind StatusKindFor(ModState state, bool requested) {
			switch (state) {
			case ModState::Faulted:    return ModStatusKind::Faulted;
			case ModState::Active:     return ModStatusKind::Active;
			case ModState::Registered: return ModStatusKind::Registered;
			case ModState::Inactive:   return requested ? ModStatusKind::Suppressed : ModStatusKind::Disabled;
			}

			return ModStatusKind::Registered;
		}
	}

	struct ModRegistry::Impl {
		using Hook = void (IMod::*)(ModContext&);

		// One flag per record, positionally indexed alongside `records` and `exclusiveResourcesByMod`.
		// vector<char> rather than vector<bool> so elements are addressable, plain bytes.
		using ActivationMask = std::vector<char>;

		struct Record {
			std::unique_ptr<IMod> mod;
			ModState state = ModState::Registered;
			bool inSong = false;
		};

		bool Invoke(Record& record, Hook hook, const char* where) {
			ctx.currentMod = record.mod.get();
			const StallMonitor::Scope stall(Stalls(), record.mod->Id(), where);

			const auto start = std::chrono::steady_clock::now();
			try {
				(record.mod.get()->*hook)(ctx);
				const auto end = std::chrono::steady_clock::now();
				WatchDuration(record.mod.get(), record.mod->Id(), where, start, end);
				return true;
			}
			catch (const std::exception& ex) {
				LOG_ERROR("[Framework] " << record.mod->Id() << "::" << where << " threw: " << ex.what() << std::endl);
			}
			catch (...) {
				LOG_ERROR("[Framework] " << record.mod->Id() << "::" << where << " threw unknown exception" << std::endl);
			}

			return false;
		}

		// The over-budget/cooldown decision lives in the pure watchdog; this only logs the result.
		void WatchDuration(const IMod* mod, std::string_view id, const char* where,
			std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point end) {
			const auto breach = watchdog.Observe(mod, where, end - start, end);
			if (!breach) return;

			LOG_WARNING("[Framework] " << id << "::" << where << " took " << breach->elapsedMs
				<< " ms on MainThread (budget " << breach->budgetMs
				<< " ms); hooks must not block - keybind dispatch and every other mod's tick stall while it runs" << std::endl);

			if (breach->suppressed > 0) {
				LOG_WARNING("[Framework]   (" << breach->suppressed << " more slow runs of " << id << "::" << where
					<< " were suppressed since the last warning)" << std::endl);
			}
		}

		// nullopt when IsEnabled threw: the caller faults the mod like any other hook.
		std::optional<bool> IsRequestedSafe(Record& record) {
			ctx.currentMod = record.mod.get();

			try {
				return record.mod->IsEnabled(ctx);
			}
			catch (const std::exception& ex) {
				LOG_ERROR("[Framework] " << record.mod->Id() << "::IsEnabled threw: " << ex.what() << std::endl);
			}
			catch (...) {
				LOG_ERROR("[Framework] " << record.mod->Id() << "::IsEnabled threw unknown exception" << std::endl);
			}

			return std::nullopt;
		}

		void Fault(Record& record, const char* reason) {
			LOG_ERROR("[Framework] " << record.mod->Id() << " faulted (" << reason << "); it will no longer run" << std::endl);

			record.state = ModState::Faulted;
			Unregister(record.mod.get());
		}

		// Drops what a mod registered at runtime. Its settings schema stays until Shutdown: Settings
		// reloads read every key from the schema, so a faulted mod's keys would otherwise vanish.
		void Unregister(const IMod* mod) {
			Commands().RemoveMod(mod);
			Hud().RemoveMod(mod);
			Menus().RemoveMod(mod);
			Draw().RemoveMod(mod);
			AudioInput().RemoveMod(mod);
			Objects().RemoveMod(mod);
			watchdog.Forget(mod);
		}

		// Best-effort revert of live game state before a mod leaves Active.
		bool Revert(Record& record) {
			if (record.inSong) {
				Invoke(record, &IMod::OnSongExit, "OnSongExit");
				record.inSong = false;
			}

			return Invoke(record, &IMod::OnDisabled, "OnDisabled");
		}

		// Leaves Active: revert live game state immediately (render callbacks aren't waited for; see
		// ModState), then settle into Inactive - or Faulted when the teardown is itself a fault.
		void BeginTeardown(Record& record, DeactivationReason reason) {
			if (!Revert(record))
				reason = DeactivationReason::Faulted;

			// Unlike command bindings, a HUD element is meaningless once the mod stops ticking,
			// so drop it on every deactivation. The mod re-publishes on its next active tick. Its changes to the
			// game's objects go the same way.
			Hud().RemoveMod(record.mod.get());
			Objects().RemoveMod(record.mod.get());

			const ModState target = TeardownTargetState(reason);
			if (target == ModState::Faulted) {
				Unregister(record.mod.get());
			}

			record.state = target;
			LOG_INFO("[Framework] " << record.mod->Id() << TeardownLogOutcome(reason) << std::endl);
		}

		// Fault an already-active mod: best-effort revert, then terminal Faulted.
		void EscalateToFaulted(Record& record) {
			if (record.state == ModState::Active) {
				BeginTeardown(record, DeactivationReason::Faulted);
			}
		}

		// An Inactive mod (initialized, not active) has no live game state to revert, so fault it
		// straight away; an Active one gets a best-effort revert first.
		void FaultSettled(Record& record, const char* reason) {
			if (record.state == ModState::Inactive) {
				Fault(record, reason);
			}
			else {
				EscalateToFaulted(record);
			}
		}

		void HandleCommandFaults() {
			for (const IMod* mod : Commands().TakeFaultedMods()) {
				Record* record = FindByMod(mod);
				if (!record) continue;

				FaultSettled(*record, "threw in a command");
			}

			HandleRenderFaults();
			HandleAudioFaults();
		}

		// The render thread already stopped calling the mod; fault it here like a command.
		void HandleRenderFaults() {
			for (const RenderFault& fault : Draw().TakeFaults()) {
				LOG_ERROR("[Framework] " << (fault.owner ? fault.owner->Id() : "host") << " " << fault.where
					<< " threw on the render thread: " << fault.detail << std::endl);

				Record* record = fault.owner ? FindByMod(fault.owner) : nullptr;
				if (!record) continue;

				if (record->state == ModState::Inactive || record->state == ModState::Active) {
					FaultSettled(*record, "threw on the render thread");
				}
				else {
					// Already faulted or shut down (a before-reset callback outlives both): clear the render-side mark,
					// or a retry would stay off the render thread for good.
					Draw().RemoveMod(fault.owner);
				}
			}
		}

		// The audio thread already stopped calling the processor; fault its owner like a render fault.
		void HandleAudioFaults() {
			for (const AudioFault& fault : AudioInput().TakeFaults()) {
				LOG_ERROR("[Framework] " << (fault.owner ? fault.owner->Id() : "host") << " on audio input " << fault.input
					<< ": " << fault.detail << std::endl);

				Record* record = fault.owner ? FindByMod(fault.owner) : nullptr;
				if (record && (record->state == ModState::Inactive || record->state == ModState::Active))
					FaultSettled(*record, "faulted on the audio thread");
			}

			for (const IMod* owner : Playback().TakeCrashed()) {
				LOG_ERROR("[Framework] " << (owner ? owner->Id() : "host") << " crashed or failed while it processed what the game plays"
					<< std::endl);

				Record* record = owner ? FindByMod(owner) : nullptr;
				if (record && (record->state == ModState::Inactive || record->state == ModState::Active))
					FaultSettled(*record, "crashed or failed on an audio thread");
			}
		}

		Record* FindByMod(const IMod* mod) {
			for (auto& record : records) {
				if (record.mod.get() == mod) {
					return &record;
				}
			}

			return nullptr;
		}

		// Single source of command-owner availability: the router asks this instead of caching its
		// own initialized/active bits. Reproduces the retired mirror exactly:
		//   Active   -> available for both Active and Initialized bindings
		//   Inactive -> Initialized-only (user-disabled or conflict-suppressed, still initialized)
		//   Registered / Faulted / unknown -> unavailable
		bool IsOwnerAvailable(const IMod* mod, Availability required) {
			const Record* record = FindByMod(mod);
			if (!record) return false;

			switch (record->state) {
			case ModState::Active:
				return true;
			case ModState::Inactive:
				return required == Availability::Initialized;
			default: // Registered, Faulted
				return false;
			}
		}

		void Activate(Record& record) {
			if (!Invoke(record, &IMod::OnEnabled, "OnEnabled")) {
				Fault(record, "threw in OnEnabled");
				return;
			}

			record.state = ModState::Active;
			LOG_INFO("[Framework] " << record.mod->Id() << " activated" << std::endl);
		}

		// Runs an active-only hook; on throw, tear down (best-effort revert) and fault immediately.
		bool InvokeActive(Record& record, Hook hook, const char* where) {
			if (Invoke(record, hook, where)) {
				return true;
			}

			BeginTeardown(record, DeactivationReason::Faulted);
			return false;
		}

		void ReconcileSongAndTick(Record& record, GamePhase phase) {
			const bool songPhase = phase == GamePhase::Song;

			if (songPhase && !record.inSong) {
				if (!InvokeActive(record, &IMod::OnSongEnter, "OnSongEnter")) return;
				record.inSong = true;
			}
			else if (!songPhase && record.inSong) {
				record.inSong = false; // First: a throw tears down, and that revert mustn't exit the song again.
				if (!InvokeActive(record, &IMod::OnSongExit, "OnSongExit")) return;
			}

			if (!InvokeActive(record, &IMod::OnTick, "OnTick")) return;
			if (phase == GamePhase::Menu && !InvokeActive(record, &IMod::OnMenuTick, "OnMenuTick")) return;
			if (phase == GamePhase::Song) InvokeActive(record, &IMod::OnSongTick, "OnSongTick");
		}

		void DrainSettings() {
			auto batch = Inbox().DrainSettings();
			if (batch.empty()) return;

			for (auto& apply : batch) {
				try {
					apply();
				}
				catch (...) {
					LOG_ERROR("[Framework] a queued settings update threw while applying" << std::endl);
				}
			}

			// Only settled Inactive/Active mods are notified (Registered isn't initialized yet;
			// Faulted is terminal). A mod suppressed this tick reverts synchronously below. A throw faults
			// like any other hook; an Active mod gets its best-effort revert first.
			for (auto& record : records) {
				if (record.state == ModState::Active) {
					InvokeActive(record, &IMod::OnSettingsChanged, "OnSettingsChanged");
				}
				else if (record.state == ModState::Inactive && !Invoke(record, &IMod::OnSettingsChanged, "OnSettingsChanged")) {
					Fault(record, "threw in OnSettingsChanged");
				}
			}

			Commands().RefreshDiagnostics();
		}

		bool IsResolutionEligible(ModState state) const {
			return state == ModState::Inactive || state == ModState::Active;
		}

		void BuildResourceIndexIfNeeded() {
			if (!resourceIndexDirty) return;

			exclusiveResourcesByMod.assign(records.size(), {});

			for (size_t i = 0; i < records.size(); ++i) {
				for (std::string_view resource : records[i].mod->ClaimsExclusive()) {
					auto& resources = exclusiveResourcesByMod[i];
					const std::string owned(resource);

					if (std::ranges::find(resources, owned) == resources.end()) {
						resources.push_back(owned);
					}
				}
			}

			resourceIndexDirty = false;
		}

		ActivationMask ComputeRequestedActive() {
			ActivationMask requestedActive(records.size(), 0);

			for (size_t i = 0; i < records.size(); ++i) {
				if (!IsResolutionEligible(records[i].state)) continue;

				const auto requested = IsRequestedSafe(records[i]);
				if (requested) {
					requestedActive[i] = *requested;
				}
				else {
					FaultSettled(records[i], "threw in IsEnabled"); // Out of resolution from here on, as Faulted.
				}
			}

			return requestedActive;
		}

		ActivationMask SelectActiveMods(const ActivationMask& requestedActive, const std::unordered_set<std::string>& initiallyReserved = {}) {
			std::vector<Resolver::Candidate> candidates(records.size());
			
			for (size_t i = 0; i < records.size(); ++i) {
				Resolver::Candidate& candidate = candidates[i];
				candidate.id = records[i].mod->Id();
				candidate.priority = records[i].mod->Priority();
				candidate.exclusiveResources = &exclusiveResourcesByMod[i];
				candidate.requested = requestedActive[i] && IsResolutionEligible(records[i].state);
			}

			return Resolver::Resolve(candidates, initiallyReserved);
		}

		// Publish the selected winners' exclusive resources to the ledger so CC effects see what the
		// registry currently holds. Flattens each winner's resource list into one owner-wide claim.
		void PublishSelectedResources(const ActivationMask& selectedActive) {
			std::vector<std::string> winnerResources;

			for (size_t i = 0; i < records.size(); ++i) {
				if (!selectedActive[i]) continue;
				const auto& res = exclusiveResourcesByMod[i];
				winnerResources.insert(winnerResources.end(), res.begin(), res.end());
			}

			Ledger().Publish(&registryOwner, std::move(winnerResources));
		}

		// The ledger goes out before OnEnabled runs; a winner that faulted since holds nothing, so drop its
		// claim now rather than leave CC effects blocked on it until the next tick.
		void DropFaultedWinners(const ActivationMask& selectedActive) {
			ActivationMask stillActive = selectedActive;
			bool changed = false;

			for (size_t i = 0; i < records.size(); ++i) {
				if (stillActive[i] && records[i].state != ModState::Active) {
					stillActive[i] = 0;
					changed = true;
				}
			}

			if (changed) PublishSelectedResources(stillActive);
		}

		// Tear down every Active mod the resolver did not select. Reverts run synchronously, so a
		// suppressed mod releases its exclusive resources before any replacement is activated.
		void BeginOutgoingTeardowns(const ActivationMask& requestedActive, const ActivationMask& selectedActive) {
			for (size_t i = 0; i < records.size(); ++i) {
				auto& record = records[i];

				if (record.state == ModState::Active && !selectedActive[i]) {
					const DeactivationReason reason = requestedActive[i]
						? DeactivationReason::Suppressed
						: DeactivationReason::Disabled;
					BeginTeardown(record, reason);
				}
			}
		}

		void ActivateAndTickSelected(const ActivationMask& selectedActive, GamePhase phase) {
			for (size_t i = 0; i < records.size(); ++i) {
				auto& record = records[i];

				if (!selectedActive[i]) continue;

				if (record.state != ModState::Active) Activate(record);
				if (record.state == ModState::Active) ReconcileSongAndTick(record, phase);
			}
		}

		void PublishMenuAvailability() {
			std::unordered_map<const IMod*, Availability> avail;
			avail.reserve(records.size());
			for (const auto& record : records) {
				if (record.state == ModState::Active) {
					avail.emplace(record.mod.get(), Availability::Active);
				}
				else if (record.state == ModState::Inactive) {
					avail.emplace(record.mod.get(), Availability::Initialized);
				}
			}
			Menus().PublishAvailability(std::move(avail));
		}

		void PublishDrawActive() {
			const auto isActive = [this](const IMod* mod) {
				return IsOwnerAvailable(mod, Availability::Active);
			};
			Draw().RebuildActive(isActive);
			AudioInput().PublishActive(isActive);
			Playback().PublishActive(isActive);
		}

		// Without requestedActive (i.e. outside a resolved Tick) every Inactive mod reads Disabled,
		// corrected on the first tick.
		void PublishStatus(const ActivationMask* requestedActive) {
			std::vector<ModStatus> snapshot;
			snapshot.reserve(records.size());

			for (size_t i = 0; i < records.size(); ++i) {
				const bool requested = requestedActive && i < requestedActive->size() && (*requestedActive)[i];

				ModStatus status;
				status.id = std::string(records[i].mod->Id());
				status.kind = StatusKindFor(records[i].state, requested);
				status.inSong = records[i].inSong;
				status.priority = records[i].mod->Priority();
				if (i < exclusiveResourcesByMod.size()) {
					status.claimsExclusive = exclusiveResourcesByMod[i];
				}

				snapshot.push_back(std::move(status));
			}

			std::lock_guard<std::mutex> lock(statusMutex);
			publishedStatus = std::move(snapshot);
		}

		std::vector<ModStatus> StatusSnapshot() const {
			std::lock_guard<std::mutex> lock(statusMutex);
			return publishedStatus;
		}

		// Reset every Faulted mod to Registered and re-run OnInitialize, mirroring DispatchInitialize.
		// A mod that faulted in OnEnabled may have left partial game state; retry is best-effort.
		void RetryFaultedMods() {
			for (auto& record : records) {
				if (record.state != ModState::Faulted) continue;

				record.state = ModState::Registered;
				record.inSong = false;

				if (Invoke(record, &IMod::OnInitialize, "OnInitialize")) {
					record.state = ModState::Inactive;
					LOG_INFO("[Framework] " << record.mod->Id() << " retried" << std::endl);
				}
				else {
					Fault(record, "threw in OnInitialize on retry");
				}
			}
		}

		std::vector<Record> records;
		std::vector<Record> retired; // Shut-down mods, kept alive: a frame already in flight may still call their render callbacks.
		ModContext ctx;
		bool resourceIndexDirty = false;
		std::vector<std::vector<std::string>> exclusiveResourcesByMod;
		HookWatchdog watchdog{ kHookBudget, kHookWarnCooldown };

		mutable std::mutex statusMutex;   // MainThread writes, render thread reads.
		std::vector<ModStatus> publishedStatus;
		std::atomic<bool> retryFaultedRequested{ false };   // Set off-thread, consumed on the next Tick.
	};

	ModRegistry::ModRegistry() : impl(std::make_unique<Impl>()) {}
	ModRegistry::~ModRegistry() = default;

	void ModRegistry::InstantiatePending() {
		for (PendingRegistration* pending = g_modPendingHead; pending; pending = pending->next) {
			// SdkModRegistrar's registers the mod itself and returns none.
			if (std::unique_ptr<IMod> mod = pending->factory ? pending->factory() : nullptr)
				Register(std::move(mod));
		}
	}

	bool ModRegistry::Register(std::unique_ptr<IMod> mod) {
		const std::string_view id = mod->Id();

		if (std::ranges::any_of(impl->records, [id](const Impl::Record& r) { return r.mod->Id() == id; })) {
			LOG_ERROR("[Framework] Duplicate mod Id '" << id << "' - registration rejected" << std::endl);
			return false;
		}

		SettingDefs settings;
		try {
			settings = mod->Settings();
		}
		catch (const std::exception& e) {
			LOG_ERROR("[Framework] " << id << "::Settings threw: " << e.what() << " - registration rejected" << std::endl);
			return false;
		}

		std::string duplicateKey;
		if (!settings.empty() && !SettingsSchema().Register(mod.get(), settings, &duplicateKey)) {
			LOG_ERROR("[Framework] Duplicate setting key '" << duplicateKey << "' in mod '" << id << "' - registration rejected" << std::endl);
			return false;
		}

		LOG_INFO("[Framework] Registered mod: " << id << std::endl);
		impl->records.push_back(Impl::Record{ .mod = std::move(mod) });
		impl->resourceIndexDirty = true;
		return true;
	}

	void ModRegistry::DispatchInitialize() {
		for (auto& record : impl->records) {
			if (record.state != ModState::Registered) continue;

			if (impl->Invoke(record, &IMod::OnInitialize, "OnInitialize")) {
				record.state = ModState::Inactive;
			}
			else {
				impl->Fault(record, "threw in OnInitialize");
			}
		}

		Commands().RefreshDiagnostics();
		impl->PublishMenuAvailability();
		impl->PublishDrawActive();
		impl->BuildResourceIndexIfNeeded(); // So the pre-first-tick status view lists exclusive claims.
		impl->PublishStatus(nullptr);
	}

	void ModRegistry::DispatchCommands(GamePhase phase, bool gameLoaded) {
		impl->ctx.phase = phase;

		// Always drain the inbox so startup input isn't replayed later; the router discards it
		// when the game isn't loaded yet. The router resolves owner availability through the
		// registry (single source of lifecycle truth) rather than a cached mirror.
		const auto events = Inbox().DrainKeyEvents();
		Commands().DispatchPending(impl->ctx, events, gameLoaded,
			[this](const IMod* mod, Availability required) { return impl->IsOwnerAvailable(mod, required); });
		impl->HandleCommandFaults();
	}

	void ModRegistry::EnqueueSettingsUpdate(std::function<void()> apply) {
		Inbox().PostSettingsUpdate(std::move(apply));
	}

	bool ModRegistry::Tick(GamePhase phase) {
		impl->ctx.phase = phase;
		Objects().SetInSong(phase == GamePhase::Song);
		impl->ctx.fastTickRequested = false; // Reset before the pass; mods re-raise it from their tick hooks.

		if (impl->retryFaultedRequested.exchange(false)) {
			impl->RetryFaultedMods(); // Recovered mods settle into this pass's resolution below.
		}

		impl->HandleCommandFaults();
		impl->DrainSettings();
		impl->BuildResourceIndexIfNeeded();

		// Snapshot CC's live holdings before computing (read-seed → compute unlocked → publish).
		const auto ccHeld = Ledger().HeldExcluding(&registryOwner);
		const auto requestedActive = impl->ComputeRequestedActive();
		const auto selectedActive = impl->SelectActiveMods(requestedActive, ccHeld);
		impl->PublishSelectedResources(selectedActive);

		// Outgoing teardowns run before any activation so a replacement cannot acquire an exclusive
		// resource the outgoing mod hasn't released; reverts are synchronous, so one pass suffices.
		impl->BeginOutgoingTeardowns(requestedActive, selectedActive);
		impl->ActivateAndTickSelected(selectedActive, phase);
		impl->DropFaultedWinners(selectedActive);
		impl->PublishMenuAvailability();
		impl->PublishDrawActive();
		impl->PublishStatus(&requestedActive);

		return impl->ctx.fastTickRequested; // Aggregate over the pass: did any mod ask for a tighter interval?
	}

	bool ModRegistry::IsOwnerAvailable(const IMod* mod, Availability required) const {
		return impl->IsOwnerAvailable(mod, required);
	}

	std::vector<ModStatus> ModRegistry::StatusSnapshot() const {
		return impl->StatusSnapshot();
	}

	void ModRegistry::RequestRetryFaulted() {
		impl->retryFaultedRequested.store(true);
	}

	void ModRegistry::Shutdown() {
		Draw().RebuildActive([](const IMod*) { return false; });
		AudioInput().PublishActive([](const IMod*) { return false; });
		Playback().PublishActive([](const IMod*) { return false; });
		Objects().SetInSong(false);

		for (auto& record : impl->records) {
			if (record.state == ModState::Registered)
				continue;

			if (record.state == ModState::Active) {
				impl->Revert(record);
			}

			impl->Invoke(record, &IMod::OnShutdown, "OnShutdown");
			impl->Unregister(record.mod.get());
			SettingsSchema().RemoveMod(record.mod.get());
		}

		std::ranges::move(impl->records, std::back_inserter(impl->retired));
		impl->records.clear();
		Ledger().Release(&registryOwner);
		Menus().PublishAvailability({});
		impl->PublishStatus(nullptr);
	}

	ModRegistry& Registry() {
		static ModRegistry instance;
		return instance;
	}
}

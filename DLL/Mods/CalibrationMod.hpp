#pragma once

#include "../Framework/Framework.hpp"
#include "../MemUtil.hpp"
#include "../InstrumentPolicy.hpp"
#include "../PickupTrainingFile.hpp"
#include "PickupWorker.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <filesystem>
#include <string>
#include <string_view>

class CalibrationMod : public Framework::IMod {
public:
	MOD_ID(CalibrationMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnInitialize(Framework::ModContext& c) override;
	static void InstallSustainHold();
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnSongEnter(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;
	static bool OverlayVisible() noexcept;
	static bool InstrumentPanelVisible() noexcept;
	static bool InstrumentPanelWantsInput() noexcept;
	static bool PickupChipVisible() noexcept;

private:
	static bool InstrumentPanelShown() noexcept;

private:
	bool InstallHooks();
	void DrawOverlay();
	void DrawInstrumentPanel();
	void UpdateCaptureEndpoint();
	void UpdateEarlyInputLabels();
	void SetPlayerInputLine(std::uint32_t player, std::string_view line) noexcept;
	void CopyPlayerInputLine(std::uint32_t player, char* destination, std::size_t capacity) const noexcept;
	bool DrawInstrumentSelector(float unit, bool& selected);
	void QueueInstrumentApply();
	void PublishGateParameters();
	bool CommitInstrumentRename();
	void UpdateInstrumentCalibration(const std::string& menu);
	std::size_t instrumentCalibrationIndex_ = 0;
	std::size_t instrumentCalibrationPosition_ = 0;
	bool instrumentCalibrationPending_ = false;
	std::string instrumentCalibrationStatus_;
	std::uint32_t resultInstrumentTick_ = 0;
	std::string resultInstrumentName_;
	std::string resultInstrumentPosition_;
	void LoadInstruments();
	void LoadPickupTraining();
	void AssignInstrumentIds();
	void StartPickupWorker();
	void BeginGhostTraining();
	void PublishPickupSong();
	void ApplyPickupAutoRequest();
	void DrawPickupChip();
	const std::string& PickupChipStatus(const PickupWorker::ProgressView& view, const InstrumentPolicy::Instrument& instrument);
	std::uint64_t pickupChipKey_ = ~0ull;
	std::string pickupChipStatus_;
	void PublishPickupConfig() noexcept;
	void ApplyPickupDecision();
	void SaveInstruments();
	void MarkInstrumentsDirty();
	void FlushInstruments(bool now);
	bool instrumentsDirty_ = false;
	std::uint32_t instrumentsDirtyTick_ = 0;
	std::filesystem::path instrumentFile_;
	bool instrumentFileWritable_ = true;
	std::string instrumentFileStatus_;
	bool instrumentDefaultInitialized_ = false;
	bool instrumentRenaming_ = false;
	bool instrumentRenameFocus_ = false;
	std::array<char, InstrumentPolicy::kMaximumNameBytes + 1> instrumentName_{};
	InstrumentPolicy::ProfileFile instruments_ = InstrumentPolicy::DefaultFile();
	std::filesystem::path pickupTrainingFile_;
	// False when the file was refused at boot, so it is never written over.
	bool pickupTrainingWritable_ = true;
	PickupTrainingFile::TrainingFile pickupTraining_;
	PickupWorker pickupWorker_;
	// Render thread: the position Auto set and nothing has changed since, so notes on it label no rows.
	bool pickupAutoChosen_ = false;
	std::size_t pickupPublishedPosition_ = 0;
	std::uint32_t pickupPublishedInstrument_ = 0;
	std::size_t pickupManualPosition_ = 0;
	std::uint32_t pickupTrainingSaves_ = 0;
	std::size_t instrumentPosition_ = 4;
	static constexpr std::size_t kInterfaceLineCapacity = 128;
	std::array<std::array<std::atomic<char>, kInterfaceLineCapacity>, 2> playerInputLines_{};
	std::array<std::atomic<std::size_t>, 2> playerInputLineLengths_{};
	std::array<std::string, 2> earlyInputLabels_{};
	std::uint32_t lastEarlyInputRefreshTick_ = 0;
	int captureEndpointClassifiedInputId_ = -1;
	bool captureEndpointClassifiedWithRsAsio_ = false;
	bool captureEndpointLogged_ = false;
	bool captureEndpointKnown_ = false;
	void DrawPlayerPanel(std::uint32_t player, const char* windowId, float left, float top,
		float width, float unit, float visibility, bool multiplayer);
	void DrawResults(std::uint32_t screenLastSeen);

	std::uint32_t lastMultiplayerTick_ = 0;
	std::uint32_t resultNotBefore_ = 0;
	std::unique_ptr<MemUtil::PreparedPatchSet> patches_;
	bool hooksInstalled_ = false;
	float visibility_ = 0.0f;
	std::uint32_t lastLoggedState_ = 0xFFFFFFFF;
};

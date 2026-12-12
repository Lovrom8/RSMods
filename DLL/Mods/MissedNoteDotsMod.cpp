#include "../stdafx.h"
#include "MissedNoteDotsMod.hpp"

#include "../D3D/D3D.hpp"
#include "../GameState.hpp"
#include "../MemUtil.hpp"
#include "../Offsets.hpp"
#include "../SongTimer.hpp"
#include "../VersioningStruct.h"
#include "DrawMeshTags.hpp"

#include <cstdarg>

using Framework::DrawContext;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::DrawResult;
using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "MissedNoteDotsEnabled";

	// Seconds between a note's time and the frame the game counts it as missed.
	constexpr float kJudgementLag = 0.10f;

	// Dot size and its gap below the skyline, as fractions of the window height.
	constexpr float kDotRadius = 0.0035f;
	constexpr float kDotGap = 0.004f;

	// Reading a vertex buffer back can stall the GPU, so the skyline is re-measured only this often.
	constexpr unsigned int kMeasureEveryFrames = 30;

	constexpr size_t kMaxDots = 8192;

	// Reserved up front so reading a song's phrases on the render thread never allocates.
	constexpr size_t kMaxPhraseIterations = 4096;

	// The session's parsed arrangement: [session + 0x78], where session = [[exe + ptr_timer] + 0xB0].
	// Read on the September 2022 Remastered build; Learn & Play has no entry, so the mod stays idle there.
	VersioningStruct<uintptr_t> songField = { { 0x78, 0 } };

	// Offsets inside the arrangement.
	constexpr uintptr_t kPhraseIterationsBegin = 0x64;
	constexpr uintptr_t kSongLength = 0x148;

	// The skyline's purple phrase bars and the orange section line under them.
	enum SkylinePart { Bars, SectionLine };

	uintptr_t ReadSongObject() {
		const uintptr_t field = songField;
		if (!field)
			return 0;

		const std::array<unsigned int, 2> offsets{ 0xB0, static_cast<unsigned int>(field) };
		const uintptr_t address = MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_timer, offsets, true);

		uintptr_t object = 0;
		if (!address || !MemUtil::TryRead(address, object))
			return 0;

		return object;
	}

	bool ReadMissTotals(int32_t& missed, int32_t& hit) {
		const bool scoreAttack = GameState::Menus::IsInScoreAttackModes();
		const uintptr_t data = scoreAttack
			? MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_scoreAttackNoteData, Offsets::ptr_scoreAttackNoteDataOffsets, true)
			: MemUtil::FindDMAAddy(Offsets::baseHandle + Offsets::ptr_noteData, Offsets::ptr_noteDataOffsets, true);
		if (!data)
			return false;

		const uintptr_t hitOffset = scoreAttack ? 0x4C : 0x30;
		const uintptr_t missedOffset = scoreAttack ? 0x50 : 0x40;
		const bool read = MemUtil::TryRead(data + hitOffset, hit) && MemUtil::TryRead(data + missedOffset, missed);

		return read && hit >= 0 && missed >= 0;
	}

	/// Byte offset of POSITION in stream 0, or -1 when it isn't a float position.
	int FloatPositionOffset(IDirect3DDevice9* device) {
		IDirect3DVertexDeclaration9* declaration = nullptr;
		if (FAILED(device->GetVertexDeclaration(&declaration)) || !declaration)
			return -1;

		D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1];
		UINT count = 0;
		int offset = -1;
		if (SUCCEEDED(declaration->GetDeclaration(elements, &count))) {
			for (UINT i = 0; i < count && elements[i].Stream != 0xFF; i++) {
				const bool position = elements[i].Stream == 0 && elements[i].Usage == D3DDECLUSAGE_POSITION && elements[i].UsageIndex == 0;
				const bool floats = elements[i].Type >= D3DDECLTYPE_FLOAT2 && elements[i].Type <= D3DDECLTYPE_FLOAT4;
				if (position && floats) {
					offset = elements[i].Offset;
					break;
				}
			}
		}

		declaration->Release();
		return offset;
	}

	/// Reading a write-only buffer back is undefined and fails on some drivers and on DXVK.
	bool CanReadVertices(IDirect3DVertexBuffer9* buffer, UINT end) {
		D3DVERTEXBUFFER_DESC description{};
		if (FAILED(buffer->GetDesc(&description)))
			return false;

		const bool writeOnly = (description.Usage & D3DUSAGE_WRITEONLY) != 0;
		const bool inside = end <= description.Size;

		return !writeOnly && inside;
	}
}

void MissedNoteDotsMod::Bounds::Add(float x, float y) {
	left = (std::min)(left, x);
	right = (std::max)(right, x);
	top = (std::min)(top, y);
	bottom = (std::max)(bottom, y);
}

SettingDefs MissedNoteDotsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, kEnabled, "Missed Note Dots", "Toggle Switches", "Toggle Switches", "off")
			.Hint("Puts a white dot under the skyline at each note you miss, so you can see where in the song the misses were.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
	};
}

bool MissedNoteDotsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void MissedNoteDotsMod::OnInitialize(ModContext& c) {
	dots_.reserve(kMaxDots);
	iterations_.reserve(kMaxPhraseIterations);

	c.Draw().Register("MissedNoteDots", 0, DrawPath::Indexed, [this](DrawContext& ctx) {
		return OnDraw(ctx);
	});

	c.Menu().RegisterOverlay("missed-note-dots", 0, [this] {
		OnFrame();
		DrawDots();
	});
}

void MissedNoteDotsMod::OnEnabled(ModContext&) {
	// Misses made while the mod was off must not all land on the next frame.
	resetMissCount_.store(true, std::memory_order_release);
}

// ---- Skyline geometry (render thread, inside DrawIndexedPrimitive) ---------------------------------

DrawResult MissedNoteDotsMod::OnDraw(DrawContext& ctx) {
	const bool candidate = ctx.inSong && songObject_ != 0 && ctx.mesh.Stride == 16;
	if (!candidate)
		return { DrawOutcome::Pass };

	if (!DrawMesh::StageMatchesAny(ctx, 1, { D3D::Crc::SkylinePurple, D3D::Crc::SkylineOrange }))
		return { DrawOutcome::Pass };

	// The skyline is drawn with the PhraseInfo shader, whose positions are baked in [0, 1] screen space.
	const int part = ctx.StageCRC(1) == D3D::Crc::SkylinePurple ? Bars : SectionLine;

	skylineDrawnThisFrame_ = true;

	if (measuringThisFrame_)
		MeasureDraw(ctx, part);

	return { DrawOutcome::Pass };
}

void MissedNoteDotsMod::MeasureDraw(DrawContext& ctx, int part) {
	const int positionOffset = FloatPositionOffset(ctx.device);
	if (positionOffset < 0)
		return;

	IDirect3DVertexBuffer9* buffer = nullptr;
	UINT streamOffset = 0;
	UINT stride = 0;
	if (FAILED(ctx.device->GetStreamSource(0, &buffer, &streamOffset, &stride)) || !buffer)
		return;

	const UINT first = static_cast<UINT>(ctx.baseVertexIndex) + ctx.minVertexIndex;
	const UINT count = (std::min)(ctx.mesh.NumVertices, 4096u);
	const UINT lockOffset = streamOffset + first * stride;
	const UINT lockSize = count * stride;
	if (!CanReadVertices(buffer, lockOffset + lockSize) || static_cast<UINT>(positionOffset) + 2 * sizeof(float) > stride) {
		buffer->Release();
		return;
	}

	void* data = nullptr;
	if (FAILED(buffer->Lock(lockOffset, lockSize, &data, D3DLOCK_READONLY)) || !data) {
		buffer->Release();
		return;
	}

	D3DVIEWPORT9 viewport{};
	ctx.device->GetViewport(&viewport);

	// Each bar or line segment is a quad: four vertices in a row.
	const BYTE* bytes = static_cast<const BYTE*>(data);
	const UINT perQuad = count % 4 == 0 ? 4 : count;
	for (UINT quadStart = 0; quadStart < count; quadStart += perQuad) {
		Bounds quad;
		for (UINT v = quadStart; v < quadStart + perQuad; v++) {
			const float* position = reinterpret_cast<const float*>(bytes + v * stride + positionOffset);
			quad.Add(viewport.X + position[0] * viewport.Width, viewport.Y + position[1] * viewport.Height);
		}

		frameBounds_[part].Add(quad.left, quad.top);
		frameBounds_[part].Add(quad.right, quad.bottom);
		if (part == Bars)
			AddSlot(quad.left, quad.right);
	}

	buffer->Unlock();
	buffer->Release();
}

// ---- Once per frame (render thread, inside the ImGui frame) ----------------------------------------

void MissedNoteDotsMod::OnFrame() {
	CloseFrameBounds();
	FollowSong();
	TrackMisses();
}

void MissedNoteDotsMod::CloseFrameBounds() {
	frameNumber_++;

	// The dots go under the orange section line, along the purple phrase bars.
	const Bounds& bars = frameBounds_[Bars];
	const Bounds& line = frameBounds_[SectionLine];
	if (measuringThisFrame_ && bars.Valid()) {
		lastMeasuredFrame_ = frameNumber_;

		const bool firstMeasure = !skyline_.Valid();
		const bool barCountChanged = slotCount_ != frameSlotCount_;
		const bool edgesMoved = std::fabs(skyline_.left - bars.left) > 1.f || std::fabs(skyline_.right - bars.right) > 1.f;
		const bool moved = firstMeasure || barCountChanged || edgesMoved;
		skyline_ = bars;
		dotsTop_ = line.Valid() ? line.bottom : bars.bottom;
		slots_ = frameSlots_;
		slotCount_ = frameSlotCount_;

		if (moved) {
			Log("skyline: %u bars at x %.1f..%.1f, section line bottom at y %.1f", static_cast<unsigned int>(slotCount_), bars.left, bars.right, dotsTop_);
			MatchSlotsToPhrases();
		}
	}

	framesSinceSkyline_ = skylineDrawnThisFrame_ ? 0 : (std::min)(framesSinceSkyline_ + 1, 1000);
	skylineDrawnThisFrame_ = false;
	frameBounds_.fill(Bounds{});
	frameSlotCount_ = 0;

	measuringThisFrame_ = !skyline_.Valid() || frameNumber_ - lastMeasuredFrame_ >= kMeasureEveryFrames;
}

void MissedNoteDotsMod::AddSlot(float left, float right) {
	for (size_t i = 0; i < frameSlotCount_; i++) {
		if (std::fabs(frameSlots_[i].left - left) < 1.f)
			return;
	}

	if (frameSlotCount_ == kMaxSlots)
		return;

	size_t at = frameSlotCount_;
	while (at > 0 && frameSlots_[at - 1].left > left) {
		frameSlots_[at] = frameSlots_[at - 1];
		at--;
	}
	frameSlots_[at] = { left, right };
	frameSlotCount_++;
}

/// Finds which run of phrase iterations the bars show, by comparing each bar's share of the
/// skyline's width with each iteration's share of the time. The phrases at either end without a
/// bar (the count-in and END) are the usual difference.
void MissedNoteDotsMod::MatchSlotsToPhrases() {
	slotsMatched_ = false;
	const size_t phrases = iterations_.size();
	if (slotCount_ == 0 || phrases < slotCount_)
		return;

	const float width = slots_[slotCount_ - 1].right - slots_[0].left;
	float bestScore = FLT_MAX;
	for (size_t first = 0; first + slotCount_ <= phrases; first++) {
		const float duration = iterations_[first + slotCount_ - 1].next - iterations_[first].start;
		if (duration <= 0.f)
			continue;

		float score = 0.f;
		for (size_t i = 0; i < slotCount_; i++) {
			const auto& phrase = iterations_[first + i];
			const float barShare = (slots_[i].right - slots_[i].left) / width;
			const float timeShare = (phrase.next - phrase.start) / duration;
			score += std::fabs(barShare - timeShare);
		}

		if (score < bestScore) {
			bestScore = score;
			firstMatched_ = first;
		}
	}

	slotsMatched_ = bestScore < 0.25f;
	Log("bars matched to phrase iterations %u..%u of %u (difference %.3f): %s", static_cast<unsigned int>(firstMatched_),
		static_cast<unsigned int>(firstMatched_ + slotCount_ - 1), static_cast<unsigned int>(phrases), bestScore,
		slotsMatched_ ? "placing dots per bar" : "too different, placing dots along the whole skyline");
}

float MissedNoteDotsMod::TimeToX(float time) const {
	if (slotsMatched_) {
		const auto& firstPhrase = iterations_[firstMatched_];
		if (time <= firstPhrase.start)
			return slots_[0].left;

		for (size_t i = 0; i < slotCount_; i++) {
			const auto& phrase = iterations_[firstMatched_ + i];
			if (time < phrase.next) {
				const float along = (time - phrase.start) / (std::max)(0.001f, phrase.next - phrase.start);
				return slots_[i].left + along * (slots_[i].right - slots_[i].left);
			}
		}

		return slots_[slotCount_ - 1].right;
	}

	const float along = std::clamp((time - timeStart_) / (songLength_ - timeStart_), 0.f, 1.f);
	return skyline_.left + along * (skyline_.right - skyline_.left);
}

void MissedNoteDotsMod::FollowSong() {
	const uintptr_t object = GameState::IsInSong() ? ReadSongObject() : 0;
	if (object == songObject_)
		return;

	ResetSongState();
	songObject_ = object;
	if (!object)
		return;

	std::array<uintptr_t, 2> iterations{};
	const bool read = MemUtil::TryRead(object + kSongLength, songLength_)
		&& MemUtil::TryRead(object + kPhraseIterationsBegin, iterations);
	const size_t iterationCount = iterations[1] > iterations[0] ? (iterations[1] - iterations[0]) / sizeof(PhraseIteration) : 0;
	if (iterationCount && iterationCount <= kMaxPhraseIterations) {
		iterations_.resize(iterationCount);
		if (!MemUtil::TryReadBytes(iterations[0], iterations_.data(), iterationCount * sizeof(PhraseIteration)))
			iterations_.clear();
	}
	if (!iterations_.empty())
		timeStart_ = iterations_.front().start;

	if (!read || songLength_ <= 0.f || songLength_ > 7200.f) {
		Log("song object %08x did not read as an arrangement", static_cast<unsigned int>(object));
		songLength_ = 0.f;
		return;
	}

	Log("song: length %.2f s, %u phrase iterations, first at %.2f s", songLength_, static_cast<unsigned int>(iterationCount), timeStart_);
}

void MissedNoteDotsMod::ResetSongState() {
	songObject_ = 0;
	songLength_ = 0.f;
	timeStart_ = 0.f;
	dots_.clear();
	iterations_.clear();
	lastMissed_ = -1;
	lastHit_ = -1;
	skyline_ = Bounds{};
	slotCount_ = 0;
	slotsMatched_ = false;
	measuringThisFrame_ = true;
}

void MissedNoteDotsMod::TrackMisses() {
	if (resetMissCount_.exchange(false, std::memory_order_acquire)) {
		lastMissed_ = -1;
		lastHit_ = -1;
	}

	if (songLength_ <= 0.f)
		return;

	int32_t missed = 0;
	int32_t hit = 0;
	if (!ReadMissTotals(missed, hit))
		return;

	const float now = SongTimer::SongTimer();
	const bool firstRead = lastMissed_ < 0;
	const bool restarted = !firstRead && (missed < lastMissed_ || hit < lastHit_);
	if (restarted) {
		dots_.clear();
	}
	else if (!firstRead && missed > lastMissed_) {
		const float at = (std::max)(0.f, now - kJudgementLag);
		for (int32_t i = lastMissed_; i < missed && dots_.size() < kMaxDots; i++)
			dots_.push_back(at);
	}

	lastMissed_ = missed;
	lastHit_ = hit;
}

void MissedNoteDotsMod::DrawDots() const {
	const bool skylineShown = framesSinceSkyline_ <= 2 && skyline_.Valid();
	const bool songMapped = songLength_ > timeStart_;
	if (dots_.empty() || !skylineShown || !songMapped)
		return;

	const float height = ImGui::GetIO().DisplaySize.y;
	const float radius = (std::max)(1.5f, kDotRadius * height);
	const float y = dotsTop_ + kDotGap * height + radius;

	ImDrawList* list = ImGui::GetBackgroundDrawList();
	for (const float time : dots_)
		list->AddCircleFilled(ImVec2(TimeToX(time), y), radius, IM_COL32_WHITE, 12);
}

// ---- Logging from the render thread ----------------------------------------------------------------

void MissedNoteDotsMod::Log(const char* format, ...) {
	va_list arguments;
	va_start(arguments, format);
	Framework::RenderLog().WriteV("MISSED NOTE DOTS", format, arguments);
	va_end(arguments);
}

static Framework::ModRegistrar<MissedNoteDotsMod> _missedNoteDotsModReg;

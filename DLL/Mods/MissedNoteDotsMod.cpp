#include "../stdafx.h"
#include "../SongSession.hpp"
#include "MissedNoteDotsMod.hpp"

#include "../D3D/D3D.hpp"
#include "../GameState.hpp"
#include "../MemUtil.hpp"
#include "../NoteData.h"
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

	// The skyline's purple phrase bars and the orange section line under them.
	enum SkylinePart { Bars, SectionLine };

	template <typename NoteData>
	bool ReadTotals(uintptr_t address, int32_t& missed, int32_t& hit) {
		NoteData data;
		if (!MemUtil::TryRead(address, data))
			return false;

		missed = data.getTotalMisses();
		hit = data.getTotalHits();
		return hit >= 0 && missed >= 0;
	}

	bool ReadMissTotals(uintptr_t player, int32_t& missed, int32_t& hit) {
		const bool scoreAttack = SongSession::IsScoreAttackPlayer(player);
		const uintptr_t data = SongSession::GetNoteDataForPlayer(player, scoreAttack);
		if (!data)
			return false;

		return scoreAttack
			? ReadTotals<ScoreAttackNoteData>(data, missed, hit)
			: ReadTotals<LearnASongNoteData>(data, missed, hit);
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

	bool IsInsideBuffer(IDirect3DVertexBuffer9* buffer, UINT end) {
		D3DVERTEXBUFFER_DESC description{};
		return SUCCEEDED(buffer->GetDesc(&description)) && end <= description.Size;
	}

	/// The game creates every vertex buffer write-only, so a driver may hand back anything when one is read.
	bool IsOnScreen(const float* position) {
		constexpr float kMargin = 0.5f;
		const auto near01 = [](float value) { return value >= -kMargin && value <= 1.f + kMargin; };
		return near01(position[0]) && near01(position[1]);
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
	iterations_.reserve(MissedNoteDots::kMaxPhraseTimings);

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

	if (measuringThisFrame_) {
		const char* failure = MeasureDraw(ctx, part);
		if (failure && !measureFailureLogged_) {
			Log("can't read the skyline, so no dots are drawn: %s", failure);
			measureFailureLogged_ = true;
		}
	}

	return { DrawOutcome::Pass };
}

const char* MissedNoteDotsMod::MeasureDraw(DrawContext& ctx, int part) {
	const int positionOffset = FloatPositionOffset(ctx.device);
	if (positionOffset < 0)
		return "its vertices have no float position";

	IDirect3DVertexBuffer9* buffer = nullptr;
	UINT streamOffset = 0;
	UINT stride = 0;
	if (FAILED(ctx.device->GetStreamSource(0, &buffer, &streamOffset, &stride)) || !buffer)
		return "the draw has no vertex buffer";

	const UINT first = static_cast<UINT>(ctx.call.baseVertexIndex) + ctx.call.minVertexIndex;
	const UINT count = (std::min)(ctx.mesh.NumVertices, 4096u);
	const UINT lockOffset = streamOffset + first * stride;
	const UINT lockSize = count * stride;
	if (!IsInsideBuffer(buffer, lockOffset + lockSize) || static_cast<UINT>(positionOffset) + 2 * sizeof(float) > stride) {
		buffer->Release();
		return "its vertices lie outside the buffer";
	}

	void* data = nullptr;
	if (FAILED(buffer->Lock(lockOffset, lockSize, &data, D3DLOCK_READONLY)) || !data) {
		buffer->Release();
		return "the buffer can't be locked";
	}

	D3DVIEWPORT9 viewport{};
	ctx.device->GetViewport(&viewport);

	// Each bar or line segment is a quad: four vertices in a row.
	const BYTE* bytes = static_cast<const BYTE*>(data);
	const UINT perQuad = count % 4 == 0 ? 4 : count;
	bool allOnScreen = true;
	for (UINT quadStart = 0; quadStart < count && allOnScreen; quadStart += perQuad) {
		Bounds quad;
		for (UINT v = quadStart; v < quadStart + perQuad; v++) {
			const float* position = reinterpret_cast<const float*>(bytes + v * stride + positionOffset);
			allOnScreen = allOnScreen && IsOnScreen(position);
			quad.Add(viewport.X + position[0] * viewport.Width, viewport.Y + position[1] * viewport.Height);
		}

		if (!allOnScreen)
			break;

		frameBounds_[part].Add(quad.left, quad.top);
		frameBounds_[part].Add(quad.right, quad.bottom);
		if (part == Bars)
			AddSlot(quad.left, quad.right);
	}

	buffer->Unlock();
	buffer->Release();
	return allOnScreen ? nullptr : "its positions aren't on the screen";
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
	if (measuringThisFrame_ && skylineDrawnThisFrame_)
		lastMeasuredFrame_ = frameNumber_;

	if (measuringThisFrame_ && bars.Valid()) {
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

	measuringThisFrame_ = frameNumber_ - lastMeasuredFrame_ >= kMeasureEveryFrames;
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
	const uintptr_t object = GameState::IsInSong() ? MissedNoteDots::GetSoloChart() : 0;
	if (object == songObject_)
		return;

	ResetSongState();
	if (!object)
		return;

	// The chart pointer can appear before deserialization finishes. Retry on the next frame.
	if (!MissedNoteDots::ReadChart(object, songLength_, iterations_) || object != MissedNoteDots::GetSoloChart()) {
		ResetSongState();
		return;
	}

	songObject_ = object;
	if (!iterations_.empty() && iterations_.front().start < songLength_)
		timeStart_ = iterations_.front().start;

	Log("song: length %.2f s, %u phrase iterations, first at %.2f s", songLength_, static_cast<unsigned int>(iterations_.size()), timeStart_);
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
	lastMeasuredFrame_ = frameNumber_ - kMeasureEveryFrames;
	measureFailureLogged_ = false;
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
	float now;
	// Use the same player for both reads without touching MainThread's menu string.
	const auto player = SongSession::GetCurrentPlayerPointer();
	if (!ReadMissTotals(player, missed, hit) || !SongSession::TryGetSongTimeForPlayer(player, now))
		return;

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

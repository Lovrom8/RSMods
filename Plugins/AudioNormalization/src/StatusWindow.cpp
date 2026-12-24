#include "StatusWindow.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "Lib/ImGUI/imgui.h"

namespace AudioNorm {
	namespace {
		// The graph's range.
		constexpr float kBottomLufs = -48.0f;
		constexpr float kTopLufs = 0.0f;

		constexpr double kSampleSeconds = 1.0 / 30.0;
		constexpr double kPeakSeconds = 0.9;
		constexpr float kPeakFallPerSecond = 20.0f;

		// The graph stays up between two previews.
		constexpr double kOverlaySeconds = 2.0;

		constexpr float kGainBarDb = 24.0f;
		constexpr float kLabelWidth = 68.0f;
		constexpr float kBarHeight = 11.0f;

		constexpr ImU32 kPanel = IM_COL32(16, 19, 24, 235);
		constexpr ImU32 kPanelEdge = IM_COL32(65, 72, 85, 220);
		constexpr ImU32 kGridLine = IM_COL32(255, 255, 255, 22);
		constexpr ImU32 kFullScale = IM_COL32(235, 70, 70, 120);
		constexpr ImU32 kTarget = IM_COL32(245, 200, 70, 220);
		constexpr ImU32 kText = IM_COL32(205, 212, 224, 230);
		constexpr ImU32 kPeak = IM_COL32(255, 255, 255, 220);
		constexpr ImU32 kOriginal = IM_COL32(150, 165, 185, 200);
		constexpr ImU32 kOriginalLoud = IM_COL32(245, 110, 95, 220);
		constexpr ImU32 kOutput = IM_COL32(75, 235, 155, 245);
		constexpr ImU32 kCut = IM_COL32(235, 85, 75, 235);
		constexpr ImU32 kCutArea = IM_COL32(235, 75, 70, 62);
		constexpr ImU32 kBoost = IM_COL32(65, 195, 245, 235);
		constexpr ImU32 kBoostArea = IM_COL32(65, 190, 245, 62);

		float GraphPart(float lufs) {
			return std::clamp((lufs - kBottomLufs) / (kTopLufs - kBottomLufs), 0.0f, 1.0f);
		}

		// The original counts as loud when it's clearly over the target.
		ImU32 OriginalColor(float lufs, float targetLufs) {
			return lufs > targetLufs + 1.0f ? kOriginalLoud : kOriginal;
		}
	}

	float StatusWindow::Graph::Y(float lufs) const {
		return top + 2.0f + (1.0f - GraphPart(lufs)) * (height - 4.0f);
	}

	float StatusWindow::Graph::X(std::size_t sample) const {
		return left + 2.0f + (width - 4.0f) * static_cast<float>(sample) / static_cast<float>(kSamples - 1);
	}

	// --- Registering ---

	bool StatusWindow::Register(const RSModsSdk::Context& ctx) {
		const RSImGuiV1* host = ctx.Host().imgui;
		if (!host || host->imguiVersionNum != IMGUI_VERSION_NUM)
			return false;

		imgui_ = host;

		RSMenuDesc menu{};
		menu.structSize = sizeof(menu);
		menu.id = RSModsSdk::Str("audio-normalization-status");
		menu.title = RSModsSdk::Str("Audio Normalization");
		menu.order = 999;
		menu.draw = &Call<&StatusWindow::DrawMenu>;
		menu.user = this;
		menu.flags = RSMenuStandalone | RSMenuPlayerFacing;

		RSMenuDesc overlay{};
		overlay.structSize = sizeof(overlay);
		overlay.id = RSModsSdk::Str("audio-normalization-graph");
		overlay.order = 28;
		overlay.draw = &Call<&StatusWindow::DrawOverlay>;
		overlay.user = this;

		RSMenuDesc question = overlay;
		question.id = RSModsSdk::Str("audio-normalization-reset");
		question.order = 30;
		question.draw = &Call<&StatusWindow::DrawResetQuestion>;

		return host->registerMenu(ctx.Raw(), &menu) == RSOk && host->registerOverlay(ctx.Raw(), &overlay) == RSOk
			&& host->registerOverlay(ctx.Raw(), &question) == RSOk;
	}

	// The plugin has its own copy of ImGui's code, which has to work on the host's state.
	void StatusWindow::EnterHostImGui() const {
		void* allocate = nullptr;
		void* release = nullptr;
		void* user = nullptr;
		imgui_->allocators(&allocate, &release, &user);
		ImGui::SetAllocatorFunctions(reinterpret_cast<ImGuiMemAllocFunc>(allocate), reinterpret_cast<ImGuiMemFreeFunc>(release), user);
		ImGui::SetCurrentContext(static_cast<ImGuiContext*>(imgui_->context()));
	}

	template <void (StatusWindow::*Draw)()>
	RSResult RSCALL StatusWindow::Call(void* self) {
		auto& window = *static_cast<StatusWindow*>(self);
		window.EnterHostImGui();
		(window.*Draw)();
		return RSOk;
	}

	// --- The windows ---

	void StatusWindow::DrawMenu() {
		const Status& status = status_.Read();
		menuDrawnAt_ = ImGui::GetTime();

		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const ImVec2 size(400.0f, 250.0f);
		ImGui::SetWindowSize(size, ImGuiCond_FirstUseEver);
		ImGui::SetWindowPos(ImVec2(screen.x - size.x - 24.0f, screen.y - size.y - 24.0f), ImGuiCond_FirstUseEver);

		switch (status.subject) {
			case Status::Subject::Song:
				DrawSong(status);
				break;
			case Status::Subject::Preview:
				DrawPreview(status);
				break;
			case Status::Subject::Nothing:
				ImGui::TextDisabled("Load a song or browse the song list to see the volume graph.");
				break;
		}
	}

	void StatusWindow::DrawSong(const Status& status) {
		if (status.complete)
			ImGui::Text("Song: saved  |  Loudness: %.1f LUFS", status.lufs);
		else
			ImGui::Text("Song: %u%% heard  |  Loudness: %.1f LUFS", status.percent, status.lufs);

		DrawLevels(status, ImGui::GetContentRegionAvail().x, 90.0f);

		if (ImGui::Button("-1 dB"))
			pressed_.store(Button::Quieter, std::memory_order_release);
		ImGui::SameLine();
		if (ImGui::Button("+1 dB"))
			pressed_.store(Button::Louder, std::memory_order_release);
		ImGui::SameLine();
		if (ImGui::Button("Reset & Restart Song"))
			pressed_.store(Button::ResetSong, std::memory_order_release);
	}

	void StatusWindow::DrawPreview(const Status& status) {
		if (status.complete)
			ImGui::Text("Preview: saved  |  Loudness: %.1f LUFS", status.lufs);
		else
			ImGui::Text("Preview: %u%% heard  |  Loudness: %.1f LUFS", status.percent, status.lufs);

		DrawLevels(status, ImGui::GetContentRegionAvail().x, 90.0f);

		if (ImGui::Button("Measure This Preview Again"))
			pressed_.store(Button::ResetPreview, std::memory_order_release);
	}

	void StatusWindow::DrawOverlay() {
		const Status& status = status_.Read();
		const double now = ImGui::GetTime();
		if (playback_.ReadLevels().playing)
			playedAt_ = now;

		const bool menuOpen = now - menuDrawnAt_ < 0.15;
		const bool playing = status.subject != Status::Subject::Nothing && now - playedAt_ < kOverlaySeconds;
		if (!status.graphAlwaysShown || menuOpen || !playing)
			return;

		constexpr float width = 280.0f;
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		ImGui::SetNextWindowPos(ImVec2(screen.x - 20.0f, screen.y - 20.0f), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.78f);

		constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs
			| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
		if (ImGui::Begin("##AudioNormalizationGraph", nullptr, flags)) {
			const char* subject = status.subject == Status::Subject::Song ? "Song" : "Preview";
			if (status.complete)
				ImGui::TextDisabled("%s volume: saved", subject);
			else
				ImGui::TextDisabled("%s volume: %u%% heard", subject, status.percent);

			DrawLevels(status, width, 64.0f);
		}
		ImGui::End();
	}

	void StatusWindow::DrawResetQuestion() {
		const Status& status = status_.Read();
		if (!status.askingToReset)
			return;

		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(450.0f, 0.0f), ImGuiCond_Always);

		constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
			| ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings;
		if (ImGui::Begin("Reset this song's volume?", nullptr, flags)) {
			ImGui::TextWrapped("The song restarts and its volume is measured again. Other songs keep theirs.");
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();
			ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.45f, 1.0f), "[%s]  Reset and restart", status.confirmKey.data());
			ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "[%s] or [%s]  Keep it and go on", status.resetKey.data(), status.cancelKey.data());
		}
		ImGui::End();
	}

	// --- The graph and the bars ---

	void StatusWindow::Record(Trace& trace, float lufs, bool sample) {
		const double now = ImGui::GetTime();
		if (lufs >= trace.peak) {
			trace.peak = lufs;
			trace.peakUntil = now + kPeakSeconds;
		}
		else if (now > trace.peakUntil) {
			trace.peak = std::max(lufs, trace.peak - kPeakFallPerSecond * ImGui::GetIO().DeltaTime);
		}

		if (sample)
			trace.lufs[newest_] = lufs;
	}

	void StatusWindow::Record(const LiveLevels& levels) {
		const double now = ImGui::GetTime();
		const bool sample = now - sampledAt_ >= kSampleSeconds;
		if (sample) {
			sampledAt_ = now;
			newest_ = (newest_ + 1) % kSamples;
		}

		Record(original_, levels.originalLufs, sample);
		Record(output_, levels.outputLufs, sample);
		limiterDb_ = std::max(levels.limiterDb, limiterDb_ * 0.9f);
	}

	void StatusWindow::DrawLevels(const Status& status, float width, float height) {
		const LiveLevels& levels = playback_.ReadLevels();
		Record(levels);

		ImDrawList& canvas = *ImGui::GetWindowDrawList();
		const ImVec2 corner = ImGui::GetCursorScreenPos();
		const Graph graph{ corner.x, corner.y, width, height };
		ImGui::Dummy(ImVec2(width, height));
		DrawGraph(canvas, graph, status.targetLufs);

		const float original = original_.lufs[newest_];
		DrawLevelBar(canvas, "Original", original_, status.targetLufs, OriginalColor(original, status.targetLufs), width);
		DrawLevelBar(canvas, "Output", output_, status.targetLufs, kOutput, width);

		const float gainDb = levels.playing ? levels.gainDb : 0.0f;
		DrawGainBar(canvas, gainDb, width);
		if (limiterDb_ > 0.1f)
			ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), "%+.1f dB, peaks limited by %.1f dB", gainDb, limiterDb_);
		else
			ImGui::Text("%+.1f dB", gainDb);
	}

	void StatusWindow::DrawGraph(ImDrawList& canvas, const Graph& graph, float targetLufs) const {
		const float right = graph.left + graph.width;
		const float bottom = graph.top + graph.height;
		canvas.AddRectFilled(ImVec2(graph.left, graph.top), ImVec2(right, bottom), kPanel, 4.0f);
		canvas.AddRect(ImVec2(graph.left, graph.top), ImVec2(right, bottom), kPanelEdge, 4.0f);

		for (const float lufs : { -36.0f, -24.0f, -12.0f })
			canvas.AddLine(ImVec2(graph.left, graph.Y(lufs)), ImVec2(right, graph.Y(lufs)), kGridLine);
		canvas.AddLine(ImVec2(graph.left, graph.Y(0.0f)), ImVec2(right, graph.Y(0.0f)), kFullScale);

		const float targetY = graph.Y(targetLufs);
		for (float x = graph.left + 2.0f; x < right - 6.0f; x += 10.0f)
			canvas.AddLine(ImVec2(x, targetY), ImVec2(x + 5.0f, targetY), kTarget, 1.5f);

		DrawTraces(canvas, graph, targetLufs);

		const float labelY = std::clamp(targetY - 14.0f, graph.top + 2.0f, bottom - 16.0f);
		canvas.AddText(ImVec2(graph.left + 5.0f, labelY), kTarget, "Target");
	}

	// The area between the two lines is what the gain added or took away.
	void StatusWindow::DrawTraces(ImDrawList& canvas, const Graph& graph, float targetLufs) const {
		for (std::size_t sample = 1; sample < kSamples; ++sample) {
			const std::size_t from = (newest_ + sample) % kSamples;
			const std::size_t to = (from + 1) % kSamples;
			const float original = std::max(original_.lufs[from], original_.lufs[to]);
			if (original <= kBottomLufs)
				continue;

			const ImVec2 originalFrom(graph.X(sample - 1), graph.Y(original_.lufs[from]));
			const ImVec2 originalTo(graph.X(sample), graph.Y(original_.lufs[to]));
			const ImVec2 outputFrom(originalFrom.x, graph.Y(output_.lufs[from]));
			const ImVec2 outputTo(originalTo.x, graph.Y(output_.lufs[to]));

			if (outputTo.y > originalTo.y)
				canvas.AddQuadFilled(originalFrom, originalTo, outputTo, outputFrom, kCutArea);
			else
				canvas.AddQuadFilled(outputFrom, outputTo, originalTo, originalFrom, kBoostArea);
			canvas.AddLine(originalFrom, originalTo, OriginalColor(original, targetLufs), 1.5f);
			canvas.AddLine(outputFrom, outputTo, kOutput, 2.0f);
		}
	}

	void StatusWindow::DrawLevelBar(ImDrawList& canvas, const char* label, const Trace& trace, float targetLufs,
		std::uint32_t color, float width) const {
		const ImVec2 row = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(width, kBarHeight + 3.0f));
		canvas.AddText(ImVec2(row.x, row.y - 1.0f), kText, label);

		const float left = row.x + kLabelWidth;
		const float length = width - kLabelWidth;
		const float top = row.y + 1.0f;
		const float bottom = top + kBarHeight;
		canvas.AddRectFilled(ImVec2(left, top), ImVec2(left + length, bottom), kPanel, 2.5f);
		canvas.AddRectFilled(ImVec2(left, top), ImVec2(left + length * GraphPart(trace.lufs[newest_]), bottom), color, 2.5f);

		const float peak = left + length * GraphPart(trace.peak);
		if (trace.peak > kBottomLufs)
			canvas.AddLine(ImVec2(peak, top), ImVec2(peak, bottom), kPeak, 1.5f);

		const float target = left + length * GraphPart(targetLufs);
		canvas.AddLine(ImVec2(target, top - 1.0f), ImVec2(target, bottom + 1.0f), kTarget, 1.5f);
	}

	// To the left of the middle for a cut, to the right for a boost.
	void StatusWindow::DrawGainBar(ImDrawList& canvas, float gainDb, float width) const {
		const char* label = "No change";
		ImU32 color = kText;
		if (gainDb < -0.15f) {
			label = "Cut";
			color = kCut;
		}
		else if (gainDb > 0.15f) {
			label = "Boost";
			color = kBoost;
		}

		const ImVec2 row = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(width, kBarHeight + 3.0f));
		canvas.AddText(ImVec2(row.x, row.y - 1.0f), color, label);

		const float left = row.x + kLabelWidth;
		const float half = (width - kLabelWidth) / 2.0f;
		const float middle = left + half;
		const float top = row.y + 1.0f;
		const float bottom = top + kBarHeight;
		canvas.AddRectFilled(ImVec2(left, top), ImVec2(left + 2.0f * half, bottom), kPanel, 2.5f);

		const float end = middle + half * std::clamp(gainDb / kGainBarDb, -1.0f, 1.0f);
		canvas.AddRectFilled(ImVec2(std::min(middle, end), top), ImVec2(std::max(middle, end), bottom), color, 2.0f);
		canvas.AddLine(ImVec2(middle, top - 1.0f), ImVec2(middle, bottom + 1.0f), kText, 1.5f);
	}
}

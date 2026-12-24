#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "Latest.hpp"
#include "PlaybackNormalizer.hpp"
#include "RSModsSdk.hpp"

struct ImDrawList;
struct ImVec2;

namespace AudioNorm {
	// What the windows show, from MainThread.
	struct Status {
		enum class Subject { Nothing, Song, Preview };

		Subject subject = Subject::Nothing;
		bool complete = false;
		// How much of the song or the preview has been measured.
		std::uint32_t percent = 0;
		float lufs = 0.0f;
		float targetLufs = -16.0f;

		bool graphAlwaysShown = false;
		bool askingToReset = false;
		std::array<char, 16> confirmKey{};
		std::array<char, 16> cancelKey{};
		std::array<char, 16> resetKey{};
	};

	enum class Button { None, Louder, Quieter, ResetSong, ResetPreview };

	// The windows: the status window in the menu, the graph that can stay on screen, and the question before a reset.
	// They draw on the render thread.
	class StatusWindow {
	public:
		explicit StatusWindow(PlaybackNormalizer& playback)
			: playback_(playback) {}

		// From OnInitialize. False without a matching ImGui in the host, in which case there are no windows.
		bool Register(const RSModsSdk::Context& ctx);

		// MainThread.
		void Show(const Status& status) { status_.Write(status); }
		Button TakePress() { return pressed_.exchange(Button::None, std::memory_order_acq_rel); }

	private:
		static constexpr std::size_t kSamples = 160;

		// The last few seconds of a level, with its recent peak.
		struct Trace {
			Trace() { lufs.fill(kSilentLufs); }

			std::array<float, kSamples> lufs;
			float peak = kSilentLufs;
			double peakUntil = 0.0;
		};

		struct Graph {
			float left;
			float top;
			float width;
			float height;

			[[nodiscard]] float Y(float lufs) const;
			[[nodiscard]] float X(std::size_t sample) const;
		};

		template <void (StatusWindow::*Draw)()>
		static RSResult RSCALL Call(void* self);
		void EnterHostImGui() const;

		void DrawMenu();
		void DrawOverlay();
		void DrawResetQuestion();

		void DrawSong(const Status& status);
		void DrawPreview(const Status& status);
		void DrawLevels(const Status& status, float width, float height);

		void Record(const LiveLevels& levels);
		void Record(Trace& trace, float lufs, bool sample);
		void DrawGraph(ImDrawList& canvas, const Graph& graph, float targetLufs) const;
		void DrawTraces(ImDrawList& canvas, const Graph& graph, float targetLufs) const;
		void DrawLevelBar(ImDrawList& canvas, const char* label, const Trace& trace, float targetLufs, std::uint32_t color, float width) const;
		void DrawGainBar(ImDrawList& canvas, float gainDb, float width) const;

		PlaybackNormalizer& playback_;
		const RSImGuiV1* imgui_ = nullptr;

		Latest<Status> status_;
		std::atomic<Button> pressed_{ Button::None };

		// --- The render thread ---
		Trace original_;
		Trace output_;
		std::size_t newest_ = 0;
		double sampledAt_ = -1.0;
		double playedAt_ = -10.0;
		double menuDrawnAt_ = -10.0;
		float limiterDb_ = 0.0f;
	};
}

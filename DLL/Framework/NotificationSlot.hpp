#pragma once

#include <concepts>
#include <optional>
#include <string>
#include <utility>

#include "NotificationTypes.hpp"

// One banner on screen at a time for one owner: a new request replaces what is up once the game has taken the
// old one down. No windows.h, so it builds in the portable tests with a fake backend.
namespace Framework::Notification {
	struct Request {
		Type type{};
		std::string title;
		std::string body;
		float seconds{};
	};

	// The player cannot tell two requests apart when only the lifetime differs.
	inline bool SameBanner(const Request& a, const Request& b) {
		return a.type == b.type && a.title == b.title && a.body == b.body;
	}

	// What a slot needs from the game. Dismiss only starts the banner's exit animation, so the banner stays
	// active for a few more frames; IsActive reports nothing while the game's UI is not available.
	template <typename Backend>
	concept SlotBackend = requires(Backend backend, const Request& request, const typename Backend::Handle& handle) {
		{ backend.Show(request) } -> std::same_as<std::optional<typename Backend::Handle>>;
		{ backend.Dismiss(handle) } -> std::same_as<bool>;
		{ backend.IsActive(handle) } -> std::same_as<std::optional<bool>>;
	};

	// What a Post or a Tick did to the screen.
	enum class SlotOutcome : uint8_t {
		Nothing,
		// The pending request is now on screen.
		Shown,
		// The pending request failed to show too many times and was dropped.
		Dropped,
	};

	// Main thread only. Tick must run while a request may be pending.
	template <SlotBackend Backend>
	class Slot {
	public:
		// Show fails while the game's UI is not up yet, so a request is retried on later ticks up to this many times.
		static constexpr int kDefaultMaxShowAttempts = 40;

		explicit Slot(Backend backend = {}, int maxShowAttempts = kDefaultMaxShowAttempts)
			: backend_(std::move(backend)), maxShowAttempts_(maxShowAttempts) {}

		// Asks for this banner. The latest request wins: a request that is not on screen yet replaces an
		// earlier pending one, and one the player already sees changes nothing.
		SlotOutcome Post(Request request) {
			if (IsOnScreen(request) || IsPending(request))
				return SlotOutcome::Nothing;

			pending_ = std::move(request);
			failures_ = 0;
			StartLeaving();

			return Tick();
		}

		// Takes down what is on screen and forgets any pending request. True when there was something to take down.
		bool Dismiss() {
			const bool hadWork = pending_.has_value() || (shown_ && !shown_->leaving);
			pending_.reset();
			failures_ = 0;
			StartLeaving();

			return hadWork;
		}

		// Delivers the pending request once the previous banner is confirmed gone.
		SlotOutcome Tick() {
			ReleaseWhenGone();
			if (!pending_ || shown_)
				return SlotOutcome::Nothing;

			return Deliver();
		}

	private:
		struct OnScreen {
			typename Backend::Handle handle;
			Request request;
			// Dismissed and waiting for the game to report it inactive.
			bool leaving = false;
		};

		bool IsOnScreen(const Request& request) const {
			return shown_ && !shown_->leaving && SameBanner(shown_->request, request);
		}

		bool IsPending(const Request& request) const {
			return pending_ && SameBanner(*pending_, request);
		}

		// Dismisses a banner that is up; one that already expired on its own takes the call as a no-op.
		void StartLeaving() {
			if (!shown_ || shown_->leaving)
				return;

			backend_.Dismiss(shown_->handle);
			shown_->leaving = true;
		}

		// Only a confirmed "not active" counts: an unknown answer means the UI is away, not that the banner is.
		void ReleaseWhenGone() {
			if (!shown_ || !shown_->leaving)
				return;

			if (backend_.IsActive(shown_->handle) == std::optional<bool>{ false })
				shown_.reset();
		}

		SlotOutcome Deliver() {
			auto handle = backend_.Show(*pending_);
			if (!handle)
				return CountFailure();

			shown_ = OnScreen{ std::move(*handle), std::move(*pending_), false };
			pending_.reset();
			failures_ = 0;

			return SlotOutcome::Shown;
		}

		SlotOutcome CountFailure() {
			if (++failures_ < maxShowAttempts_)
				return SlotOutcome::Nothing;

			pending_.reset();
			failures_ = 0;

			return SlotOutcome::Dropped;
		}

		Backend backend_;
		int maxShowAttempts_;
		std::optional<OnScreen> shown_;
		std::optional<Request> pending_;
		int failures_ = 0;
	};
}

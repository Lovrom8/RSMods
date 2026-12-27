#pragma once

#include <optional>
#include <string>

#include "../Framework/NotificationSlot.hpp"
#include "../Framework/NotificationTypes.hpp"

namespace GameNotification {
	// The numeric message types are part of Rocksmith's UI protocol, and title/body semantics and queue
	// styles differ per type. Framework/NotificationTypes.hpp is the table: only the types it marks
	// Supported can be sent. Types that share a queue style play one after another.
	using Type = Framework::Notification::Type;

	struct Handle {
		std::string instanceKey;
		Type messageType{};

		explicit operator bool() const noexcept { return !instanceKey.empty(); }
	};

	// UI/main thread only. A positive duration is required; Rocksmith interprets
	// zero as effectively permanent. A type the table does not support, an unsupported
	// executable and unavailable UI state fail closed.
	std::optional<Handle> Show(const char* title, const char* body,
		float seconds, Type type, int playerIndex = 0);

	// Dismiss only zeroes the remaining-duration timer, so the notification plays its normal expiry
	// animation and stays active for a few frames afterwards. IsActive reports whether the game still
	// holds it.
	bool Dismiss(const Handle& handle);
	std::optional<bool> IsActive(const Handle& handle);

	inline std::optional<Handle> Show(const char* body, float seconds,
		Type type, int playerIndex = 0) {
		return Show("", body, seconds, type, playerIndex);
	}

	// Binds the portable slot to the game's sender.
	struct SlotBackend {
		using Handle = GameNotification::Handle;

		std::optional<Handle> Show(const Framework::Notification::Request& request) const {
			return GameNotification::Show(request.title.c_str(), request.body.c_str(), request.seconds, request.type);
		}

		bool Dismiss(const Handle& handle) const {
			return GameNotification::Dismiss(handle);
		}

		std::optional<bool> IsActive(const Handle& handle) const {
			return GameNotification::IsActive(handle);
		}
	};

	// One banner for one owner: a new post replaces what is up once the game has taken it down. Main thread
	// only, and Tick must run every frame while a post may be pending.
	using Slot = Framework::Notification::Slot<SlotBackend>;
	using Request = Framework::Notification::Request;
}

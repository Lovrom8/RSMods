#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The game's banner types and what each one does with a header and a body. No windows.h, so the
// table builds in the portable tests.
namespace Framework::Notification {
	// The numeric value is the type id of the game's banner sender.
	enum class Type : uint8_t {
		LasSongTitle = 0x01,
		LasButtonMessage = 0x02,
		RrSpeed = 0x03,
		RrMastery = 0x04,
		RrMissedNotes = 0x05,
		RrMessage = 0x06,
		LasToneChange = 0x07,
		Mission = 0x08,
		Help = 0x09,
		System = 0x0A,
		Tuner = 0x0B,
		TunerSharpOrFlat = 0x0C,
		Uplay = 0x0D,
		Basic = 0x0E,
		Autosave = 0x0F,
		SubTitle = 0x10,
		News = 0x11,
		PrizePoint = 0x12,
		TunerPlayer1 = 0x13,
		TunerPlayer2 = 0x14,
		TunerNewbie = 0x15,
		SystemSide = 0x16,
		Difficulty = 0x17,
		LasGuitarSwitch = 0x18,
	};

	// What the game does with one of the two text arguments.
	enum class TextUse : uint8_t {
		// Drawn as given.
		Free,
		// Names an element of the notification's movie; arbitrary text renders nothing.
		ElementKey,
		// Accepted but not drawn.
		Ignored,
		// Replaced by text the game owns.
		Hardcoded,
	};

	// Whether a mod may send the type.
	enum class Availability : uint8_t {
		// Both arguments behave as their TextUse says and nothing else is needed.
		Supported,
		// The header must be an element key a mod has no way to know.
		ElementKey,
		// The game draws its own content whatever is sent.
		PayloadIgnored,
		// Suppressed inside Riff Repeater and needs a game global a mod does not set up.
		Guarded,
		// Works, but looks wrong for a mod message.
		Rejected,
		// Does more than show a banner, so a mod must not send it.
		SideEffect,
	};

	struct TypeInfo {
		Type type;
		// The game's class name; the start of the instance key.
		const char* className;
		// Queue slot. Banners of one style play one after another.
		uint8_t style;
		TextUse titleUse;
		TextUse bodyUse;
		Availability availability;
	};

	// The game keeps one queue per style id and faults on an id past the last one.
	inline constexpr uint8_t kStyleCount = 17;

	inline constexpr uint8_t kFirstTypeValue = 0x01;

	// Row index is the type value minus kFirstTypeValue.
	inline constexpr std::array<TypeInfo, 24> kTypes{ {
		{ Type::LasSongTitle, "LASSongTitleNotification", 5, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::LasButtonMessage, "LASButtonMessageNotification", 5, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::RrSpeed, "RRSpeedNotification", 3, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::RrMastery, "RRMasteryNotification", 2, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::RrMissedNotes, "RRMissedNotesNotification", 4, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::RrMessage, "RRMessageNotification", 1, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::LasToneChange, "LASToneChangeNotification", 5, TextUse::Free, TextUse::Free, Availability::Guarded },
		{ Type::Mission, "MissionNotification", 6, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::Help, "HelpNotification", 8, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::System, "SystemNotification", 0x10, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::Tuner, "TunerNotification", 8, TextUse::ElementKey, TextUse::Free, Availability::ElementKey },
		{ Type::TunerSharpOrFlat, "TunerNotification", 8, TextUse::ElementKey, TextUse::Free, Availability::ElementKey },
		{ Type::Uplay, "UplayNotification", 0xA, TextUse::Hardcoded, TextUse::Hardcoded, Availability::PayloadIgnored },
		{ Type::Basic, "BasicNotification", 0, TextUse::Free, TextUse::Free, Availability::Supported },
		// Also posts the game's save sound.
		{ Type::Autosave, "AutosaveNotification", 0xF, TextUse::Free, TextUse::Free, Availability::SideEffect },
		{ Type::SubTitle, "SubTitleNotification", 0, TextUse::Ignored, TextUse::Free, Availability::Supported },
		{ Type::News, "NewsNotification", 6, TextUse::Free, TextUse::Free, Availability::Supported },
		{ Type::PrizePoint, "PrizePointNotification", 0xC, TextUse::Ignored, TextUse::Ignored, Availability::PayloadIgnored },
		{ Type::TunerPlayer1, "TunerNotificationP1", 0xD, TextUse::ElementKey, TextUse::Free, Availability::ElementKey },
		{ Type::TunerPlayer2, "TunerNotificationP2", 0xE, TextUse::ElementKey, TextUse::Free, Availability::ElementKey },
		{ Type::TunerNewbie, "TunerNewbieNotification", 9, TextUse::ElementKey, TextUse::Hardcoded, Availability::ElementKey },
		{ Type::SystemSide, "SystemSideNotification", 0, TextUse::Free, TextUse::Free, Availability::Rejected },
		// The header is the game's fixed player message id; only the body is free.
		{ Type::Difficulty, "DifficultyNotification", 0, TextUse::Hardcoded, TextUse::Free, Availability::Supported },
		{ Type::LasGuitarSwitch, "LASGuitarSwitchNotification", 0, TextUse::Free, TextUse::Free, Availability::Supported },
	} };

	// Null for a value that is not one of the game's types.
	constexpr const TypeInfo* Find(Type type) {
		const auto value = static_cast<size_t>(type);
		if (value < kFirstTypeValue || value - kFirstTypeValue >= kTypes.size())
			return nullptr;

		return &kTypes[value - kFirstTypeValue];
	}

	// Only these types may be sent by a mod.
	constexpr bool IsSupported(Type type) {
		const TypeInfo* info = Find(type);
		return info && info->availability == Availability::Supported;
	}

	// True when two banners wait in the same queue.
	constexpr bool SharesStyle(Type a, Type b) {
		const TypeInfo* first = Find(a);
		const TypeInfo* second = Find(b);
		return first && second && first->style == second->style;
	}

	constexpr const char* AvailabilityName(Availability availability) {
		switch (availability) {
		case Availability::Supported: return "supported";
		case Availability::ElementKey: return "needs an element key as its header";
		case Availability::PayloadIgnored: return "draws its own content";
		case Availability::Guarded: return "suppressed outside its precondition";
		case Availability::Rejected: return "rejected for its look";
		case Availability::SideEffect: return "plays the game's save sound";
		}

		return "unknown";
	}
}

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The play time choices shown on Nonstop Play's PLAY TIME slider, read from a comma-separated setting of minutes such
// as "15, 30, 90, 120, 0", where 0 means no limit.
namespace NonStopPlayLengthPolicy {
	// The choices the game ships with: 5 to 90 minutes in steps of 5.
	inline constexpr std::string_view kGameOptions =
		"5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90";

	// The slider's option keys and its loop counter limit allow at most this many choices.
	inline constexpr std::size_t kMaxOptions = 31;
	inline constexpr std::uint32_t kMaxMinutes = 24 * 60;

	// Written in the setting for "no limit".
	inline constexpr std::uint32_t kNoLimitMinutes = 0;

	// Stored in the profile for "no limit". The game reads the length as an unsigned int and compares it as a double;
	// the largest positive signed value skips its unsigned correction and is about 68 years, so time never runs out.
	inline constexpr std::uint32_t kNoLimitSeconds = 0x7FFFFFFF;

	struct Option {
		std::uint32_t seconds;

		bool IsNoLimit() const { return seconds == kNoLimitSeconds; }
		std::uint32_t Minutes() const { return seconds / 60; }
		bool operator==(const Option&) const = default;
	};

	enum class LabelKind { Minutes, Hours, NoLimit };

	namespace Detail {
		// Space, tab, and the line and page breaks; the GUI trims the same set.
		inline bool IsBlank(char c) {
			return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
		}

		inline std::string_view Trimmed(std::string_view text) {
			while (!text.empty() && IsBlank(text.front()))
				text.remove_prefix(1);
			while (!text.empty() && IsBlank(text.back()))
				text.remove_suffix(1);
			return text;
		}

		// A whole number of minutes; false for anything else or an absurdly large number.
		inline bool ParseMinutes(std::string_view text, std::uint32_t& minutes) {
			if (text.empty())
				return false;
			std::uint64_t number = 0;
			for (const char c : text) {
				if (c < '0' || c > '9')
					return false;
				number = number * 10 + static_cast<std::uint64_t>(c - '0');
				if (number > 100000)
					return false;
			}
			minutes = static_cast<std::uint32_t>(number);
			return true;
		}
	}

	// Choices in slider order: by length, "no limit" last. Invalid, out of range and repeated entries are dropped,
	// and only the first kMaxOptions are kept. An empty result means the game's own choices.
	inline std::vector<Option> ParseOptions(std::string_view text) {
		std::vector<std::uint32_t> minutes;
		bool noLimit = false;

		std::size_t start = 0;
		while (start <= text.size()) {
			const std::size_t comma = std::min(text.find(',', start), text.size());
			const std::string_view entry = Detail::Trimmed(text.substr(start, comma - start));
			start = comma + 1;

			std::uint32_t value = 0;
			if (!Detail::ParseMinutes(entry, value))
				continue;
			if (value == kNoLimitMinutes)
				noLimit = true;
			else if (value <= kMaxMinutes)
				minutes.push_back(value);
		}

		std::sort(minutes.begin(), minutes.end());
		minutes.erase(std::unique(minutes.begin(), minutes.end()), minutes.end());

		std::vector<Option> options;
		for (const std::uint32_t value : minutes)
			options.push_back({ value * 60 });
		if (noLimit)
			options.push_back({ kNoLimitSeconds });
		if (options.size() > kMaxOptions)
			options.resize(kMaxOptions);
		return options;
	}

	// The profile only ever holds lengths the game's own slider understands: 300 to 5699 seconds, which it reads as
	// notches 0 to 17 (5 to 90 minutes). A choice the game also offers is stored as is. Any other choice is stored as
	// a game length plus a code under 300 seconds that only this mod reads back, so with the mod off or RSMods removed
	// the game sees an ordinary length near the choice (long choices and no limit fall back to 70 to 94 minutes).
	// Codes never make a whole number of minutes: every such length reads back as plain seconds, whoever saved it.
	namespace Profile {
		inline constexpr std::uint32_t kFirst = 300;
		inline constexpr std::uint32_t kEnd = 5700;
		// Codes 1 to 9 hold short choices a few minutes from their game length; 10 to 299, less the whole minutes
		// (60, 120, 180, 240), hold the long ones.
		inline constexpr std::uint32_t kFirstLongCode = 10;
		inline constexpr std::uint32_t kLongCodes = 300 - kFirstLongCode - 4;
		inline constexpr std::uint32_t kFirstLongMinutes = 91;
		inline constexpr std::uint32_t kNoLimitIndex = kMaxMinutes - kFirstLongMinutes + 1;

		inline bool IsGameLength(std::uint32_t minutes) {
			return minutes >= 5 && minutes <= 90 && minutes % 5 == 0;
		}

		inline std::uint32_t LongCode(std::uint32_t ordinal) {
			std::uint32_t code = kFirstLongCode + ordinal;
			for (std::uint32_t wholeMinute = 60; wholeMinute < 300; wholeMinute += 60) {
				if (code >= wholeMinute)
					++code;
			}
			return code;
		}

		inline std::uint32_t LongOrdinal(std::uint32_t code) {
			return code - kFirstLongCode - code / 60;
		}
	}

	inline std::uint32_t ToProfile(const Option& option) {
		using namespace Profile;
		std::uint32_t longIndex = kNoLimitIndex;
		if (!option.IsNoLimit()) {
			const std::uint32_t minutes = std::clamp<std::uint32_t>(option.Minutes(), 1, kMaxMinutes);
			if (IsGameLength(minutes))
				return minutes * 60;
			if (minutes < kFirstLongMinutes) {
				const std::uint32_t base = std::clamp<std::uint32_t>((minutes + 2) / 5 * 5, 5, 90);
				return base * 60 + (minutes + 5 - base);
			}
			longIndex = minutes - kFirstLongMinutes;
		}
		const std::uint32_t base = 90 - 5 * (longIndex / kLongCodes);
		return base * 60 + LongCode(longIndex % kLongCodes);
	}

	// Reads a length from the profile. Anything this mod didn't write is taken as plain seconds.
	inline Option FromProfile(std::uint32_t seconds) {
		using namespace Profile;
		if (seconds < kFirst || seconds >= kEnd || seconds % 60 == 0)
			return { seconds };

		const std::uint32_t base = seconds / 300 * 5;
		const std::uint32_t code = seconds % 300;
		if (code < kFirstLongCode) {
			const std::int32_t minutes = static_cast<std::int32_t>(base + code) - 5;
			return minutes >= 1 ? Option{ static_cast<std::uint32_t>(minutes) * 60 } : Option{ seconds };
		}

		const std::uint32_t longIndex = (90 - base) / 5 * kLongCodes + LongOrdinal(code);
		if (longIndex < kNoLimitIndex)
			return { (kFirstLongMinutes + longIndex) * 60 };
		if (longIndex == kNoLimitIndex)
			return { kNoLimitSeconds };
		return { seconds };
	}

	// The game's own reading of a saved length as a slider notch.
	inline std::uint32_t GameNotch(std::uint32_t seconds) {
		return (seconds / 60 - 5) / 5;
	}

	// Whole hours from two hours up read as hours; shorter or uneven lengths keep the game's "[n] MINUTES".
	inline LabelKind LabelFor(const Option& option) {
		if (option.IsNoLimit())
			return LabelKind::NoLimit;
		const std::uint32_t minutes = option.Minutes();
		if (minutes >= 120 && minutes % 60 == 0)
			return LabelKind::Hours;
		return LabelKind::Minutes;
	}

	// The text the slider shows for a choice that isn't localized minutes.
	inline std::string LiteralLabel(const Option& option) {
		if (LabelFor(option) == LabelKind::NoLimit)
			return "NO LIMIT";
		return std::to_string(option.Minutes() / 60) + " HOURS";
	}

	// The choice the slider starts on for the length saved in the profile: the same length, or failing that the
	// closest one, so a length saved before the list changed still lands on a sensible notch.
	inline std::size_t ClosestOption(std::span<const Option> options, std::uint32_t seconds) {
		std::size_t best = 0;
		std::uint64_t bestDistance = UINT64_MAX;
		for (std::size_t i = 0; i < options.size(); ++i) {
			const std::uint64_t a = options[i].seconds;
			const std::uint64_t distance = a > seconds ? a - seconds : seconds - a;
			if (distance < bestDistance) {
				best = i;
				bestDistance = distance;
			}
		}
		return best;
	}

	// The game turns a slider notch into seconds as (index + 1) * 300, and turns a saved length back into a notch as
	// (seconds / 60 - 5) / 5. These convert between a notch and the stand-in length that carries it through.
	inline std::uint32_t NotchStandIn(std::size_t index) {
		return static_cast<std::uint32_t>(index + 1) * 300u;
	}

	inline std::size_t NotchFromStandIn(std::uint32_t standIn) {
		return standIn / 300u == 0 ? 0 : standIn / 300u - 1;
	}
}

#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The play time choices shown on Nonstop Play's PLAY TIME slider, read from a comma-separated setting such as
// "15, 30, 90, 2h, 1h30, no limit". A number is minutes, "h" marks hours, and "no limit" never runs out.
namespace NonStopPlayLengthPolicy {
	// The choices the game ships with: 5 to 90 minutes in steps of 5.
	inline constexpr std::string_view kGameOptions =
		"5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90";

	// The slider's option keys and its loop counter limit allow at most this many choices.
	inline constexpr std::size_t kMaxOptions = 31;
	inline constexpr std::uint32_t kMaxMinutes = 24 * 60;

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
		inline std::string Normalized(std::string_view text) {
			std::string out;
			for (const char c : text) {
				if (!std::isspace(static_cast<unsigned char>(c)))
					out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
			}
			return out;
		}

		// Reads leading digits; false if there are none or the number is absurdly large.
		inline bool ReadNumber(std::string_view& text, std::uint32_t& value) {
			std::size_t used = 0;
			std::uint64_t number = 0;
			while (used < text.size() && std::isdigit(static_cast<unsigned char>(text[used]))) {
				number = number * 10 + static_cast<std::uint64_t>(text[used] - '0');
				if (number > 100000)
					return false;
				++used;
			}
			if (used == 0)
				return false;

			value = static_cast<std::uint32_t>(number);
			text.remove_prefix(used);
			return true;
		}

		// "90", "90m", "2h", "1h30" or "1h30m" as minutes; false for anything else.
		inline bool ParseMinutes(std::string_view text, std::uint32_t& minutes) {
			std::uint32_t first = 0;
			if (!ReadNumber(text, first))
				return false;
			if (text.empty() || text == "m" || text == "min") {
				minutes = first;
				return true;
			}
			if (text.front() != 'h')
				return false;

			text.remove_prefix(1);
			std::uint32_t extra = 0;
			if (!text.empty() && !ReadNumber(text, extra))
				return false;
			if (!text.empty() && text != "m" && text != "min")
				return false;

			minutes = first * 60 + extra;
			return true;
		}

		inline bool IsNoLimit(std::string_view text) {
			return text == "nolimit" || text == "unlimited" || text == "infinite" || text == "endless";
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
			const std::string entry = Detail::Normalized(text.substr(start, comma - start));
			start = comma + 1;

			std::uint32_t value = 0;
			if (Detail::IsNoLimit(entry))
				noLimit = true;
			else if (Detail::ParseMinutes(entry, value) && value >= 1 && value <= kMaxMinutes)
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

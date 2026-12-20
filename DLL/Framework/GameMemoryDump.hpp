#pragma once

#include "GameMemory.hpp"

#include <charconv>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Framework {
	// The game memory a read saw, and facts about that moment, saved as text so a unit test can run the same
	// read against it later. As a GameMemory it reads only the recorded bytes, so a read that strays from the
	// recorded path fails the way an unmapped page does. Allocates: build one on MainThread, never in a hook.
	//
	// Text format, one item per line: "fact <key> <value>", "mem <address> <byte> <byte> ...", all hex but
	// fact values; "#" starts a comment.
	class GameMemoryDump final : public GameMemory {
	public:
		void Record(GameAddress address, const void* data, size_t size) {
			const auto* bytes = static_cast<const unsigned char*>(data);
			for (size_t i = 0; i < size; ++i)
				bytes_[address + static_cast<GameAddress>(i)] = bytes[i];
		}

		void SetFact(std::string key, std::string value) {
			facts_.emplace_back(std::move(key), std::move(value));
		}

		std::optional<std::string> Fact(std::string_view key) const {
			for (const auto& [name, value] : facts_) {
				if (name == key)
					return value;
			}

			return std::nullopt;
		}

		bool ReadBytes(GameAddress address, void* out, size_t size) const override {
			auto* target = static_cast<unsigned char*>(out);
			for (size_t i = 0; i < size; ++i) {
				const auto found = bytes_.find(address + static_cast<GameAddress>(i));
				if (found == bytes_.end())
					return false;

				target[i] = found->second;
			}

			return true;
		}

		std::string ToText() const {
			std::string text = "# RSMods game memory dump, read by Framework::GameMemoryDump::FromText.\n";
			for (const auto& [key, value] : facts_)
				text += "fact " + key + " " + value + "\n";

			// Contiguous bytes share a line, at most 16 to a line.
			std::optional<GameAddress> next;
			size_t onLine = 0;
			for (const auto& [address, byte] : bytes_) {
				const bool continues = next && *next == address && onLine < 16;
				if (!continues) {
					text += next ? "\nmem " : "mem ";
					text += Hex(address, 8);
					onLine = 0;
				}

				text += " " + Hex(byte, 2);
				next = address + 1;
				++onLine;
			}

			return next ? text + "\n" : text;
		}

		// nullopt for a line that is neither a fact, memory nor a comment.
		static std::optional<GameMemoryDump> FromText(std::string_view text) {
			GameMemoryDump dump;
			while (!text.empty()) {
				const size_t end = text.find('\n');
				const std::string_view line = StripCarriageReturn(text.substr(0, end));
				text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
				if (!dump.ParseLine(line))
					return std::nullopt;
			}

			return dump;
		}

	private:
		static std::string Hex(unsigned value, int digits) {
			char buffer[16]{};
			std::snprintf(buffer, sizeof(buffer), "%0*X", digits, value);
			return buffer;
		}

		static std::string_view StripCarriageReturn(std::string_view line) {
			return line.ends_with('\r') ? line.substr(0, line.size() - 1) : line;
		}

		// The next space-separated word of line, taken off its front.
		static std::string_view NextWord(std::string_view& line) {
			const size_t start = line.find_first_not_of(' ');
			if (start == std::string_view::npos) {
				line = {};
				return {};
			}

			line.remove_prefix(start);
			const size_t end = line.find(' ');
			const std::string_view word = line.substr(0, end);
			line = end == std::string_view::npos ? std::string_view{} : line.substr(end);
			return word;
		}

		static std::optional<unsigned> ParseHex(std::string_view word, unsigned max) {
			unsigned value = 0;
			const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value, 16);
			const bool whole = error == std::errc{} && end == word.data() + word.size();
			if (word.empty() || !whole || value > max)
				return std::nullopt;

			return value;
		}

		bool ParseLine(std::string_view line) {
			const std::string_view kind = NextWord(line);
			if (kind.empty() || kind.starts_with('#'))
				return true;

			if (kind == "fact")
				return ParseFact(line);

			if (kind == "mem")
				return ParseMemory(line);

			return false;
		}

		bool ParseFact(std::string_view line) {
			const std::string_view key = NextWord(line);
			const size_t valueStart = line.find_first_not_of(' ');
			if (key.empty() || valueStart == std::string_view::npos)
				return false;

			SetFact(std::string(key), std::string(line.substr(valueStart)));
			return true;
		}

		bool ParseMemory(std::string_view line) {
			const auto address = ParseHex(NextWord(line), 0xFFFFFFFFu);
			if (!address)
				return false;

			GameAddress at = *address;
			for (std::string_view word = NextWord(line); !word.empty(); word = NextWord(line)) {
				const auto byte = ParseHex(word, 0xFF);
				if (!byte)
					return false;

				bytes_[at++] = static_cast<unsigned char>(*byte);
			}

			return true;
		}

		std::map<GameAddress, unsigned char> bytes_;
		std::vector<std::pair<std::string, std::string>> facts_;
	};

	// Reads through another GameMemory and keeps every byte it got in a dump.
	class RecordingGameMemory final : public GameMemory {
	public:
		RecordingGameMemory(const GameMemory& source, GameMemoryDump& dump) : source_(source), dump_(dump) {}

		bool ReadBytes(GameAddress address, void* out, size_t size) const override {
			if (!source_.ReadBytes(address, out, size))
				return false;

			dump_.Record(address, out, size);
			return true;
		}

	private:
		const GameMemory& source_;
		GameMemoryDump& dump_;
	};
}

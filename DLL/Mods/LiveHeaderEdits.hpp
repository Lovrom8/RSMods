#pragma once

#include "../Lib/Json/json.hpp"

#include <map>
#include <string>
#include <string_view>

// The string edits a loose song header (.hsan) makes to the packaged one, and how they merge and restore. Nothing
// here touches the game, so it builds and is tested on every host.
namespace LiveHeaderEdits {
	// Attribute name to text, and song persistent ID to its attributes.
	using Attributes = std::map<std::string, std::string>;
	using Entries = std::map<std::string, Attributes>;

	inline constexpr std::string_view kHeadersRoot = "Static.Songs.Headers";

	struct Parsed {
		Entries entries;
		// Why the text is not a song header; empty when it is.
		std::string refusal;
	};

	// The string attributes of every entry. Numbers, arrays and the like are left to the packaged header.
	inline Parsed ParseHeader(std::string_view text) {
		constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
		if (text.starts_with(kByteOrderMark))
			text.remove_prefix(kByteOrderMark.size());

		const auto header = nlohmann::json::parse(text, nullptr, false);
		if (header.is_discarded() || !header.is_object())
			return { {}, "not a JSON object" };

		const auto root = header.find("InsertRoot");
		const bool songHeaders = root != header.end() && root->is_string() && root->get<std::string>() == kHeadersRoot;
		if (!songHeaders)
			return { {}, "not a song header (InsertRoot is not Static.Songs.Headers)" };

		const auto entries = header.find("Entries");
		if (entries == header.end() || !entries->is_object())
			return { {}, "Entries is not an object" };

		Parsed parsed;
		for (const auto& [id, entry] : entries->items()) {
			const auto attributes = entry.is_object() ? entry.find("Attributes") : entry.end();
			if (attributes == entry.end())
				continue;

			if (!attributes->is_object())
				return { {}, "Attributes is not an object: " + id };

			for (const auto& [key, value] : attributes->items()) {
				if (value.is_string())
					parsed.entries[id][key] = value.get<std::string>();
			}
		}

		return parsed;
	}

	struct Reconciled {
		// The strings to write: new values, and packaged values for what an edit no longer covers.
		Entries changes;
		// Why the edit is refused as a whole; empty when it is not.
		std::string refusal;
	};

	// Only a field the packaged header already has can be edited, so a new ID or key is refused before anything is
	// written.
	inline std::string Unsupported(const Entries& original, const Entries& desired) {
		for (const auto& [id, fields] : desired) {
			const auto entry = original.find(id);
			if (entry == original.end())
				return "ID has no packaged header: " + id;

			for (const auto& field : fields) {
				if (!entry->second.contains(field.first))
					return "field is not in the packaged header: " + id + "/" + field.first;
			}
		}

		return {};
	}

	// What to write so the live strings go from previous to desired, both relative to the packaged original. A field
	// the edit dropped returns to its packaged text; an unchanged one is not written again.
	inline Reconciled Reconcile(const Entries& original, const Entries& previous, const Entries& desired) {
		const std::string refusal = Unsupported(original, desired);
		if (!refusal.empty())
			return { {}, refusal };

		Entries changes;
		for (const auto& [id, fields] : previous) {
			const auto wanted = desired.find(id);
			const auto packaged = original.find(id);
			for (const auto& field : fields) {
				const std::string& key = field.first;
				const bool kept = wanted != desired.end() && wanted->second.contains(key);
				const bool known = packaged != original.end() && packaged->second.contains(key);
				if (!kept && known)
					changes[id][key] = packaged->second.at(key);
			}
		}

		for (const auto& [id, fields] : desired) {
			const auto old = previous.find(id);
			for (const auto& [key, value] : fields) {
				const bool unchanged = old != previous.end() && old->second.contains(key) && old->second.at(key) == value;
				if (!unchanged)
					changes[id][key] = value;
			}
		}

		return { std::move(changes), {} };
	}

	// "id/key" of the first field both sets edit, or empty. Two files editing one field would undo each other when
	// one is deleted.
	inline std::string SharedField(const Entries& desired, const Entries& applied) {
		for (const auto& [id, fields] : desired) {
			const auto owned = applied.find(id);
			if (owned == applied.end())
				continue;

			for (const auto& field : fields) {
				if (owned->second.contains(field.first))
					return id + "/" + field.first;
			}
		}

		return {};
	}

	// The name a loose file shares with the packaged header it overrides: its path under Data, lowercase.
	inline std::string MemberName(std::string_view relativePath) {
		std::string name(relativePath);
		for (char& c : name) {
			if (c == '\\')
				c = '/';
			else if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');
		}

		return name;
	}
}

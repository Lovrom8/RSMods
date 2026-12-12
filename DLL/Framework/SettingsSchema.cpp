#include "SettingsSchema.hpp"
#include "IMod.hpp"
#include "../Lib/Json/json.hpp"
#include <unordered_set>

using ordered_json = nlohmann::ordered_json;

namespace Framework {
	bool SettingsSchemaRegistry::Register(const IMod* owner, const SettingDefs& decls, std::string* outDuplicateKey) {
		std::unordered_set<std::string> batchKeys;

		// First pass: check for collisions within the batch and with existing registrations
		for (const auto& decl : decls) {
			if (keyToIndex.find(decl.key) != keyToIndex.end() || !batchKeys.insert(decl.key).second) {
				if (outDuplicateKey) {
					*outDuplicateKey = decl.key;
				}
				return false;
			}
		}

		// Second pass: insert entries
		for (const auto& decl : decls) {
			size_t index = entries.size();
			entries.push_back(Entry{ owner, decl });
			keyToIndex[decl.key] = index;
		}

		return true;
	}

	void SettingsSchemaRegistry::RemoveMod(const IMod* owner) {
		std::vector<Entry> remaining;
		remaining.reserve(entries.size());

		for (auto& entry : entries) {
			if (entry.owner != owner) {
				remaining.push_back(std::move(entry));
			}
		}

		entries = std::move(remaining);
		keyToIndex.clear();
		for (size_t i = 0; i < entries.size(); ++i) {
			keyToIndex[entries[i].decl.key] = i;
		}
	}

	const SettingDef* SettingsSchemaRegistry::Find(std::string_view key) const {
		auto it = keyToIndex.find(std::string(key));
		if (it == keyToIndex.end()) {
			return nullptr;
		}
		return &entries[it->second].decl;
	}

	bool SettingsSchemaRegistry::Has(std::string_view key) const {
		return keyToIndex.find(std::string(key)) != keyToIndex.end();
	}

	const IMod* SettingsSchemaRegistry::OwnerOf(std::string_view key) const {
		auto it = keyToIndex.find(std::string(key));
		return it != keyToIndex.end() ? entries[it->second].owner : nullptr;
	}

	SettingDefs SettingsSchemaRegistry::GetAll() const {
		SettingDefs result;
		result.reserve(entries.size());
		for (const auto& entry : entries) {
			result.push_back(entry.decl);
		}
		return result;
	}

	std::vector<SettingsEntry> SettingsSchemaRegistry::Entries() const {
		std::vector<SettingsEntry> result;
		std::unordered_map<std::string, size_t> entryOf;
		std::unordered_map<const IMod*, size_t> firstEntryOf;

		auto parentOf = [](const SettingDef& d) -> const std::string* {
			if (!d.listedUnder.empty()) return &d.listedUnder;
			if (d.visibleWhen) return &d.visibleWhen->key;
			return nullptr;
		};

		for (const auto& [owner, decl] : entries) {
			if (decl.type == SettingType::Key || !decl.editedBy.empty()) continue;

			const std::string* parent = parentOf(decl);
			if (auto it = parent ? entryOf.find(*parent) : entryOf.end(); it != entryOf.end() && result[it->second].owner == owner) {
				result[it->second].keys.push_back(decl.key);
				entryOf[decl.key] = it->second;
				continue;
			}

			entryOf[decl.key] = result.size();
			firstEntryOf.try_emplace(owner, result.size());
			result.push_back(SettingsEntry{ decl.key, decl.entryTitle.empty() ? decl.label : decl.entryTitle, decl.heading, owner, { decl.key } });
		}

		// After every other setting, so a key bind can be listed under one declared after it.
		for (const auto& [owner, decl] : entries) {
			if (decl.type != SettingType::Key) continue;

			const std::string* parent = parentOf(decl);
			if (auto it = parent ? entryOf.find(*parent) : entryOf.end(); it != entryOf.end() && result[it->second].owner == owner)
				result[it->second].keys.push_back(decl.key);
			else if (auto first = firstEntryOf.find(owner); first != firstEntryOf.end())
				result[first->second].keys.push_back(decl.key);
		}

		return result;
	}

	namespace {
		ordered_json StringOrNull(const std::string& s) {
			return s.empty() ? ordered_json(nullptr) : ordered_json(s);
		}

		ordered_json VisibleWhenToJson(const SettingDef::VisibleWhen& v) {
			return ordered_json{
				{ "key", v.key },
				{ "equals", v.equals }
			};
		}
	}

	void to_json(ordered_json& j, const SettingDef& d) {
		j = ordered_json{
			{ "key", d.key },
			{ "ini", { { "section", d.ini.section }, { "name", d.ini.name } } },
			{ "type", SettingTypeName(d.type) },
			{ "default", d.def },
			{ "label", d.label },
			{ "hint", d.hint },
			{ "category", d.category },
			{ "min", d.min ? ordered_json(*d.min) : nullptr },
			{ "max", d.max ? ordered_json(*d.max) : nullptr },
			{ "scale", d.scale ? ordered_json(*d.scale) : nullptr },
			{ "choices", d.choices },
			{ "choicesSource", StringOrNull(d.choicesSource) },
			{ "visibleWhen", d.visibleWhen ? VisibleWhenToJson(*d.visibleWhen) : nullptr },
			{ "editor", StringOrNull(d.editor) },
			{ "editedBy", StringOrNull(d.editedBy) }
		};
		if (d.migratesFrom)
			j["migratesFrom"] = { { "section", d.migratesFrom->section }, { "name", d.migratesFrom->name } };

		if (!d.valueLabels.empty()) {
			ordered_json labels = ordered_json::array();
			for (const auto& [value, label] : d.valueLabels)
				labels.push_back({ { "value", value }, { "label", label } });
			j["valueLabels"] = std::move(labels);
		}
	}

	std::string SettingsSchemaRegistry::DumpManifestJson() const {
		const auto listEntries = Entries();
		std::unordered_map<std::string_view, const SettingsEntry*> listEntryOf;
		for (const auto& listEntry : listEntries) {
			for (const auto& key : listEntry.keys)
				listEntryOf.emplace(key, &listEntry);
		}

		ordered_json j = ordered_json::array();
		for (const auto& entry : entries) {
			auto it = listEntryOf.find(entry.decl.key);
			const SettingsEntry* listEntry = it != listEntryOf.end() ? it->second : nullptr;
			const bool startsEntry = listEntry && listEntry->key == entry.decl.key;

			ordered_json item = entry.decl;
			item["mod"] = entry.owner ? ordered_json(entry.owner->Id()) : ordered_json(nullptr);
			item["entry"] = listEntry ? ordered_json(listEntry->key) : ordered_json(nullptr);
			item["heading"] = startsEntry && listEntry->heading ? ordered_json(SettingHeadingName(*listEntry->heading)) : ordered_json(nullptr);
			item["entryTitle"] = startsEntry ? ordered_json(listEntry->title) : ordered_json(nullptr);
			j.push_back(std::move(item));
		}
		return j.dump(2);
	}

	void SettingsSchemaRegistry::Clear() {
		entries.clear();
		keyToIndex.clear();
	}

	static SettingsSchemaRegistry g_settingsSchema;
	SettingsSchemaRegistry& SettingsSchema() {
		return g_settingsSchema;
	}
}

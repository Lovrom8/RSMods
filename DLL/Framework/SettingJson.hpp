#pragma once

#include <string>

#include "SettingsSchema.hpp"
#include "../Lib/Json/json.hpp"

// Header-only so the plugin SDK writes a plugin's settings with the same code that writes mods.manifest.json.
namespace Framework {
	namespace SettingJsonDetail {
		inline nlohmann::ordered_json StringOrNull(const std::string& s) {
			return s.empty() ? nlohmann::ordered_json(nullptr) : nlohmann::ordered_json(s);
		}

		inline nlohmann::ordered_json VisibleWhenToJson(const SettingDef::VisibleWhen& v) {
			return nlohmann::ordered_json{
				{ "key", v.key },
				{ "equals", v.equals }
			};
		}
	}

	// One setting as the manifest writes it, before the registry adds where it is listed (mod, entry, heading,
	// entryTitle).
	inline void to_json(nlohmann::ordered_json& j, const SettingDef& d) {
		using nlohmann::ordered_json;
		using SettingJsonDetail::StringOrNull;
		using SettingJsonDetail::VisibleWhenToJson;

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

	// One setting as a mod declares it: the manifest's fields plus the listing hints the host turns into entries.
	// A plugin hands its settings to the host in this form.
	inline nlohmann::ordered_json DeclarationJson(const SettingDef& d) {
		nlohmann::ordered_json j = d;
		j["heading"] = d.heading ? nlohmann::ordered_json(SettingHeadingName(*d.heading)) : nullptr;
		j["entryTitle"] = SettingJsonDetail::StringOrNull(d.entryTitle);
		j["listedUnder"] = SettingJsonDetail::StringOrNull(d.listedUnder);
		return j;
	}
}

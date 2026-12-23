#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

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

	namespace SettingJsonDetail {
		inline std::string StringOrEmpty(const nlohmann::json& item, const char* field) {
			auto it = item.find(field);
			return it != item.end() && !it->is_null() ? it->get<std::string>() : std::string();
		}

		template <typename T>
		std::optional<T> Optional(const nlohmann::json& item, const char* field) {
			auto it = item.find(field);
			return it != item.end() && !it->is_null() ? std::optional<T>(it->get<T>()) : std::nullopt;
		}

		inline SettingType ParseType(const std::string& name) {
			for (SettingType type : { SettingType::Bool, SettingType::Int, SettingType::Enum, SettingType::String, SettingType::Color, SettingType::Key }) {
				if (name == SettingTypeName(type))
					return type;
			}
			throw std::invalid_argument("Unknown setting type: " + name);
		}

		inline std::optional<SettingHeading> FindHeading(const std::string& name) {
			for (SettingHeading heading : { SettingHeading::Practice, SettingHeading::Tuning, SettingHeading::HighwayAndScenery, SettingHeading::Colors,
				SettingHeading::OnScreenInfo, SettingHeading::Audio, SettingHeading::SongsAndProfiles, SettingHeading::GameAndWindow }) {
				if (name == SettingHeadingName(heading))
					return heading;
			}
			return std::nullopt;
		}

		inline SettingHeading ParseHeading(const std::string& name) {
			const std::optional<SettingHeading> heading = FindHeading(name);
			if (!heading)
				throw std::invalid_argument("Unknown setting heading: " + name);

			return *heading;
		}
	}

	// Reads back what to_json writes, plus the heading. Throws for a missing field, an unknown type or heading.
	inline SettingDef SettingFromJson(const nlohmann::json& item) {
		using namespace SettingJsonDetail;

		SettingDef def{
			.key = item.at("key").get<std::string>(),
			.ini = {},
			.type = ParseType(item.at("type").get<std::string>()),
			.def = item.at("default").get<std::string>(),
			.label = item.at("label").get<std::string>(),
			.hint = StringOrEmpty(item, "hint"),
			.category = StringOrEmpty(item, "category"),
			.min = Optional<int>(item, "min"),
			.max = Optional<int>(item, "max"),
			.scale = Optional<double>(item, "scale"),
			.choicesSource = StringOrEmpty(item, "choicesSource"),
			.editor = StringOrEmpty(item, "editor"),
			.editedBy = StringOrEmpty(item, "editedBy"),
		};
		def.ini.section = item.at("ini").at("section").get<std::string>();
		def.ini.name = item.at("ini").at("name").get<std::string>();

		if (auto migration = item.find("migratesFrom"); migration != item.end() && !migration->is_null())
			def.migratesFrom = SettingDef::IniLocation{ migration->at("section").get<std::string>(), migration->at("name").get<std::string>() };
		if (auto choices = item.find("choices"); choices != item.end())
			def.choices = choices->get<std::vector<std::string>>();
		if (auto labels = item.find("valueLabels"); labels != item.end() && !labels->is_null()) {
			for (const nlohmann::json& label : *labels)
				def.valueLabels.push_back({ label.at("value").get<int>(), label.at("label").get<std::string>() });
		}
		if (auto visibleWhen = item.find("visibleWhen"); visibleWhen != item.end() && !visibleWhen->is_null())
			def.visibleWhen.emplace(visibleWhen->at("key").get<std::string>(), visibleWhen->at("equals").get<std::string>());
		if (const std::string heading = StringOrEmpty(item, "heading"); !heading.empty())
			def.heading = ParseHeading(heading);

		return def;
	}

	// Reads back what DeclarationJson writes. A plugin built against a newer SDK may name a heading this build doesn't
	// have; its setting is then listed without one instead of being refused.
	inline SettingDef SettingFromDeclaration(nlohmann::json item) {
		if (!SettingJsonDetail::FindHeading(SettingJsonDetail::StringOrEmpty(item, "heading")))
			item["heading"] = nullptr;

		SettingDef def = SettingFromJson(item);
		def.entryTitle = SettingJsonDetail::StringOrEmpty(item, "entryTitle");
		def.listedUnder = SettingJsonDetail::StringOrEmpty(item, "listedUnder");
		return def;
	}
}

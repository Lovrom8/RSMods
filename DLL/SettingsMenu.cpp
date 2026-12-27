#include "stdafx.h"
#include "SettingsMenu.hpp"
#include "Settings.hpp"
#include "SettingEdits.hpp"
#include "Framework/Framework.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include "Framework/AtomicSharedPtr.hpp"
#include <memory>
#include <unordered_map>

using Framework::SettingDef;
using Framework::SettingType;

namespace SettingsMenu {
	namespace {
		struct Group {
			std::string title;
			std::optional<Framework::SettingHeading> heading;  // None goes last, as "Other"
			std::string headingName;
			std::vector<SettingDef> settings;
		};

		const ImVec4 kErrorColor(0.95f, 0.40f, 0.40f, 1.0f);

		// Written once by Register before the entry is published; read-only afterwards.
		std::vector<Group> g_groups;
		std::unordered_map<std::string, const SettingDef*> g_byKey;

		// Render-thread only: the draw callback is the sole reader and writer.
		std::unordered_map<std::string, std::string> g_dragging;   // Slider values until release, when they're applied
		std::unordered_map<std::string, std::array<char, 1024>> g_textBuffers;
		// Text fields being typed into, and whether they were edited. Per field, so moving focus straight to
		// another field doesn't refill this one from the saved value before its typed text is applied.
		std::unordered_map<std::string, bool> g_editingText;
		std::unordered_map<std::string, int> g_textDrawnFrame;      // ImGui frame each text field was last drawn in
		char g_filter[64] = {};

		struct SettingButton {
			std::string label;
			std::function<void()> onClick;
			bool requireEnabled = true;
		};
		struct SettingNotice {
			std::string text;
			std::function<bool()> visibleWhen;
		};
		struct ExtrasSnapshot {
			std::unordered_map<std::string, SettingButton> buttons;
			std::unordered_map<std::string, SettingNotice> notices;
		};
		// Mutated only on MainThread during init; render thread reads immutable snapshots lock-free.
		ExtrasSnapshot g_extrasStaging;
		Framework::AtomicSharedPtr<const ExtrasSnapshot> g_extrasSnapshot;

		bool ContainsNoCase(std::string_view haystack, std::string_view needle) {
			return std::ranges::search(haystack, needle, [](char a, char b) {
				return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
			}).begin() != haystack.end();
		}

		bool LessNoCase(std::string_view a, std::string_view b) {
			return std::ranges::lexicographical_compare(a, b, {}, [](char c) {
				return std::tolower(static_cast<unsigned char>(c));
			});
		}

		std::string CurrentValue(const SettingDef& def) {
			if (auto it = g_dragging.find(def.key); it != g_dragging.end())
				return it->second;
			if (auto pending = SettingEdits::PendingValue(def.key))
				return *pending;
			return def.type == SettingType::Int
				? std::to_string(Settings::GetModSetting(def.key))
				: Settings::ReturnSettingValue(def.key);
		}

		bool IsVisible(const SettingDef& def) {
			if (!def.visibleWhen)
				return true;
			auto parent = g_byKey.find(def.visibleWhen->key);
			const std::string parentValue = parent != g_byKey.end()
				? CurrentValue(*parent->second)
				: Settings::ReturnSettingValue(def.visibleWhen->key);
			return parentValue == def.visibleWhen->equals;
		}

		void Apply(const SettingDef& def, std::string value) {
			SettingEdits::Apply({ def.key, def.ini.section, def.ini.name, std::move(value), def.label, def.type == SettingType::Int });
		}

		void DrawReadOnly(const SettingDef& def, const std::string& value) {
			ImGui::TextDisabled("%s: %s", def.label.c_str(), value.empty() ? "(none)" : value.c_str());
		}

		// Mirrors the GUI: [Toggle Switches] is on/off, elsewhere keep whichever form is stored.
		bool IsNumericBool(const SettingDef& def, const std::string& value) {
			if (def.ini.section == "Toggle Switches") return false;
			if (value == "0" || value == "1") return true;
			if (value == "on" || value == "off") return false;
			return def.def == "0" || def.def == "1";
		}

		void DrawBool(const SettingDef& def, const std::string& value) {
			const bool numeric = IsNumericBool(def, value);
			bool on = value == (numeric ? "1" : "on");
			if (ImGui::Checkbox(def.label.c_str(), &on))
				Apply(def, on ? (numeric ? "1" : "on") : (numeric ? "0" : "off"));
		}

		// Every number is edited as a float, so a scaled one (ms shown as seconds) needs no branch of its own.
		// Applied on release: applying every drag frame would run OnSettingsChanged per pixel.
		void DrawInt(const SettingDef& def, const std::string& value) {
			int stored = 0;
			try { stored = std::stoi(value); } catch (...) {}

			const double scale = def.scale.value_or(1.0);
			const int decimals = std::clamp(static_cast<int>(std::ceil(-std::log10(scale))), 0, 3);
			char format[8];
			snprintf(format, sizeof(format), "%%.%df", decimals);

			float shown = static_cast<float>(stored * scale);
			if (def.min && def.max)  // AlwaysClamp: Ctrl+click typing would otherwise go past the Range
				ImGui::SliderFloat(def.label.c_str(), &shown, static_cast<float>(*def.min * scale), static_cast<float>(*def.max * scale), format, ImGuiSliderFlags_AlwaysClamp);
			else
				ImGui::DragFloat(def.label.c_str(), &shown, static_cast<float>(def.scale ? scale * 10 : 1.0), 0.0f, 0.0f, format);

			// Clamp again after rounding back to the stored unit, so float error can't step outside the Range.
			long editedValue = std::lround(shown / scale);
			if (def.min) editedValue = (std::max)(editedValue, static_cast<long>(*def.min));
			if (def.max) editedValue = (std::min)(editedValue, static_cast<long>(*def.max));
			const std::string edited = std::to_string(editedValue);
			if (ImGui::IsItemActive())
				g_dragging[def.key] = edited;
			else
				g_dragging.erase(def.key);

			if (ImGui::IsItemDeactivatedAfterEdit())
				Apply(def, edited);
		}

		// An Int with named values picks a name and stores its number; a number without a name shows as itself.
		void DrawLabelledInt(const SettingDef& def, const std::string& value) {
			const SettingDef::ValueLabel* current = nullptr;
			for (const auto& entry : def.valueLabels) {
				if (std::to_string(entry.value) == value) {
					current = &entry;
					break;
				}
			}
			const std::string shown = current ? current->label : value;

			if (ImGui::BeginCombo(def.label.c_str(), shown.c_str())) {
				for (const auto& entry : def.valueLabels) {
					const bool selected = &entry == current;
					if (ImGui::Selectable(entry.label.c_str(), selected) && !selected)
						Apply(def, std::to_string(entry.value));
					if (selected)
						ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}
		}

		void DrawEnum(const SettingDef& def, const std::string& value) {
			if (def.choices.empty()) {
				DrawReadOnly(def, value);
				return;
			}

			if (ImGui::BeginCombo(def.label.c_str(), value.c_str())) {
				for (const auto& choice : def.choices) {
					const bool selected = choice == value;
					if (ImGui::Selectable(choice.c_str(), selected) && !selected)
						Apply(def, choice);
					if (selected)
						ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}
		}

		// Device and font lists come from the GUI's providers, so those stay read-only here.
		void DrawString(const SettingDef& def, const std::string& value) {
			if (!def.choicesSource.empty()) {
				DrawReadOnly(def, value);
				return;
			}

			// A field that wasn't drawn last frame (menu closed, filtered out) lost its focus without us seeing it;
			// its half-typed text is dropped rather than applied over whatever the setting is now.
			const int frame = ImGui::GetFrameCount();
			auto& drawnFrame = g_textDrawnFrame[def.key];
			if (drawnFrame != frame - 1)
				g_editingText.erase(def.key);
			drawnFrame = frame;

			// Refilled from the setting except while it's being typed into.
			auto& buffer = g_textBuffers[def.key];
			if (!g_editingText.contains(def.key))
				strncpy_s(buffer.data(), buffer.size(), value.c_str(), _TRUNCATE);

			const bool changed = ImGui::InputText(def.label.c_str(), buffer.data(), buffer.size());
			if (ImGui::IsItemActive()) {
				g_editingText[def.key] |= changed;
				return;
			}

			// Applied when we first see the field inactive, not on IsItemDeactivatedAfterEdit: ImGui 1.85 never
			// reports that for a field drawn above the one focus moved to.
			if (auto it = g_editingText.find(def.key); it != g_editingText.end()) {
				const bool edited = it->second || changed;
				g_editingText.erase(it);
				if (edited && value != buffer.data())  // Escape restores the saved text; nothing to apply
					Apply(def, buffer.data());
			}
		}

		void DrawSetting(const SettingDef& def) {
			const std::string value = CurrentValue(def);

			ImGui::PushID(def.key.c_str());
			switch (def.type) {
				case SettingType::Bool:   DrawBool(def, value); break;
				case SettingType::Int:
					if (def.valueLabels.empty())
						DrawInt(def, value);
					else
						DrawLabelledInt(def, value);
					break;
				case SettingType::Enum:   DrawEnum(def, value); break;
				case SettingType::String: DrawString(def, value); break;
				case SettingType::Key:    // Key capture and colour picking stay in the GUI
				case SettingType::Color:  DrawReadOnly(def, value); break;
			}

			if (!def.hint.empty() && ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", def.hint.c_str());

			if (const auto extras = g_extrasSnapshot.load(std::memory_order_acquire)) {
				if (const auto it = extras->buttons.find(def.key); it != extras->buttons.end()) {
					const auto& btn = it->second;
					bool showBtn = true;
					if (btn.requireEnabled && def.type == SettingType::Bool) {
						const bool numeric = IsNumericBool(def, value);
						showBtn = (value == (numeric ? "1" : "on"));
					}
					if (showBtn && btn.onClick) {
						ImGui::SameLine();
						if (ImGui::SmallButton(btn.label.c_str()))
							btn.onClick();
					}
				}
				if (const auto it = extras->notices.find(def.key); it != extras->notices.end()) {
					const auto& notice = it->second;
					if (!notice.text.empty() && (!notice.visibleWhen || notice.visibleWhen())) {
						ImGui::Indent();
						ImGui::TextColored(kErrorColor, "%s", notice.text.c_str());
						ImGui::Unindent();
					}
				}
			}
			ImGui::PopID();
		}

		void Draw() {
			ImGui::SetWindowSize(ImVec2(560, 640), ImGuiCond_FirstUseEver);

			ImGui::TextWrapped("Changes apply right away and are saved to RSMods.ini. "
				"Some settings only take effect when the game starts.");

			const auto status = SettingEdits::LastStatus();
			if (status.error)
				ImGui::TextColored(kErrorColor, "%s", status.text.c_str());
			else if (!status.text.empty())
				ImGui::TextDisabled("%s", status.text.c_str());

			ImGui::InputTextWithHint("##filter", "Filter settings", g_filter, sizeof(g_filter));
			const std::string_view filter = g_filter;
			ImGui::Separator();

			const Group* lastShown = nullptr;
			for (const auto& group : g_groups) {
				const bool titleMatches = filter.empty() || ContainsNoCase(group.title, filter) || ContainsNoCase(group.headingName, filter);

				std::vector<const SettingDef*> shown;
				for (const auto& def : group.settings) {
					if (IsVisible(def) && (titleMatches || ContainsNoCase(def.label, filter)))
						shown.push_back(&def);
				}
				if (shown.empty())
					continue;

				if (!lastShown || lastShown->heading != group.heading) {
					if (lastShown)
						ImGui::Spacing();
					ImGui::TextDisabled("%s", group.headingName.c_str());
					ImGui::Separator();
				}
				lastShown = &group;

				if (!filter.empty())
					ImGui::SetNextItemOpen(true, ImGuiCond_Always);
				if (ImGui::CollapsingHeader(group.title.c_str())) {
					ImGui::Indent();
					for (const auto* def : shown)
						DrawSetting(*def);
					ImGui::Unindent();
				}
			}
		}
	}

	void RegisterSettingNotice(std::string settingKey, std::string text, std::function<bool()> visibleWhen) {
		g_extrasStaging.notices[std::move(settingKey)] = SettingNotice{ std::move(text), std::move(visibleWhen) };
		g_extrasSnapshot.store(std::make_shared<const ExtrasSnapshot>(g_extrasStaging), std::memory_order_release);
	}

	void RegisterSettingButton(std::string settingKey, std::string buttonLabel, std::function<void()> onClick, bool requireEnabled) {
		g_extrasStaging.buttons[std::move(settingKey)] = SettingButton{ std::move(buttonLabel), std::move(onClick), requireEnabled };
		g_extrasSnapshot.store(std::make_shared<const ExtrasSnapshot>(g_extrasStaging), std::memory_order_release);
	}

	void Register() {
		const auto& schema = Framework::SettingsSchema();

		for (const auto& entry : schema.Entries()) {
			Group group{ entry.title, entry.heading, entry.heading ? Framework::SettingHeadingName(*entry.heading) : "Other", {} };
			for (const auto& key : entry.keys) {
				const auto& def = *schema.Find(key);
				if (!def.editor.empty() && def.type != SettingType::Bool) continue;  // Placeholder for that editor's button
				group.settings.push_back(def);
			}
			if (!group.settings.empty())
				g_groups.push_back(std::move(group));
		}

		std::ranges::sort(g_groups, [](const Group& a, const Group& b) {
			if (a.heading != b.heading)
				return a.heading && (!b.heading || *a.heading < *b.heading);  // No heading sorts last
			return LessNoCase(a.title, b.title);
		});
		for (const auto& group : g_groups) {
			for (const auto& def : group.settings)
				g_byKey.emplace(def.key, &def);
		}

		Framework::Menus().Register(nullptr, "settings", "Mod Settings", 0, Draw, Framework::Availability::Initialized,
			/*standaloneWindow*/ true, /*playerFacing*/ true);
	}
}

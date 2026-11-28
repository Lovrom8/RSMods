#pragma once

#include <algorithm>
#include <cmath>

#include "Lib/ImGUI/imgui.h"

namespace DottedSlider {
	struct Style {
		float unit = 1.0f;
		float alpha = 1.0f;
	};

	// One dot per whole step from minimum to maximum, the value's dot highlighted. Click or drag snaps to
	// the nearest dot. The caption is drawn under the scale; the caller formats it from the value. The caller's
	// window must accept mouse input. Returns true when the value changed.
	inline bool Draw(const char* id, int* value, int minimum, int maximum, const char* caption,
		const Style& style, float requestedWidth = 0.0f) {
		if (maximum <= minimum)
			return false;

		const float unit = style.unit;
		const auto alpha = [&](int a) { return static_cast<int>(static_cast<float>(a) * style.alpha); };
		const ImU32 cyan = IM_COL32(60, 200, 240, alpha(255));
		const ImU32 dot = IM_COL32(150, 150, 150, alpha(255));
		const ImU32 dotHover = IM_COL32(230, 230, 230, alpha(255));
		const ImU32 rail = IM_COL32(24, 26, 28, alpha(255));
		const ImU32 white = IM_COL32(255, 255, 255, alpha(255));
		const ImU32 shadow = IM_COL32(0, 0, 0, alpha(160));

		*value = (std::clamp)(*value, minimum, maximum);
		const int steps = maximum - minimum;
		const float pad = 8.0f * unit;
		const float height = 22.0f * unit;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const float availableWidth = ImGui::GetContentRegionAvail().x;
		const float width = requestedWidth > 0.0f
			? (std::min)(requestedWidth, availableWidth) : availableWidth;
		const float left = origin.x + pad;
		const float span = (std::max)(1.0f, width - 2.0f * pad);
		const float midY = origin.y + height * 0.5f;
		const auto dotX = [&](int v) { return left + span * static_cast<float>(v - minimum) / static_cast<float>(steps); };

		ImGui::InvisibleButton(id, ImVec2(width, height));
		const bool hovered = ImGui::IsItemHovered();
		int hoverValue = *value;
		if (hovered || ImGui::IsItemActive()) {
			const float t = (ImGui::GetIO().MousePos.x - left) / span;
			hoverValue = minimum + static_cast<int>(std::lround(static_cast<double>((std::clamp)(t, 0.0f, 1.0f)) * steps));
		}
		bool changed = false;
		if (ImGui::IsItemActive() && hoverValue != *value) {
			*value = hoverValue;
			changed = true;
		}

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(ImVec2(left, midY - 1.5f * unit), ImVec2(left + span, midY + 1.5f * unit), rail, 1.5f * unit);
		for (int v = minimum; v <= maximum; ++v) {
			const float x = dotX(v);
			if (v == 0 && minimum < 0)
				drawList->AddLine(ImVec2(x, midY - 7.0f * unit), ImVec2(x, midY + 7.0f * unit), dot, 1.5f * unit);
			const bool hot = hovered && v == hoverValue && v != *value;
			drawList->AddCircleFilled(ImVec2(x, midY), (hot ? 3.5f : 2.5f) * unit, hot ? dotHover : dot);
		}
		const ImVec2 selected(dotX(*value), midY);
		drawList->AddCircleFilled(selected, 6.0f * unit, cyan);
		drawList->AddCircle(selected, 7.5f * unit, white, 0, 1.2f * unit);

		const char* text = caption ? caption : "";
		const ImVec2 textSize = ImGui::CalcTextSize(text);
		const ImVec2 textAt(origin.x + (width - textSize.x) * 0.5f, origin.y + height);
		drawList->AddText(ImVec2(textAt.x + 1.5f * unit, textAt.y + 1.5f * unit), shadow, text);
		drawList->AddText(textAt, white, text);
		ImGui::Dummy(ImVec2(width, textSize.y + 2.0f * unit));
		return changed;
	}
}

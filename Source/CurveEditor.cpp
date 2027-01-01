#define IMGUI_DEFINE_MATH_OPERATORS
#include "CurveEditor.h"
#include "NumberField.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace CurveEditor
{
	namespace
	{
		constexpr float keyRadius = 5.f;
		constexpr float smallestSpan = .001f;

		struct Key
		{
			float time = 0;
			float value = 0;
			float in = 0;
			float out = 0;
		};

		struct Range
		{
			ImVec2 low{0, 0};
			ImVec2 high{1, 1};
		};

		// Only one curve popup can be open, so one selection is enough.
		struct Selection
		{
			int key = -1;
			bool dragging = false;
			Range view;
		};
		Selection selection;

		std::vector<Key> ReadKeys(const Json& curve)
		{
			std::vector<Key> keys;
			for (const nlohmann::ordered_json& key : curve.at("Keys"))
			{
				keys.push_back({key.at("Time").get<float>(), key.at("Value").get<float>(), key.at("InTangent").get<float>(),
					key.at("OutTangent").get<float>()});
			}
			return keys;
		}

		void WriteKeys(const std::vector<Key>& keys, Json& curve)
		{
			nlohmann::ordered_json list = Json::array();
			for (const CurveEditor::Key& key : keys)
			{
				list.push_back({{"Time", key.time}, {"Value", key.value}, {"InTangent", key.in}, {"OutTangent", key.out}});
			}
			curve["Keys"] = std::move(list);
		}

		// A Hermite segment is exactly this Bezier curve. These are its two inner points.
		std::pair<ImVec2, ImVec2> Handles(const Key& a, const Key& b)
		{
			const float third = (b.time - a.time) / 3;
			return {{a.time + third, a.value + a.out * third}, {b.time - third, b.value - b.in * third}};
		}

		Range Fit(const std::vector<Key>& keys)
		{
			if (keys.empty())
				return {};
			Range range{{keys.front().time, keys.front().value}, {keys.front().time, keys.front().value}};
			auto include = [&](ImVec2 point)
			{
				range.low = ImMin(range.low, point);
				range.high = ImMax(range.high, point);
			};
			for (size_t i = 0; i < keys.size(); ++i)
			{
				include({keys[i].time, keys[i].value});
				if (i + 1 == keys.size())
					break;
				const std::pair<ImVec2, ImVec2> firstPair = Handles(keys[i], keys[i + 1]);
				const ImVec2& first = firstPair.first;
				const ImVec2& second = firstPair.second;
				include(first);
				include(second);
			}
			if (range.high.x - range.low.x < smallestSpan)
				range.high.x = range.low.x + 1;
			if (range.high.y - range.low.y < smallestSpan)
			{
				range.low.y -= .5f;
				range.high.y += .5f;
			}
			return range;
		}

		class Plot
		{
		public:
			Plot(const ImRect& area, const Range& view) : area(area), view(view)
			{
			}

			ImVec2 ToScreen(ImVec2 point) const
			{
				return {ImLerp(area.Min.x, area.Max.x, (point.x - view.low.x) / (view.high.x - view.low.x)),
					ImLerp(area.Max.y, area.Min.y, (point.y - view.low.y) / (view.high.y - view.low.y))};
			}

			ImVec2 ToCurve(ImVec2 point) const
			{
				return {ImLerp(view.low.x, view.high.x, (point.x - area.Min.x) / area.GetWidth()),
					ImLerp(view.high.y, view.low.y, (point.y - area.Min.y) / area.GetHeight())};
			}

			void Draw(const std::vector<Key>& keys, const ImRect& frame) const
			{
				if (keys.empty())
					return;
				ImDrawList* list = ImGui::GetWindowDrawList();
				const ImU32 color = ImGui::GetColorU32(ImGuiCol_PlotLines);
				const ImVec2 first = ToScreen({keys.front().time, keys.front().value});
				const ImVec2 last = ToScreen({keys.back().time, keys.back().value});
				list->PushClipRect(frame.Min, frame.Max, true);
				list->AddLine({frame.Min.x, first.y}, first, color);
				list->AddLine(last, {frame.Max.x, last.y}, color);
				for (size_t i = 0; i + 1 < keys.size(); ++i)
				{
					const std::pair<ImVec2, ImVec2> aPair = Handles(keys[i], keys[i + 1]);
					const ImVec2& a = aPair.first;
					const ImVec2& b = aPair.second;
					list->AddBezierCubic(ToScreen({keys[i].time, keys[i].value}), ToScreen(a), ToScreen(b),
						ToScreen({keys[i + 1].time, keys[i + 1].value}), color, 1.5f);
				}
				list->PopClipRect();
			}

		private:
			ImRect area;
			Range view;
		};

		void Smooth(std::vector<Key>& keys, int index)
		{
			auto slope = [&](int a, int b)
			{
				const float span = keys[b].time - keys[a].time;
				return span > 0 ? (keys[b].value - keys[a].value) / span : 0.f;
			};
			const int last = int(keys.size()) - 1;
			float tangent = 0;
			if (index > 0 && index < last)
				tangent = (slope(index - 1, index) + slope(index, index + 1)) / 2;
			else if (index > 0)
				tangent = slope(index - 1, index);
			else if (index < last)
				tangent = slope(index, index + 1);
			keys[index].in = keys[index].out = tangent;
		}

		int Insert(std::vector<Key>& keys, const Key& key)
		{
			const std::vector<CurveEditor::Key>::iterator place = std::ranges::upper_bound(keys, key.time, {}, &Key::time);
			return int(std::distance(keys.begin(), keys.insert(place, key)));
		}

		int KeyAt(const std::vector<Key>& keys, const Plot& plot, ImVec2 mouse)
		{
			int nearest = -1;
			float best = keyRadius * keyRadius * 4;
			for (int i = 0; i < int(keys.size()); ++i)
			{
				const float distance = ImLengthSqr(plot.ToScreen({keys[i].time, keys[i].value}) - mouse);
				if (distance > best)
					continue;
				best = distance;
				nearest = i;
			}
			return nearest;
		}

		bool Canvas(std::vector<Key>& keys)
		{
			const float unit = ImGui::GetFontSize();
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImRect frame(origin, origin + ImVec2(unit * 24, unit * 13));
			ImGui::InvisibleButton("##canvas", frame.GetSize(), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
			const bool hovered = ImGui::IsItemHovered();
			const ImVec2 mouse = ImGui::GetMousePos();
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
				selection.dragging = false;
			// A view that refits during a drag would move the key away from the mouse.
			if (!selection.dragging)
				selection.view = Fit(keys);
			ImRect area = frame;
			area.Expand(-unit);
			const Plot plot(area, selection.view);

			bool changed = false;
			const int target = hovered ? KeyAt(keys, plot, mouse) : -1;
			if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && target < 0)
			{
				const ImVec2 point = plot.ToCurve(mouse);
				selection.key = Insert(keys, {point.x, point.y});
				Smooth(keys, selection.key);
				changed = true;
			}
			else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				selection.key = target;
				selection.dragging = target >= 0;
			}
			else if (target >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
			{
				keys.erase(keys.begin() + target);
				selection.key = -1;
				changed = true;
			}
			else if (selection.dragging && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
			{
				// Keys keep their order, so the dragged one stops at its neighbours.
				const int i = selection.key;
				const ImVec2 point = plot.ToCurve(mouse);
				keys[i].time = point.x;
				if (i > 0)
					keys[i].time = (std::max)(keys[i].time, keys[i - 1].time);
				if (i + 1 < int(keys.size()))
					keys[i].time = (std::min)(keys[i].time, keys[i + 1].time);
				keys[i].value = point.y;
				changed = true;
			}

			ImDrawList* list = ImGui::GetWindowDrawList();
			list->AddRectFilled(frame.Min, frame.Max, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
			for (int i = 0; i <= 4; ++i)
			{
				const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border);
				const float x = ImLerp(area.Min.x, area.Max.x, i / 4.f), y = ImLerp(area.Min.y, area.Max.y, i / 4.f);
				list->AddLine({x, area.Min.y}, {x, area.Max.y}, grid);
				list->AddLine({area.Min.x, y}, {area.Max.x, y}, grid);
			}
			plot.Draw(keys, frame);
			for (int i = 0; i < int(keys.size()); ++i)
			{
				const ImGuiCol_ color = i == selection.key ? ImGuiCol_PlotLinesHovered : ImGuiCol_Text;
				list->AddCircleFilled(plot.ToScreen({keys[i].time, keys[i].value}), keyRadius, ImGui::GetColorU32(color));
			}
			return changed;
		}

		bool KeyFields(std::vector<Key>& keys)
		{
			if (selection.key < 0 || selection.key >= int(keys.size()))
			{
				ImGui::TextDisabled("Double-click to add a key. Drag to move it. Right-click to delete it.");
				return false;
			}
			Key key = keys[selection.key];
			float position[] = {key.time, key.value};
			float tangents[] = {key.in, key.out};
			bool changed = false;
			if (ImGui::InputNumbers("Time, value", position, 2, ImGuiInputTextFlags_EnterReturnsTrue))
			{
				key.time = position[0];
				key.value = position[1];
				changed = true;
			}
			if (ImGui::DragNumbers("Slope in, out", tangents, 2, .02f))
			{
				key.in = tangents[0];
				key.out = tangents[1];
				changed = true;
			}
			if (changed)
			{
				keys.erase(keys.begin() + selection.key);
				selection.key = Insert(keys, key);
			}
			if (ImGui::SmallButton("Smooth"))
			{
				Smooth(keys, selection.key);
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("Flat"))
			{
				keys[selection.key].in = keys[selection.key].out = 0;
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("Delete key"))
			{
				keys.erase(keys.begin() + selection.key);
				selection.key = -1;
				changed = true;
			}
			return changed;
		}

		bool WrapField(const char* label, const Json& choices, const char* property, Json& curve)
		{
			bool changed = false;
			const std::string current = curve.at(property).get<std::string>();
			if (ImGui::BeginCombo(label, current.c_str()))
			{
				for (const nlohmann::ordered_json& choice : choices)
				{
					const std::string name = choice.get<std::string>();
					if (ImGui::Selectable(name.c_str(), name == current))
					{
						curve[property] = name;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			return changed;
		}

		bool Preview(const char* label, const std::vector<Key>& keys)
		{
			const float height = ImGui::GetFrameHeight();
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImRect frame(origin, origin + ImVec2(ImGui::CalcItemWidth(), height));
			const bool pressed = ImGui::Button("##preview", frame.GetSize());
			ImRect area = frame;
			area.Expand(-3.f);
			Plot(area, Fit(keys)).Draw(keys, frame);
			ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
			ImGui::TextUnformatted(label);
			return pressed;
		}
	}

	bool Field(const char* label, const Json& shape, Json& value)
	{
		bool changed = false;
		// Read everything first. A malformed value must not throw inside an open popup.
		if (value.is_null())
		{
			ImGui::TextDisabled("%s  None", label);
			ImGui::SameLine();
			if (ImGui::SmallButton("Create"))
			{
				value = shape.at("initial");
				changed = true;
			}
			return changed;
		}
		std::vector<CurveEditor::Key> keys = ReadKeys(value);
		const nlohmann::ordered_json& choices = shape.at("choices");
		value.at("PreWrapMode").get_ref<const std::string&>();
		value.at("PostWrapMode").get_ref<const std::string&>();

		ImGui::BeginGroup();
		if (Preview(label, keys))
		{
			selection = {};
			ImGui::OpenPopup("Curve");
		}
		ImGui::SameLine();
		const bool clear = ImGui::SmallButton("Null");
		ImGui::EndGroup();
		if (ImGui::BeginPopup("Curve"))
		{
			bool edited = Canvas(keys);
			edited |= KeyFields(keys);
			if (edited)
			{
				WriteKeys(keys, value);
				changed = true;
			}
			changed |= WrapField("Before first key", choices, "PreWrapMode", value);
			changed |= WrapField("After last key", choices, "PostWrapMode", value);
			ImGui::EndPopup();
		}
		if (clear)
		{
			value = nullptr;
			changed = true;
		}
		return changed;
	}
}

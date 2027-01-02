#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowEmberGameplay.h"
#include "WindowAIChat.h"
#include "EmberMedia.h"
#include "Graphics.h"
#include "PugiXml/src/pugixml.hpp"
#include <algorithm>
#include <cmath>

namespace
{
	constexpr int rates[] = {5, 10, 15, 30, 0};
	constexpr int heights[] = {360, 480, 720, 1080, 0};
}

WindowEmberGameplay::WindowEmberGameplay(WindowAIChat& chat) : chat(chat)
{
	name = Title;
}

const char* WindowEmberGameplay::SettingsKey() const
{
	return "EmberGameplay";
}

void WindowEmberGameplay::Load(const pugi::xml_node& settings)
{
	const int rate = settings.attribute("fps").as_int(15);
	const int resolution = settings.attribute("height").as_int(720);
	fps = std::ranges::contains(rates, rate) ? rate : 15;
	height = std::ranges::contains(heights, resolution) ? resolution : 720;
	autoOpen = settings.attribute("autoOpen").as_bool(false);
}

void WindowEmberGameplay::Save(pugi::xml_node settings) const
{
	for (const char* key : {"fps", "height", "autoOpen"})
	{
		if (!settings.attribute(key))
			settings.append_attribute(key);
	}
	settings.attribute("fps") = fps;
	settings.attribute("height") = height;
	settings.attribute("autoOpen") = autoOpen;
}

void WindowEmberGameplay::Dismiss(int id)
{
	Tile& tile = tiles.at(id);
	if (tile.run)
		tile.run->feed.Request(0, 0, 0);
	Graphics::Destroy(tile.texture);
	tiles.erase(id);
	if (id == maximized)
		maximized = 0;
}

void WindowEmberGameplay::Clear()
{
	while (!tiles.empty())
		Dismiss(tiles.begin()->first);
	suppressed = false;
	focus = false;
}

std::shared_ptr<WindowEmberGameplay::Run> WindowEmberGameplay::StartTest(int id, const std::string& workerName)
{
	if (tiles.contains(id))
	{
		const int selection = maximized;
		Dismiss(id);
		maximized = selection;
	}
	Tile& tile = tiles[id];
	tile.name = workerName.empty() ? "Ember" : workerName;
	tile.run = std::make_shared<Run>();
	tile.run->feed.Create();
	if (autoOpen && !enabled && !hidden && !suppressed)
	{
		keepFocus = true;
		enabled = true;
	}
	return tile.run;
}

bool WindowEmberGameplay::HasTest(int id) const
{
	return tiles.contains(id);
}

void WindowEmberGameplay::Watch(int id)
{
	if (!HasTest(id))
		return;
	maximized = id;
	focus = true;
}

void WindowEmberGameplay::Controls()
{
	auto choose = [](const char* label, int& value, const int (&choices)[5], const char* suffix, const char* unlimited)
	{
		auto description = [&](int option) -> std::string
		{
			if (!option)
				return unlimited;
			return std::to_string(option) + suffix;
		};
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
		if (ImGui::BeginCombo(label, description(value).c_str()))
		{
			for (int option : choices)
			{
				if (ImGui::Selectable(description(option).c_str(), value == option))
					value = option;
			}
			ImGui::EndCombo();
		}
	};
	choose("##previewRate", fps, rates, " FPS", "Unlimited");
	ImGui::SameLine();
	choose("##previewSize", height, heights, "p", "Native");
	if (ImGui::GetContentRegionAvail().x > ImGui::GetFontSize() * 27)
		ImGui::SameLine();
	ImGui::Checkbox("Auto-open on testing", &autoOpen);
	ImGui::Separator();
}

void WindowEmberGameplay::Receive(Tile& tile)
{
	if (!tile.run)
		return;
	Ember::Picture frame;
	float seconds = 0;
	if (tile.run->feed.Read(frame, seconds))
	{
		const unsigned int texture = Graphics::CreateTexture(frame.width, frame.height, frame.rgba.data());
		Graphics::Destroy(tile.texture);
		tile.texture = texture;
		tile.size = {float(frame.width), float(frame.height)};
		tile.seconds = seconds;
		if (!tile.run->ended && std::string_view(tile.run->status) == "Starting")
			tile.run->status = "Running";
		++tile.frames;
	}
	const double now = ImGui::GetTime();
	if (!tile.since || now - tile.since >= 1)
	{
		tile.rate = tile.since ? float(tile.frames / (now - tile.since)) : 0;
		tile.frames = 0;
		tile.since = now;
	}
}

void WindowEmberGameplay::DrawTile(int id, Tile& tile)
{
	Receive(tile);
	const float side = ImGui::GetFrameHeight();
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy({side, side});
	const std::map<int, Ember::Mascot>::const_iterator member = chat.workerMascots.find(id);
	if (member != chat.workerMascots.end())
		member->second.Draw(pos, side, chat.ai.skills.taskAnimations, unsigned(id));
	else if (id == chat.chatSession.Current().id)
		chat.leadMascot.Draw(pos, side, chat.ai.skills.taskAnimations);
	else
		Ember::Mascot::DrawActivity(Ember::Activity::Play, pos, side);
	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(tile.name.c_str());
	ImGui::SameLine();
	if (ImGui::SmallButton(maximized ? "Grid" : "Maximize"))
		maximized = maximized ? 0 : id;
	if (!tile.run || tile.run->ended)
	{
		ImGui::SameLine();
		if (ImGui::SmallButton("Dismiss"))
			dismiss = id;
	}
	const char* status = tile.outcome.c_str();
	if (tile.run)
	{
		status = tile.run->result ? tile.run->result : tile.run->status;
		if (tile.run->ended || !tile.texture)
			tile.seconds = tile.run->seconds;
	}
	ImGui::TextWrapped("%s   %.2f s   %.1f FPS", status, tile.seconds, tile.run && !tile.run->ended ? tile.rate : 0.f);
	const ImVec2 room = ImGui::GetContentRegionAvail();
	if (room.x < 1 || room.y < 1)
		return;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##preview", room);
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		maximized = maximized ? 0 : id;
	if (!ImGui::IsItemVisible())
		return;
	tile.requested = room;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(origin, origin + room, IM_COL32(12, 12, 12, 255));
	if (tile.texture)
	{
		const ImVec2 size = tile.size * std::min(room.x / tile.size.x, room.y / tile.size.y);
		const ImVec2 start = origin + (room - size) * .5f;
		draw->AddImage(Graphics::UiTexture(tile.texture), start, start + size);
	}
	else
	{
		const char* message = tile.run && !tile.run->ended ? "Waiting for a Game frame" : "No frame captured";
		draw->AddText(origin + (room - ImGui::CalcTextSize(message)) * .5f, IM_COL32(195, 195, 195, 255), message);
	}
}

void WindowEmberGameplay::Update()
{
	if (focus)
	{
		ImGui::SetNextWindowFocus();
		focus = false;
	}
	if (BeginWindow() && enabled)
	{
		Controls();
		if (tiles.empty())
			ImGui::TextWrapped("Ember and mini-Ember gameplay tests will appear here. Keep this panel visible to watch.");
		else
		{
			const int selection = maximized;
			const int count = selection ? 1 : int(tiles.size());
			const ImVec2 room = ImGui::GetContentRegionAvail();
			const ImVec2 gap = ImGui::GetStyle().ItemSpacing;
			const float em = ImGui::GetFontSize();
			const int columns = std::clamp(int(std::ceil(std::sqrt(float(count)))), 1, std::max(1, int(room.x / (17 * em))));
			const int rows = (count + columns - 1) / columns;
			const ImVec2 size(std::max(1.f, (room.x - gap.x * (columns - 1)) / columns),
				std::max(9 * em, (room.y - gap.y * (rows - 1)) / rows));
			int index = 0;
			for (std::pair<const int, Tile>& entry : tiles)
			{
				if (selection && selection != entry.first)
					continue;
				if (index++ % columns)
					ImGui::SameLine();
				ImGui::PushID(entry.first);
				if (ImGui::BeginChild("##tile", size, ImGuiChildFlags_Borders))
					DrawTile(entry.first, entry.second);
				ImGui::EndChild();
				ImGui::PopID();
			}
		}
	}
	ImGui::End();
	if (!enabled)
		suppressed = true;
	if (dismiss)
	{
		Dismiss(dismiss);
		dismiss = 0;
	}
}

void WindowEmberGameplay::FinishFrame()
{
	for (std::pair<const int, Tile>& entry : tiles)
	{
		Tile& tile = entry.second;
		if (!tile.run)
			continue;
		if (tile.run->ended)
		{
			tile.outcome = tile.run->result ? tile.run->result : tile.run->status;
			tile.seconds = tile.run->seconds;
			tile.run.reset();
			continue;
		}
		const bool visible = enabled && !hidden && (!maximized || maximized == entry.first);
		const int width = visible ? int(tile.requested.x) : 0;
		int rows = visible ? int(tile.requested.y) : 0;
		if (height)
			rows = std::min(rows, height);
		tile.run->feed.Request(width, rows, fps);
		tile.requested = {};
	}
}

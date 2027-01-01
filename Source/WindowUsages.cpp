#include "WindowUsages.h"
#include "GameObject.h"
#include "ModuleFileSystem.h"
#include "ModuleScene.h"
#include "ProjectCatalog.h"
#include "SceneFormat.h"
#include "ScriptRuntime.h"
#include "WindowCodeEditor.h"

WindowUsages::WindowUsages()
{
	name = "Find Usages";
}

void WindowUsages::Find(const std::string& path)
{
	previous.clear();
	Search(path);
}

void WindowUsages::Search(const std::string& path)
{
	asset = path;
	message.clear();
	results = {};
	try
	{
		rootId = ScriptUI::Scene().Authored()->uuid;
		results = ProjectHistory::current->FindUsages(asset);
	}
	catch (const std::exception& error)
	{
		message = error.what();
	}
}

void WindowUsages::Navigate(const ProjectHistory::Usage& usage)
{
	message.clear();
	if (usage.path == "BuildSettings.json")
	{
		revealSettings();
		return;
	}
	if (!usage.path.empty() && !FileSystemProperties::Instance()->CanUserRead(usage.path))
	{
		message = "The file is no longer available. Refresh the results.";
		return;
	}
	if (!usage.current && !usage.path.ends_with(".sc"))
	{
		if (!revealAsset(usage.path))
			message = "Cannot find this file in the Library. Refresh the results.";
		return;
	}

	ModuleScene& scene = ScriptUI::Scene();
	if (scene.Playing())
	{
		message = "Stop Play to select a node in the editable scene.";
		return;
	}
	auto select = [this, id = usage.object]
	{
		GameObject* object = Scripts::Find(ScriptUI::Scene().Authored(), id);
		if (object)
			revealObject(object);
		else
			message = "This node has changed or been removed. Refresh the results.";
	};
	if (usage.current)
	{
		if (scene.Authored()->uuid == rootId && (scene.editingPrefab || scene.CurrentPath() == usage.path))
			select();
		else
			message = "The open scene has changed. Refresh the results.";
	}
	else if (scene.editingPrefab)
	{
		message = "Return from prefab editing before opening a scene.";
	}
	else if (scene.CurrentPath() == usage.path)
	{
		select();
	}
	else
	{
		std::error_code error;
		if (!SceneFormat::IsAssetPath(usage.path) || !std::filesystem::is_regular_file(Projects::FromUtf8(usage.path), error))
		{
			message = "The scene is no longer available. Refresh the results.";
			return;
		}
		ProjectHistory::current->Switch(usage.path, std::move(select));
	}
}

void WindowUsages::DrawMatches()
{
	std::string follow;
	int index = 0;
	for (const ProjectHistory::Usage& usage : results.matches)
	{
		ImGui::PushID(index++);
		const bool settings = usage.path == "BuildSettings.json";
		const bool scene = usage.path.ends_with(".sc");
		const char* action = "Show in Library";
		if (settings)
			action = "Project Settings";
		else if (usage.current)
			action = "Select Node";
		else if (scene)
			action = "Open Scene";

		ImGui::Separator();
		if (!usage.label.empty())
			ImGui::TextWrapped("%s", usage.label.c_str());
		const char* file = usage.path.empty() ? "Untitled scene" : usage.path.c_str();
		ImGui::TextWrapped("%s%s", file, usage.current ? " (open)" : "");
		if (ImGui::SmallButton(action))
			Navigate(usage);
		if (!settings && !scene && !usage.current && usage.path != asset)
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Find Usages"))
				follow = usage.path;
		}
		ImGui::PopID();
	}
	if (!follow.empty())
	{
		previous.push_back(asset);
		Search(follow);
		ImGui::SetScrollY(0);
	}
}

void WindowUsages::Update()
{
	ImGui::SetNextWindowSize({480, 360}, ImGuiCond_FirstUseEver);
	if (BeginWindow())
	{
		if (asset.empty())
		{
			ImGui::TextWrapped("Right-click an asset in the Library and choose Find Usages.");
		}
		else
		{
			if (!previous.empty())
			{
				if (ImGui::Button("Back"))
				{
					Search(previous.back());
					previous.pop_back();
				}
				ImGui::SameLine();
			}
			if (ImGui::Button("Refresh"))
				Search(asset);
			ImGui::SameLine();
			ImGui::Text("%zu matches", results.matches.size());
			ImGui::TextWrapped("%s", asset.c_str());
			ImGui::TextWrapped("Stored references only. Scripts that look up assets at runtime may not appear.");
			if (!message.empty())
				ImGui::TextWrapped("%s", message.c_str());
			if (!results.unreadable.empty() && ImGui::TreeNode("Skipped files", "Skipped %zu unreadable files", results.unreadable.size()))
			{
				for (const std::string& path : results.unreadable)
				{
					ImGui::TextWrapped("%s", path.c_str());
				}
				ImGui::TreePop();
			}
			if (ImGui::BeginChild("##Matches"))
				DrawMatches();
			ImGui::EndChild();
		}
	}
	ImGui::End();
}

const char* WindowUsages::SettingsKey() const
{
	return "FindUsages";
}

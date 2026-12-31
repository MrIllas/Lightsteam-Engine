#include "NewScript.h"
#include "Authoring.h"
#include "GameObject.h"
#include "ModuleScene.h"
#include "WindowCodeEditor.h"

#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <utility>

namespace
{
	std::string ScriptPath(const std::string& name)
	{
		return "Assets/" + name + ".cs";
	}
}

std::string NewScript::Problem(const std::string& name)
{
	if (name.empty()) return "Enter a name.";
	const bool valid = !std::isdigit(static_cast<unsigned char>(name.front())) && std::ranges::all_of(name, [](unsigned char letter)
	{
		return letter < 128 && (std::isalnum(letter) || letter == '_');
	});
	if (!valid) return "Use letters, numbers and _, and don't start with a number.";
	if (Authoring::GetProject().Types().contains(name)) return "A script with this name already exists.";
	std::error_code error;
	if (std::filesystem::exists(ScriptPath(name), error)) return ScriptPath(name) + " already exists.";
	return "";
}

bool NewScript::DrawForm(const std::string& query, bool opening, const std::vector<GameObject*>& objects)
{
	if (opening)
	{
		name = query;
		failure.clear();
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::TextUnformatted("Name");
	ImGui::SetNextItemWidth(-FLT_MIN);
	const bool entered = ImGui::InputText("##Name", &name, ImGuiInputTextFlags_EnterReturnsTrue);
	if (ImGui::IsItemEdited()) failure.clear();
	const std::string problem = Problem(name);
	const std::string& message = problem.empty() ? failure : problem;
	if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
	ImGui::BeginDisabled(!problem.empty());
	const bool pressed = ImGui::Button("Create and Add", {-FLT_MIN, 0});
	ImGui::EndDisabled();
	return (pressed || entered) && problem.empty() && Create(objects);
}

bool NewScript::Create(const std::vector<GameObject*>& objects)
{
	const std::string destination = ScriptPath(name);
	const Authoring::Result result = ScriptUI::Create(destination);
	if (!result.ok)
	{
		failure = result.Message();
		return false;
	}
	path = destination;
	scenePath = ScriptUI::Scene().CurrentPath();
	attached.clear();
	nodes.clear();
	for (const GameObject* object : objects) nodes.push_back(object->uuid);
	return true;
}

void NewScript::DrawStatus(const GameObject& object)
{
	if (path.empty() || std::ranges::find(nodes, object.uuid) == nodes.end()) return;
	const Authoring::Project& project = Authoring::GetProject();
	const std::string script = std::filesystem::path(path).stem().string();
	if (project.Busy()) ImGui::TextWrapped("Adding %s...", script.c_str());
	else if (project.Status().at("state") == "Failed") ImGui::TextWrapped("%s not added: scripts have compile errors.", script.c_str());
	else ImGui::TextWrapped("%s is added when scripts compile.", script.c_str());
	if (ImGui::SmallButton("Don't add")) path.clear();
	ImGui::SetItemTooltip("Keep the script file, but don't attach it to the node.");
}

void NewScript::Update(ModuleScene& scene)
{
	if (path.empty()) return;
	const Authoring::Project& project = Authoring::GetProject();
	if (scene.Playing() || scene.CurrentPath() != scenePath || !project.Buffers().contains(path))
	{
		path.clear();
		return;
	}
	if (project.Busy()) return;
	for (const auto& [type, info] : project.Types().items())
	{
		if (info.at("path") != path) continue;
		Attach(scene, type);
		return;
	}
}

void NewScript::Attach(ModuleScene& scene, const std::string& type)
{
	path.clear();
	for (const std::string& node : nodes)
	{
		// A node can be deleted while its script compiles.
		if (!Scripts::Find(scene.Authored(), node)) continue;
		const Authoring::Result result = Authoring::GetProject().Attach(scene, node, type);
		if (!ScriptUI::Report(result)) continue;
		if (attached.empty()) attached = result.data.at("instanceId").get<std::string>();
	}
}

std::string NewScript::TakeAttached()
{
	return std::exchange(attached, {});
}

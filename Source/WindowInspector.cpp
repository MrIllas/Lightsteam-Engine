#include "WindowInspector.h"
#include "WindowCodeEditor.h"

#include "ModuleScene.h"
#include "GameObject.h"

#include "ImGui/misc/cpp/imgui_stdlib.h"

// Keep the component chooser editor-only. Scripts can repeat even when the container exists.
void GameObject::UpdateComponentMenuGUI()
{
    ImGui::NewLine();
    ImGui::Separator();
    ImGui::NewLine();
    if (!ImGui::BeginCombo("##add", "Add Component", ImGuiComboFlags_PopupAlignLeft)) return;
    for (int i=TRANSFORM; i<LAST; ++i) {
        auto type=static_cast<CO_TYPE>(i);
        if (type==SCRIPT) {
            auto& project=Authoring::project();
            ImGui::SeparatorText("C# scripts");
            for (auto& [name,info]:project.types().items())
                if (ImGui::Selectable(name.c_str())) ScriptUI::report(project.attach(ScriptUI::scene(),uuid,name));
            if (ImGui::Selectable("New behaviour...")) ScriptUI::newBehaviour("Assets");
        } else if (!GetComponent(type) && ImGui::Selectable(ComponentTypeToString(type))) CreateComponent(type);
    }
    ImGui::EndCombo();
}

WindowInspector::WindowInspector(bool enabled) : Window(enabled)
{
	name = "Inspector";
}

WindowInspector::~WindowInspector()
{

}

void WindowInspector::Start()
{
	sceneInstance = SceneProperties::Instance();
}

void WindowInspector::DrawOptions()
{
	if (ImGui::Checkbox("Show Debug", &showDebug))
		expandDebug = showDebug;
}

void WindowInspector::Update()
{
	if (BeginWindow())
	{
		//Each Component manages its own ImGui
		GameObject* go = IterateGameObject(sceneInstance->root);

		if (go != nullptr)
		{
			auto& scene=ScriptUI::scene();
			ImGui::BeginDisabled(scene.Playing());
			float windowWidth = ImGui::GetWindowWidth(); //Window Inspector width.
			
			if (ImGui::InputText("##Name", &go->name))
			{
				if (go->name.size() == 0) go->name = "NoName";
			}
			ImGui::EndDisabled();

			if (showDebug)
			{
				if (expandDebug) ImGui::SetNextItemOpen(true);
				expandDebug = false;
				if (ImGui::CollapsingHeader("Debug"))
					ImGui::Text("UUID: %s", go->uuid.c_str());
			}

			if (go != sceneInstance->root)
			{
				ImGui::BeginDisabled(scene.Playing());
				for (auto const& component : go->components)
				{
					std::string aux = ComponentTypeToString(component.second->type);

					if (ImGui::CollapsingHeader(aux.c_str(), ImGuiTreeNodeFlags_Leaf))
					{
						//Active checkbox
						aux.insert(0, "Active##");
						ImGui::Checkbox(aux.c_str(), &component.second->active);

						//Delete component button
						aux.erase(0, 8);
						aux.insert(0, "DELETE##");
						ImGui::SameLine(windowWidth - 60);
						if (component.first!=SCRIPT && ImGui::Button(aux.c_str(), ImVec2(0, 0)))
						{
							go->DeleteComponent(component.second->type);
							break;
						}
						ImGui::Separator();


						component.second->UpdateGUI();
						ImGui::NewLine();
					}
				}
				go->UpdateComponentMenuGUI();
				ScriptUI::inspector(scene,*go);
				ImGui::EndDisabled();
			}
		}
		
	}
	ImGui::End();
}

GameObject* WindowInspector::IterateGameObject(GameObject* go)
{
	GameObject* toReturn = go;

	if (go->selected) return go;
	else
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			toReturn = IterateGameObject(go->children[i]);
			
			if ( toReturn  != nullptr && toReturn->selected) return toReturn;

			if (go->children[i]->selected)
			{
				return go->children[i];
			}
		}
	}

	return nullptr;
}

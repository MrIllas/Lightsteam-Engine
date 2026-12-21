#include "Graphics.h"
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include <stdint.h>

#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"

#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include "ImGuiUtils.h"

#include "ResourceModel.h"
#include "ResourceMesh.h"

#include "MeshImporter.h"
#include "MeshRenderer.h"

#include "BaseShaders.h"

WindowLibrary::WindowLibrary(bool enabled) : Window(enabled)
{
	name = "Library";
}

WindowLibrary::~WindowLibrary()
{
	RELEASE(package);
}

void WindowLibrary::Start()
{
	fsIntance = FileSystemProperties::Instance();
	sInstance = SceneProperties::Instance();
	resInstance = ResourceProperties::Instance();

	currentFolder = fsIntance->rootFolder;
	fsIntance->currentFolder = currentFolder;

	leftWin = 0;
	rightWin = 0;
}

void WindowLibrary::Update()
{
	// ImGui loads the saved layout on the first frame, after Start().
	if (!ImGui::FindWindowByName(name.c_str()) && !ImGui::FindWindowSettingsByID(ImHashStr(name.c_str())))
	{
		if (auto* previous = ImGui::FindWindowSettingsByID(ImHashStr("Project")))
		{
			auto layout = *previous;
			layout.ID = ImHashStr(name.c_str());
			ImGui::ClearWindowSettings("Project");
			*ImGui::CreateNewWindowSettings(name.c_str()) = layout;
		}
	}

	if (ImGui::Begin(name.c_str(), &enabled))
	{
		
		ImVec2 winSize = ImGui::GetContentRegionAvail();
		leftWin = 150;
		rightWin = winSize.x;// -150;
		
		

		/*ImGui::DrawSplitter(0, 10, &leftWin, &rightWin, 150, 200);*/
		
		/*if (leftWin > 0.0f)
		{
			Hierarchy();
		}*/

		/*ImGui::SameLine();*/

		/*if (rightWin > 0.0f)
		{*/
			BoxView();

			RightClickMenuContextWindow();
		//}

		PopUpFileName();

	}
	ImGui::End();

	fsIntance->currentFolder = currentFolder;
}

void WindowLibrary::Hierarchy()
{
	if (ImGui::BeginChild("Library##Hierarchy", ImVec2(leftWin, 0), true))
	{
		for (int i = 0; i < currentFolder->children.size(); ++i)
		{
			ImGui::Text(currentFolder->children[i]->name.c_str());
		}
	}
	ImGui::EndChild();
}

static bool LibraryIconButton(const char* id, const char* label, float size, bool flip = false)
{
	auto texture = ImGui::GetCurrentContext()->GetLabelIcon(label);
	if (!texture) return ImGui::Button(id, {size, size});
	return ImGui::ImageButton(id, texture, {size, size}, {0, flip ? 1.f : 0.f},
		{1, flip ? 0.f : 1.f}, {}, ImGui::GetStyleColorVec4(ImGuiCol_Text));
}

void WindowLibrary::BoxView()
{
	static float padding = 12.0f; // 8.0f;
	static float itemSize = 64;//64;
	float cellSize = itemSize + padding;

	if (ImGui::BeginChild("Library##BoxView", ImVec2(rightWin, 0), true))
	{
		float panelWidth = ImGui::GetContentRegionAvail().x;
		int columnCount = (int)(panelWidth / (cellSize + padding*2));

		if (columnCount <= 0) columnCount = 1;

		ImGui::Columns(columnCount, 0, false);

		//Go to previous folder topping the root Project folder
		if (currentFolder != fsIntance->rootFolder)
		{
			if (LibraryIconButton("iconBack", "Back", cellSize, true)) currentFolder = currentFolder->parent;
			ImGui::NextColumn();
		}

        auto& scripts=Authoring::project().buffers();
        // Keep script files in sync without invalidating the resource manager's cached non-script items.
        std::erase_if(currentFolder->projectItem,[&](ProjectItem* item){
            if (_stricmp(item->extension.c_str(),"cs") || scripts.contains(item->path)) return false;
            delete item;
            return true;
        });
        static std::vector<std::string> scanned;
        std::vector<std::string> paths;
        for (auto& [path,d]:scripts) paths.push_back(path);
        if (scanned!=paths) {
            ProjectManager::FolderSystemUpdate(currentFolder);
            scanned=std::move(paths);
        }
		//Iterate folders
		for (int i = 0; i < currentFolder->children.size(); ++i)
		{
			//if (currentFolder->children[i]->name == "Primitives") continue;

			if (LibraryIconButton(currentFolder->children[i]->name.c_str(), "Library", cellSize))
			{
				ProjectManager::FolderSystemUpdate(currentFolder->children[i]);
				resInstance->requestFolderFileCheck = true;
				currentFolder = currentFolder->children[i];
			}
			else ImGui::Text(currentFolder->children[i]->name.c_str());
			ImGui::NextColumn();
		}

		//Iterate files
		for (int k = 0; k < currentFolder->projectItem.size(); ++k)
		{
			ImGui::PushID(k);
			auto script=scripts.contains(currentFolder->projectItem[k]->path);
			const auto& extension = currentFolder->projectItem[k]->extension;
			const char* icon = "Library.Default";
			if (!_stricmp(extension.c_str(), "cs")) icon = "Library.CSharp";
			else if (!_stricmp(extension.c_str(), "material")) icon = "Library.Material";
			if (LibraryIconButton("##asset", icon, cellSize))
			{
				switch (str2int(currentFolder->projectItem[k]->extension.c_str()))
				{
					case str2int("dds"):
					case str2int("png"):
						break;
					case str2int("fbx"):
					case str2int("FBX"):
					case str2int("dae"):
					case str2int("DAE"):
						currentFolder->projectItem[k]->active = !currentFolder->projectItem[k]->active;
						break;
					default:
						
						break;
				}
			}


			if (ImGui::IsItemHovered())
			{ //Hover tooltip
				ImGui::SetTooltip(currentFolder->projectItem[k]->name.c_str());

				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					auto item = currentFolder->projectItem[k];
					if (script) ScriptUI::open(item->path);
					else if (!_stricmp(item->extension.c_str(), "shader") || !_stricmp(item->extension.c_str(), "lss"))
						EditorProperties::Instance()->codeEditor->OpenShader(item->resUuid);
				}
			}

			//POPUP MENU over item
			if (RightClickMenuContextItem(currentFolder->projectItem[k])<0) {
                ImGui::PopID(); --k; continue;
            }

			//Drag
			if (ImGui::BeginDragDropSource())
			{
				if (script) {
                    auto& path=currentFolder->projectItem[k]->path;
                    ImGui::SetDragDropPayload("ScriptPath",path.c_str(),path.size()+1);
                } else ImGui::SetDragDropPayload("ContentBrowserItem", currentFolder->projectItem[k], sizeof(ProjectItem));
				
				std::string tooltip = "Dragging ";
				tooltip += currentFolder->projectItem[k]->name;
				ImGui::Text(tooltip.c_str());

				ImGui::EndDragDropSource();
			}

			ImGui::Text(currentFolder->projectItem[k]->name.c_str());
			if (currentFolder->projectItem[k]->active) ExecuteItemActive(currentFolder->projectItem[k], cellSize);

		

			ImGui::NextColumn();
			ImGui::PopID();
		}

		ImGui::Columns(1);
		//Options

		/*ImGui::SliderFloat("Zoom", &itemSize, 16, 128, "%.0f");
		ImGui::SliderFloat("Pad", &padding, 0, 32);*/

	}
	ImGui::EndChild();
}


void WindowLibrary::ExecuteItemActive(ProjectItem* item, float cellSize)
{
	ResourceModel* res = (ResourceModel*)ResourceProperties::Instance()->resources[item->resUuid];

	for (ResourceMesh* mesh : res->meshes)
	{
		//if (mesh.second != nullptr)
		//{
			ImGui::NextColumn();
			
			std::string auxStr = mesh->GetUUID();
			if (ImGui::Button(auxStr.c_str(), {cellSize, cellSize}))
			{
				
			}

			if (ImGui::BeginDragDropSource())
			{
				if (package != nullptr) RELEASE(package);

				package = new std::string(res->GetUUID());
				package->append("/");
				package->append(auxStr);

				ImGui::SetDragDropPayload("MeshCFF", package, sizeof(std::string));

				std::string tooltip = "Dragging ";
				tooltip += mesh->GetProjectFile();
				ImGui::Text(tooltip.c_str());

				ImGui::EndDragDropSource();
			}

		//}
	}
	
}

int WindowLibrary::RightClickMenuContextItem(ProjectItem* item)
{
	if (ImGui::IsPopupOpen("ProjectItemMenu##Window")) return 0;
	int toReturn = 0;

	bool pop = ImGui::BeginPopupContextItem("ProjectItemMenu##Item", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);

	if (pop)
	{
		toReturn = RightClickMenuContent(item);

		ImGui::EndPopup();
	}

	return toReturn;
}

int WindowLibrary::RightClickMenuContextWindow()
{
	if (ImGui::IsPopupOpen("ProjectItemMenu##Item")) return 0;
	int toReturn = 0;

	bool pop = ImGui::BeginPopupContextItem("ProjectItemMenu##Window", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);
	
	if (pop)
	{
		toReturn = RightClickMenuContent();
		
		ImGui::EndPopup();
	}

	return toReturn;
}


int WindowLibrary::RightClickMenuContent(ProjectItem* item)
{

    if (item && !_stricmp(item->extension.c_str(),"cs")) {
        if (ImGui::MenuItem("Open C#")) ScriptUI::open(item->path);
        if (ImGui::MenuItem("Rename / move...")) ScriptUI::manage(currentFolder->path,item->path);
        if (ImGui::MenuItem("Delete...")) ScriptUI::manage(currentFolder->path,item->path,true);
        return 0;
    }
	if (ImGui::MenuItem("DELETE", 0, false, item && !ScriptUI::scene().Playing()))
	{
		if (!EditorProperties::Instance()->codeEditor->PrepareDeleteShader(item->path)) return 0;
		LOG(LOG_TYPE::ATTENTION, "DELETE PROJECT ITEM %s", item->name.c_str());

		std::map<std::string, Resource*>::iterator iterator = resInstance->resources.find(item->resUuid);
		Resource* resource = iterator->second; // Need a pointer var for RELEASE.

		ProjectManager::RemoveFile(iterator->second->GetProjectFile());
		ProjectManager::RemoveFile(iterator->second->GetAssetsFile());
		ProjectManager::RemoveFile(item->GetMeta());
		
		currentFolder->projectItem.erase(std::find(currentFolder->projectItem.begin(), currentFolder->projectItem.end(), item));

		resInstance->resources.erase(iterator);

		RELEASE(item);

		//The delete of resources is handled by a vector on the next iterator iterator. 
		//PlanDelete() method only tells the pointes on the components that they should nullptr themselves.
		//Component's pointer = nullptr -> End of engine iteration -> Delete of pointers from memory
		resource->PlanDelete();
		resInstance->planDeleteLib.push_back(resource);

		return -1;
	}

	if (ImGui::BeginMenu("Create"))
	{
		/*if (ImGui::MenuItem("Folder", 0, false))
		{
			ProjectManager::CreateDir("dir");
		}*/

        if (ImGui::MenuItem("C# behaviour...")) ScriptUI::manage(currentFolder->path);
		if (ImGui::MenuItem("Material", 0, false))
		{
			newFileData = NewFileData("NewMaterialFile", ".material", "");
		}

		if (ImGui::MenuItem("Shader", 0, false))
		{
			newFileData = NewFileData("NewShaderFile", ".shader", InEngineShaders::newShaderTextFile);
		}

		ImGui::EndMenu();
	}

	return 0;
}

void WindowLibrary::PopUpFileName()
{
	if (newFileData.openPopUp) ImGui::OpenPopup("PopUpFileName");
	else return;
	
	std::string pathfile = currentFolder->path;
	pathfile += "/";


	if (ImGui::BeginPopup("PopUpFileName", ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::InputText(newFileData.extension.c_str(), &newFileData.placeHolderName, ImGuiInputTextFlags_AutoSelectAll);

		if (ImGui::Button("Cancel"))
		{
			newFileData.openPopUp = false;
		}

		ImGui::SameLine(0, 4);

		if (ImGui::Button("Create"))
		{
			pathfile += newFileData.placeHolderName + newFileData.extension;
			ProjectManager::SaveJSON(pathfile, newFileData.buffer);

			ProjectManager::FolderSystemUpdate(currentFolder);
			resInstance->requestFolderFileCheck = true;
			newFileData.openPopUp = false;
		}
		

		ImGui::EndPopup();
	}
}

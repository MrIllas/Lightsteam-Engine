#include "Graphics.h"
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include <stdint.h>

#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "LibraryFolder.h"
#include "LibraryManager.h"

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

	Graphics::destroy(iconFbx);
	Graphics::destroy(iconObj);
	Graphics::destroy(iconBack);
	Graphics::destroy(iconFolder);
	Graphics::destroy(iconJpg);
	Graphics::destroy(iconPng);
	Graphics::destroy(iconMaterial);
	Graphics::destroy(iconShader);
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

	iconFbx = TextureImporter::ImportResourceIcon("Resources/icons/icon_fbx.dds");
	iconObj = TextureImporter::ImportResourceIcon("Resources/icons/icon_obj.dds");
	iconBack = TextureImporter::ImportResourceIcon("Resources/icons/icon_back.dds");
	iconFolder = TextureImporter::ImportResourceIcon("Resources/icons/icon_folder.dds");
	iconJpg = TextureImporter::ImportResourceIcon("Resources/icons/icon_jpg.dds");
	iconPng = TextureImporter::ImportResourceIcon("Resources/icons/icon_png.dds");
	iconMaterial = TextureImporter::ImportResourceIcon("Resources/icons/icon_material.dds");
	iconShader = TextureImporter::ImportResourceIcon("Resources/icons/icon_shader.dds");

}

void WindowLibrary::Update()
{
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

		//Go to previous folder topping the root Library folder
		if (currentFolder != fsIntance->rootFolder)
		{
			if (ImGui::ImageButton("iconBack", Graphics::uiTexture(iconBack), { cellSize, cellSize})) currentFolder = currentFolder->parent;
			ImGui::NextColumn();
		}

        auto& scripts=Authoring::project().buffers();
        // Keep script files in sync without invalidating the resource manager's cached non-script items.
        std::erase_if(currentFolder->libItem,[&](LibraryItem* item){
            if (_stricmp(item->extension.c_str(),"cs") || scripts.contains(item->path)) return false;
            delete item;
            return true;
        });
        static std::vector<std::string> scanned;
        std::vector<std::string> paths;
        for (auto& [path,d]:scripts) paths.push_back(path);
        if (scanned!=paths) {
            LibraryManager::FolderSystemUpdate(currentFolder);
            scanned=std::move(paths);
        }
		//Iterate folders
		for (int i = 0; i < currentFolder->children.size(); ++i)
		{
			//if (currentFolder->children[i]->name == "Primitives") continue;

			if (ImGui::ImageButton(currentFolder->children[i]->name.c_str(), Graphics::uiTexture(iconFolder), { cellSize, cellSize }))
			{
				LibraryManager::FolderSystemUpdate(currentFolder->children[i]);
				resInstance->requestFolderFileCheck = true;
				currentFolder = currentFolder->children[i];
			}
			else ImGui::Text(currentFolder->children[i]->name.c_str());
			ImGui::NextColumn();
		}

		//Iterate files
		for (int k = 0; k < currentFolder->libItem.size(); ++k)
		{
			ImGui::PushID(k);
			auto script=scripts.contains(currentFolder->libItem[k]->path);
			if (ImGui::ImageButton("iconMaterial", Graphics::uiTexture(iconMaterial), {cellSize, cellSize}))
			{
				switch (str2int(currentFolder->libItem[k]->extension.c_str()))
				{
					case str2int("dds"):
					case str2int("png"):
						break;
					case str2int("fbx"):
					case str2int("FBX"):
					case str2int("dae"):
					case str2int("DAE"):
						currentFolder->libItem[k]->active = !currentFolder->libItem[k]->active;
						break;
					default:
						
						break;
				}
			}


			if (ImGui::IsItemHovered())
			{ //Hover tooltip
				ImGui::SetTooltip(currentFolder->libItem[k]->name.c_str());

				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					auto item = currentFolder->libItem[k];
					if (script) ScriptUI::open(item->path);
					else if (!_stricmp(item->extension.c_str(), "shader") || !_stricmp(item->extension.c_str(), "lss"))
						EditorProperties::Instance()->codeEditor->OpenShader(item->resUuid);
				}
			}

			//POPUP MENU over item
			if (RightClickMenuContextItem(currentFolder->libItem[k])<0) {
                ImGui::PopID(); --k; continue;
            }

			//Drag
			if (ImGui::BeginDragDropSource())
			{
				if (script) {
                    auto& path=currentFolder->libItem[k]->path;
                    ImGui::SetDragDropPayload("ScriptPath",path.c_str(),path.size()+1);
                } else ImGui::SetDragDropPayload("ContentBrowserItem", currentFolder->libItem[k], sizeof(LibraryItem));
				
				std::string tooltip = "Dragging ";
				tooltip += currentFolder->libItem[k]->name;
				ImGui::Text(tooltip.c_str());

				ImGui::EndDragDropSource();
			}

			ImGui::Text(currentFolder->libItem[k]->name.c_str());
			if (currentFolder->libItem[k]->active) ExecuteItemActive(currentFolder->libItem[k], cellSize);

		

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


void WindowLibrary::ExecuteItemActive(LibraryItem* item, float cellSize)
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
				tooltip += mesh->GetLibraryFile();
				ImGui::Text(tooltip.c_str());

				ImGui::EndDragDropSource();
			}

		//}
	}
	
}

int WindowLibrary::RightClickMenuContextItem(LibraryItem* item)
{
	if (ImGui::IsPopupOpen("LibraryItemMenu##Window")) return 0;
	int toReturn = 0;

	bool pop = ImGui::BeginPopupContextItem("LibraryItemMenu##Item", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);

	if (pop)
	{
		toReturn = RightClickMenuContent(item);

		ImGui::EndPopup();
	}

	return toReturn;
}

int WindowLibrary::RightClickMenuContextWindow()
{
	if (ImGui::IsPopupOpen("LibraryItemMenu##Item")) return 0;
	int toReturn = 0;

	bool pop = ImGui::BeginPopupContextItem("LibraryItemMenu##Window", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);
	
	if (pop)
	{
		toReturn = RightClickMenuContent();
		
		ImGui::EndPopup();
	}

	return toReturn;
}


int WindowLibrary::RightClickMenuContent(LibraryItem* item)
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
		LOG(LOG_TYPE::ATTENTION, "DELETE LIBITEM %s", item->name.c_str());

		std::map<std::string, Resource*>::iterator iterator = resInstance->resources.find(item->resUuid);
		Resource* resource = iterator->second; // Need a pointer var for RELEASE.

		LibraryManager::RemoveFile(iterator->second->GetLibraryFile());
		LibraryManager::RemoveFile(iterator->second->GetAssetsFile());
		LibraryManager::RemoveFile(item->GetMeta());
		
		currentFolder->libItem.erase(std::find(currentFolder->libItem.begin(), currentFolder->libItem.end(), item));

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
			LibraryManager::CreateDir("dir");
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
			LibraryManager::SaveJSON(pathfile, newFileData.buffer);

			LibraryManager::FolderSystemUpdate(currentFolder);
			resInstance->requestFolderFileCheck = true;
			newFileData.openPopUp = false;
		}
		

		ImGui::EndPopup();
	}
}

#include "LibraryImport.h"
#include "AnimationImport.h"
#include "AssetVault.h"
#include "EmberMedia.h"
#include "EmberPaths.h"
#include "GameTime.h"
#include "LibraryFiles.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ProjectManager.h"
#include "Radiance.h"
#include "WindowCodeEditor.h"
#include "ModuleScene.h"
#include "Tools/AssimpUtilities.h"
#include "ImGui/imgui_internal.h"
#include <stdexcept>

namespace fs = std::filesystem;
using Projects::FromUtf8;
using Projects::Utf8;

namespace
{
	fs::path Destination(const std::string& path)
	{
		FileSystemProperties* files = FileSystemProperties::Instance();
		if (!files->IsAssetPath(path) || !files->CanUserWrite(path))
		{
			throw std::runtime_error("Choose a writable Library folder.");
		}
		return AssetVault::CheckedPath(".", path);
	}

	// Throws when the importer cannot read the file.
	void CheckModel(const std::string& path)
	{
		const std::string extension = FromUtf8(path).extension().string();
		if (_stricmp(extension.c_str(), ".glb") == 0 || _stricmp(extension.c_str(), ".gltf") == 0)
			Animation::ReadGltf(path);
		else
			AssimpUtilities::Import(path);
	}

	void AddFile(const fs::path& source, const std::string& target)
	{
		ProjectFolder* folder = LibraryFiles::FindFolder(Utf8(FromUtf8(target).parent_path()));
		if (!folder || folder->ReadOnly() || fs::exists(Destination(target + ".meta")))
		{
			throw std::runtime_error("The destination is no longer available.");
		}
		// Never overwrite a file that appeared after the name was chosen.
		fs::copy_file(source, Destination(target));
		ProjectManager::FolderSystemUpdate(folder);
		ResourceProperties::Instance()->requestFolderFileCheck = true;
		ProjectHistory::current->Imported();
	}
}

void LibraryImport::Drop(const std::string& path, const std::string& folder)
{
	try
	{
		const std::filesystem::path source = FromUtf8(path);
		const std::string name = Utf8(source.filename());
		if (!LibraryFiles::ValidName(name) || !fs::is_regular_file(source))
			return;
		const std::string target = folder + "/" + name;
		const std::filesystem::path file = Destination(target);
		if (!fs::exists(file) && !fs::exists(Destination(target + ".meta")))
		{
			AddFile(source, target);
			return;
		}

		// Retain the original folder even if the user browses elsewhere before resolving the drop.
		Conflict conflict{path, target, AssetVault::Version(source)};
		if (fs::is_regular_file(file) && !fs::equivalent(source, file))
		{
			conflict.target = folder + "/" + Utf8(fs::canonical(file).filename());
			conflict.existingVersion = AssetVault::Version(file);
		}
		pending.push_back(std::move(conflict));
	}
	catch (const std::exception& e)
	{
		error = e.what();
		LOG(LOG_TYPE::ERRO, "Cannot import %s: %s", path.c_str(), error.c_str());
	}
}

void LibraryImport::Resolve(Choice choice)
{
	LibraryImport::Conflict conflict = std::move(pending.front());
	pending.pop_front();
	if (choice == Choice::Skip)
		return;
	try
	{
		const std::filesystem::path source = FromUtf8(conflict.source);
		if (Ember::VaultPath(conflict.source) || AssetVault::Version(source) != conflict.incomingVersion)
		{
			throw std::runtime_error("The source changed. Drop the file again to review it.");
		}
		const std::filesystem::path target = Destination(conflict.target);
		if (choice == Choice::KeepBoth)
		{
			const std::string folder = Utf8(FromUtf8(conflict.target).parent_path());
			const std::string name = LibraryFiles::UniqueName(folder, Utf8(source.filename()), false, {});
			AddFile(source, folder + "/" + name);
			return;
		}
		const std::string data = GameFiles::Read(source);
		if (Radiance::IsSource(conflict.target))
			Radiance::Validate(data);
		else if (Ember::ImageFile(conflict.target))
			Ember::LoadPicture(source, 128);
		else if (Ember::ModelFile(conflict.target))
			CheckModel(conflict.source);
		if (conflict.existingVersion.empty() || AssetVault::Version(target) != conflict.existingVersion)
		{
			throw std::runtime_error("The destination changed. Drop the file again to review it.");
		}
		ProjectHistory::current->ReplaceAsset(conflict.target, data);
	}
	catch (const std::exception& e)
	{
		error = e.what();
		LOG(LOG_TYPE::ERRO, "Cannot import %s: %s", conflict.source.c_str(), error.c_str());
	}
}

void LibraryImport::DrawDialog()
{
	if (pending.empty() && error.empty())
		return;
	const char* title = error.empty() ? "Asset already exists###LibraryImport" : "Cannot import asset###LibraryImport";
	if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
		ImGui::OpenPopup(title);
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
	const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (!error.empty())
	{
		ImGui::TextUnformatted(error.c_str());
		if (ImGui::Button("OK") || escape)
		{
			error.clear();
			ImGui::CloseCurrentPopup();
		}
	}
	else
	{
		const LibraryImport::Conflict& conflict = pending.front();
		ImGui::Text("Importing %s", conflict.source.c_str());
		ImGui::Text("A Library entry already uses %s.", conflict.target.c_str());
		ImGui::TextUnformatted("Keep Both imports a numbered copy.");
		const bool replace = !conflict.existingVersion.empty() && GameTime::IsStopped() && !ScriptUI::Scene().Locked();
		if (replace)
			ImGui::TextUnformatted("Replace changes the existing file and keeps its ID.");
		else if (conflict.existingVersion.empty())
			ImGui::TextDisabled("This entry cannot be replaced.");
		else
			ImGui::TextDisabled("Stop Play and finish prefab editing to replace files.");
		if (pending.size() > 1)
			ImGui::TextDisabled("%zu conflicts remaining", pending.size());
		ImGui::Separator();
		const bool skip = ImGui::Button("Skip") || escape;
		ImGui::SameLine();
		const bool keep = ImGui::Button("Keep Both");
		ImGui::SameLine();
		ImGui::BeginDisabled(!replace);
		const bool overwrite = ImGui::Button("Replace");
		ImGui::EndDisabled();
		if (skip || keep || overwrite)
		{
			ImGui::CloseCurrentPopup();
			if (skip)
				Resolve(Choice::Skip);
			else if (keep)
				Resolve(Choice::KeepBoth);
			else
				Resolve(Choice::Replace);
		}
	}
	ImGui::PopTextWrapPos();
	ImGui::EndPopup();
}

bool LibraryImport::Pending() const
{
	return !pending.empty();
}

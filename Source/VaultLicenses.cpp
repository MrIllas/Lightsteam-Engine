#define NOMINMAX
#include "WindowVault.h"
#include "EditorTheme.h"
#include "GameConfig.h"
#include <algorithm>
#include <misc/cpp/imgui_stdlib.h>

using namespace Ember;
using namespace AssetVault;

void WindowVault::ProjectLicense(const std::string& path, const std::string& id)
{
	if (!library || !library->identify || catalog.Data().projectLicenses.empty())
		return;
	const std::map<std::string, std::vector<std::string>>& references = catalog.Data().projectLicenses;
	std::map<std::string, std::vector<std::string>>::const_iterator found = references.find(id.empty() ? library->identify(path) : id);
	if (found == references.end())
		return;
	if (found->second.empty() || !catalog.error.empty())
	{
		ImGui::TextColored(EditorTheme::Warning, "Original Vault asset unavailable");
		return;
	}
	LicenseButton(found->second);
}

void WindowVault::LicenseButton(const Paths& links)
{
	if (links.empty())
		return;
	auto open = [&](const std::string& link)
	{
		licenseText.Reset();
		licenseText.allowExternalContent = false;
		licenseText.copyOnHover = true;
		licensePath = link;
		try
		{
			if (!catalog.Data().licenses.contains(link))
				throw std::runtime_error("License unavailable in Vault.");
			licenseContent = GameFiles::Read(catalog.Path(link));
		}
		catch (const std::exception& e)
		{
			licenseContent = e.what();
		}
	};
	bool show = false;
	if (ImGui::Button("Open License"))
	{
		if (links.size() == 1)
		{
			open(links.front());
			show = true;
		}
		else
			ImGui::OpenPopup("##chooseLicense");
	}
	if (ImGui::BeginPopup("##chooseLicense"))
	{
		for (const std::string& link : links)
		{
			if (ImGui::MenuItem(link.c_str()))
			{
				open(link);
				show = true;
			}
		}
		ImGui::EndPopup();
	}
	for (const std::string& link : links)
	{
		if (!catalog.Data().licenses.contains(link))
		{
			ImGui::TextColored(EditorTheme::Warning, "Missing license");
			ImGui::SetItemTooltip("%s", link.c_str());
		}
	}
	if (show)
		ImGui::OpenPopup("License");
	ImVec2 room = ImGui::GetWindowViewport()->WorkSize;
	ImGui::SetNextWindowSize({std::min(room.x * .9f, 740.f), std::min(room.y * .9f, 620.f)}, ImGuiCond_Appearing);
	bool visible = true;
	if (!ImGui::BeginPopupModal("License", &visible, ImGuiWindowFlags_NoSavedSettings))
		return;
	ImGui::TextWrapped("%s", licensePath.c_str());
	if (ImGui::Button("Copy text"))
		ImGui::SetClipboardText(licenseContent.c_str());
	ImGui::SameLine();
	if (ImGui::Button("Close"))
		ImGui::CloseCurrentPopup();
	const std::map<std::string, std::vector<std::string>>& references = catalog.Data().references;
	if (references.contains(licensePath) && ImGui::CollapsingHeader("Referenced by"))
	{
		const std::vector<std::string>& owners = references.at(licensePath);
		if (ImGui::BeginChild("##owners", {0, std::min(100.f, owners.size() * ImGui::GetTextLineHeightWithSpacing())}))
		{
			for (const std::string& owner : owners)
			{
				if (ImGui::Selectable(owner.c_str()))
				{
					filter = {};
					anchor = owner;
					selected = {owner};
					revealSelection = true;
					dirty = true;
					if (revealVault)
						revealVault();
					ImGui::CloseCurrentPopup();
				}
			}
		}
		ImGui::EndChild();
	}
	if (ImGui::BeginChild("##licenseText", {0, 0}, ImGuiChildFlags_Borders))
	{
		if (show)
			ImGui::SetScrollY(0);
		licenseText.Begin();
		licenseText.Message(0, false, licenseContent, nullptr, Extension(licensePath) == ".txt" ? "license.txt" : "");
		licenseText.End(false);
	}
	ImGui::EndChild();
	ImGui::EndPopup();
}

void WindowVault::LicenseMenu()
{
	if (!ImGui::BeginMenu("License", !picker.valid()))
		return;
	auto choose = [&](const std::string& old)
	{
		oldLicense = old;
		licenseSelection.assign(selected.begin(), selected.end());
		pickingLicense = true;
		Choose(false);
	};
	if (ImGui::MenuItem("Link license..."))
		choose({});
	std::set<std::string> links;
	for (const std::string& owner : selected)
	{
		const std::vector<std::string>& paths = catalog.Data().files.at(owner).licenses;
		links.insert(paths.begin(), paths.end());
	}
	for (const char* action : {"Relink", "Unlink"})
	{
		if (!ImGui::BeginMenu(action, !links.empty()))
			continue;
		for (const std::string& path : links)
		{
			if (!ImGui::MenuItem(path.c_str()))
				continue;
			if (std::string_view(action) == "Relink")
				choose(path);
			else
			{
				licenseSelection.assign(selected.begin(), selected.end());
				oldLicense = path;
				dialog = "Unlink license";
			}
		}
		ImGui::EndMenu();
	}
	ImGui::EndMenu();
}

void WindowVault::LicenseDialogs()
{
	if (ImGui::BeginPopupModal("Unlink license", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Unlink %s from the selection?", oldLicense.c_str());
		ImGui::TextUnformatted("The last link moves the license to the Recycle Bin.");
		if (ImGui::Button("Unlink"))
		{
			try
			{
				catalog.ChangeLicense(licenseSelection, {}, oldLicense);
			}
			catch (const std::exception& e)
			{
				message = e.what();
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	if (!picker.valid() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		if (!suggestions.empty())
		{
			licenseAction = suggestions.begin()->first;
			if (catalog.Data().licenses.contains(licenseAction))
				ImGui::OpenPopup("Review license");
			else
				suggestions.erase(licenseAction);
		}
		else
		{
			for (const std::string& path : catalog.Data().orphans)
			{
				if (declined.contains(path))
					continue;
				licenseAction = path;
				ImGui::OpenPopup("Unused license");
				break;
			}
		}
	}
	ImGui::SetNextWindowSize({480, 340}, ImGuiCond_Appearing);
	if (ImGui::BeginPopupModal("Review license", nullptr, ImGuiWindowFlags_NoSavedSettings))
	{
		ImGui::TextWrapped("Choose assets covered by %s", licenseAction.c_str());
		if (ImGui::IsWindowAppearing())
			licenseSelection.clear();
		if (ImGui::BeginChild("##candidates", {0, -ImGui::GetFrameHeightWithSpacing()}))
		{
			for (std::string& owner : suggestions.at(licenseAction))
			{
				if (!catalog.Data().files.contains(owner))
					continue;
				bool link = std::ranges::contains(licenseSelection, owner);
				if (ImGui::Checkbox(owner.c_str(), &link))
				{
					if (link)
						licenseSelection.push_back(owner);
					else
						std::erase(licenseSelection, owner);
				}
			}
		}
		ImGui::EndChild();
		ImGui::BeginDisabled(licenseSelection.empty());
		bool link = ImGui::Button("Link selected");
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Skip") || link)
		{
			if (link)
			{
				try
				{
					catalog.ChangeLicense(licenseSelection, catalog.Path(licenseAction));
				}
				catch (const std::exception& e)
				{
					message = e.what();
				}
			}
			suggestions.erase(licenseAction);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("Unused license", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("The linked assets are missing from Vault.");
		ImGui::Text("Move %s to the Recycle Bin?", licenseAction.c_str());
		bool recycle = ImGui::Button("Move to Recycle Bin");
		ImGui::SameLine();
		if (ImGui::Button("Keep") || recycle)
		{
			declined.insert(licenseAction);
			if (recycle)
			{
				try
				{
					catalog.RecycleOrphan(licenseAction);
				}
				catch (const std::exception& e)
				{
					message = e.what();
				}
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

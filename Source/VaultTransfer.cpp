#define NOMINMAX
#include "WindowVault.h"
#include "GameConfig.h"
#include "ProjectCatalog.h"
#include <windows.h>
#include "ProjectHistory.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "WindowCodeEditor.h"
#include "ResourceMesh.h"
#include "LSUUID.h"
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <fstream>

using namespace Ember;
using namespace AssetVault;

namespace
{
	fs::path Destination(const std::string& path)
	{
		if (!path.starts_with("Assets/") || !FileSystemProperties::Instance()->CanUserWrite(path))
			throw std::runtime_error("Choose a writable project folder inside Assets.");
		return CheckedPath("Assets", path.substr(7));
	}

	bool Serialized(const std::string& name)
	{
		auto ext = Extension(name);
		return ext == ".material" || ext == ".mat" || ext == ".prefab" || ext == ".sc" ||
			ext == ".playlist" || ext == ".skybox" || ext == ".spriteatlas" || ext == ".uitheme" || ext == ".uianim";
	}

	Paths Ids(const std::string& path)
	{
		auto meta = Native(path + ".meta");
		if (!fs::is_regular_file(meta)) return {};
		auto data = Json::parse(GameFiles::Read(meta));
		Paths result;
		if (data.contains("UUID")) result.push_back(data.at("UUID"));
		if (data.contains("Model Meshes"))
		{
			for (auto& mesh : data.at("Model Meshes")) result.push_back(mesh.at("Uuid"));
		}
		return result;
	}

	void References(Json& data, const std::function<void(std::string&)>& visit)
	{
		if (data.is_string()) visit(data.get_ref<std::string&>());
		else if (data.is_structured())
		{
			for (auto& value : data) References(value, visit);
		}
	}

	std::map<std::string, Paths> ProjectNames()
	{
		std::map<std::string, Paths> names;
		for (auto& [id, resource] : ResourceProperties::Instance()->resources)
		{
			if (!resource || !resource->GetAssetsFile().starts_with("Assets/")) continue;
			auto path = resource->GetAssetsFile();
			names[LowerCase(Utf8(Native(path).filename()))].push_back(path);
		}
		return names;
	}

	// Prefer the folder recorded in the model. Fall back to the file beside it.
	fs::path TextureFile(const fs::path& folder, const fs::path& texture)
	{
		const auto relative = texture.lexically_normal();
		if (!texture.has_root_path() && !relative.empty() && *relative.begin() != "..")
		{
			auto file = CheckedPath(folder, Utf8(relative));
			if (fs::is_regular_file(file)) return file;
		}
		return folder / texture.filename();
	}

	struct Temporary
	{
		fs::path file;
		~Temporary()
		{
			std::error_code ec;
			if (!file.empty()) fs::remove(file, ec);
		}
	};

	std::string Remapped(const fs::path& source, const std::map<std::string, std::string>& ids)
	{
		if (!Serialized(Utf8(source)) || ids.empty()) return {};
		auto data = Json::parse(GameFiles::Read(source), nullptr, false);
		if (data.is_discarded()) return {};
		bool changed = false;
		References(data, [&](auto& value)
		{
			if (ids.contains(value))
			{
				value = ids.at(value);
				changed = true;
			}
		});
		return changed ? data.dump(4) : "";
	}
}

std::string WindowVault::Imported(const Asset& item) const
{
	if (!library || !item.metadata.contains("imports")) return {};
	for (auto& [id, version] : item.metadata.at("imports").items())
	{
		auto path = library->resolve(id);
		if (!path.empty() && path.starts_with("Assets/")) return path;
	}
	return {};
}

std::string WindowVault::ImportForEmber(const Asset& item, const std::string& target)
{
	std::map<std::string, std::string> ids;
	for (const auto& relative : item.metadata.value("dependencies", Paths{}))
	{
		auto found = catalog.Data().files.find(relative);
		if (found == catalog.Data().files.end()) throw EditorIssue("A recorded Vault dependency is missing.");
		auto existing = Imported(found->second);
		if (existing.empty() || !FileSystemProperties::Instance()->CanAIRead(existing))
			throw EditorIssue("Import the dependencies from vault_search first.");
		auto old = found->second.metadata.value("ids", Paths{});
		auto current = Ids(existing);
		for (size_t i = 0; i < std::min(old.size(), current.size()); ++i) ids[old[i]] = current[i];
	}
	auto source = catalog.Path(item.path);
	auto remapped = Remapped(source, ids);
	Temporary staged;
	if (!remapped.empty())
	{
		staged.file = fs::temp_directory_path() / Native(LS_UUID::Generate() + Extension(target));
		GameFiles::Write(staged.file, remapped);
		source = staged.file;
	}
	auto id = library->transfer(source, target);
	try { catalog.Edit({item.path}, [&](auto&, Json& data) { data["imports"][id] = item.version; }); }
	catch (const std::exception& e) { message = e.what(); }
	return id;
}

void WindowVault::ImportInto(const std::string& target)
{
	const auto* payload = ImGui::GetDragDropPayload();
	if (payload && payload->IsDataType("VaultAssets")) StartImport(dragged, target);
	else StartImport(Paths(selected.begin(), selected.end()), target);
}

void WindowVault::StartImport(const Paths& files, const std::string& target, const std::string& base, const std::string& filename)
{
	try
	{
		transfer = {};
		if (!library) throw std::runtime_error("Open a project before importing into Library.");
		transfer.target = target.starts_with("Assets") ? target : "Assets";
		for (auto& path : files)
		{
			auto& item = catalog.Data().files.at(path);
			for (auto& license : item.licenses)
			{
				if (!catalog.Data().licenses.contains(license)) transfer.warning += "Missing license for " + path + ": " + license + "\n";
			}
			if (!item.supported) ++transfer.unsupported;
			else
			{
				auto relative = filename.empty() ? item.name : filename;
				if (!base.empty()) relative = Utf8(Native(path).lexically_relative(Native(base).parent_path()));
				transfer.files.push_back({path, relative});
			}
		}
		Dependencies();
		PlanImport();
		dialog = "Import assets";
	}
	catch (const std::exception& e)
	{
		transfer = {};
		message = e.what();
	}
}

void WindowVault::AddFiles(const Paths& files)
{
	transfer = {};
	transfer.target = folders ? folder : "";
	transfer.toVault = true;
	for (auto& name : files)
	{
		auto source = Native(name);
		const bool project = !source.is_absolute();
		if (project && (!library || (!name.starts_with("Assets/") && name != "Assets")))
			throw std::runtime_error("Only writable project assets can be added from Library.");
		if (fs::is_symlink(source) || Projects::InAssetVault(fs::absolute(source)) || Ember::InVault(source))
			throw std::runtime_error("Choose regular source files outside Vault and Ember's conversation storage.");
		auto add = [&](const fs::path& path)
		{
			auto relative = Utf8(path.lexically_relative(source.parent_path()));
			if (project && Extension(relative) == ".meta") return;
			if (project && !FileSystemProperties::Instance()->CanUserRead(Utf8(path)))
				throw std::runtime_error("Choose readable Library assets.");
			CheckedPath(source.parent_path(), relative);
			transfer.files.push_back({Utf8(path), relative});
		};
		if (fs::is_directory(source))
		{
			CheckedPath(source.parent_path(), Utf8(source.filename()));
			for (fs::recursive_directory_iterator it(source), end; it != end; ++it)
			{
				auto& path = it->path();
				if (LowerCase(Utf8(path.filename())) == "ember's vault" || LowerCase(Utf8(path.filename())) == ".lightsteam" || (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
				{
					it.disable_recursion_pending();
					continue;
				}
				if (it->is_regular_file()) add(path);
			}
		}
		else if (fs::is_regular_file(source)) add(source);
	}
	if (transfer.files.empty()) throw std::runtime_error("No files to add.");
	Dependencies();
	DetectLicenses();
	PlanImport();
	dialog = "Import assets";
}

void WindowVault::Dependencies()
{
	auto& copies = transfer.files;
	std::map<std::string, size_t> known;
	NameIndex names;
	for (size_t i = 0; i < copies.size(); ++i) known[copies[i].source] = i;
	if (!transfer.toVault)
	{
		for (auto& [path, asset] : catalog.Data().files)
			names[LowerCase(asset.name)].push_back(path);
	}
	for (size_t i = 0; i < copies.size(); ++i)
	{
		const auto source = copies[i].source;
		std::set<std::string> dependencies;
		if (!transfer.toVault)
		{
			auto& meta = catalog.Data().files.at(source).metadata;
			copies[i].ids = meta.value("ids", Paths{});
			for (auto& path : meta.value("dependencies", Paths{})) dependencies.insert(path);
		}
		else if (!Native(source).is_absolute())
		{
			copies[i].ids = Ids(source);
			ProjectReferences(source, dependencies);
		}
		if (ModelFile(source)) ModelTextures(source, names, dependencies);
		for (auto& path : dependencies)
		{
			if (path == source || !CanCopyDependency(path, source)) continue;
			copies[i].dependencies.push_back(path);
			if (known.contains(path)) continue;
			known[path] = copies.size();
			auto relative = Native(path).lexically_relative(Native(source).parent_path());
			if (relative.empty() || *relative.begin() == "..") relative = Native(path).filename();
			Copy copy{path, Utf8(Native(copies[i].relative).parent_path() / relative)};
			copy.dependency = true;
			copies.push_back(std::move(copy));
		}
	}
	SortDependencies(known);
}

void WindowVault::ProjectReferences(const std::string& source, std::set<std::string>& dependencies) const
{
	if (!Serialized(source)) return;
	auto data = Json::parse(GameFiles::Read(Native(source)), nullptr, false);
	References(data, [&](auto& value)
	{
		auto path = library->resolve(value);
		auto& resources = ResourceProperties::Instance()->resources;
		auto found = resources.find(value);
		if (found != resources.end())
		{
			if (auto mesh = dynamic_cast<ResourceMesh*>(found->second)) path = library->resolve(mesh->modelUuid);
		}
		if (path.starts_with("Assets/") && path != source) dependencies.insert(path);
	});
}

// Find each texture of a model and a material with the same name, beside the model or by a unique file name.
void WindowVault::ModelTextures(const std::string& source, NameIndex& names, std::set<std::string>& dependencies)
{
	const auto model = transfer.toVault ? Native(source) : catalog.Path(source);
	const auto folder = model.parent_path();
	try
	{
		const auto textures = MeshPreview(model).textures;
		if (transfer.toVault && !model.is_absolute() && !textures.empty() && names.empty()) names = ProjectNames();
		for (auto& texture : textures)
		{
			const auto image = Native(texture).filename();
			auto material = image.stem();
			material += ".material";
			for (const auto& filename : {image, material})
			{
				if (!ValidFileName(Utf8(filename))) continue;
				const bool isImage = filename == image;
				const auto key = LowerCase(Utf8(filename));
				const auto& matches = names[key];
				const auto local = isImage ? TextureFile(folder, Native(texture)) : folder / filename;
				if (fs::is_regular_file(local))
					dependencies.insert(transfer.toVault ? Utf8(local) : Utf8(local.lexically_relative(catalog.root)));
				else if (matches.size() == 1) dependencies.insert(matches.front());
				else if (isImage || !matches.empty()) transfer.warning += "Missing or ambiguous: " + key + "\n";
			}
		}
	}
	catch (const std::exception& e) { transfer.warning += std::string(e.what()) + "\n"; }
}

bool WindowVault::CanCopyDependency(const std::string& path, const std::string& source)
{
	if (!transfer.toVault)
	{
		auto found = catalog.Data().files.find(path);
		if (found != catalog.Data().files.end() && found->second.supported) return true;
		transfer.warning += "Unavailable dependency: " + path + "\n";
		return false;
	}
	if (!Native(source).is_absolute())
	{
		if (!path.starts_with("Assets/") || !FileSystemProperties::Instance()->CanUserRead(path)) return false;
		CheckedPath("Assets", path.substr(7));
		return true;
	}
	if (!ValidFileName(Utf8(Native(path).filename()))) return false;
	const auto folder = Native(source).parent_path();
	CheckedPath(folder, Utf8(Native(path).lexically_relative(folder)));
	return true;
}

// Copy dependencies first. Cycles are reported rather than recursively expanding forever.
void WindowVault::SortDependencies(const std::map<std::string, size_t>& known)
{
	auto& copies = transfer.files;
	std::vector<Copy> ordered;
	std::set<std::string> visiting, done;
	auto visit = [&](auto& self, const Copy& copy) -> void
	{
		if (done.contains(copy.source)) return;
		if (!visiting.insert(copy.source).second)
		{
			transfer.warning += "Circular reference: " + copy.source + "\n";
			return;
		}
		for (auto& dependency : copy.dependencies) self(self, copies.at(known.at(dependency)));
		visiting.erase(copy.source);
		done.insert(copy.source);
		ordered.push_back(copy);
	};
	for (auto& copy : copies) visit(visit, copy);
	copies = std::move(ordered);
}

void WindowVault::DetectLicenses()
{
	std::map<fs::path, Paths> candidates;
	std::set<std::string> companions;
	for (auto& copy : transfer.files)
	{
		if (LicenseName(copy.source)) continue;
		auto source = Native(copy.source);
		auto directory = source.parent_path();
		auto relative = Native(copy.relative).parent_path();
		for (;;)
		{
			if (!candidates.contains(directory))
			{
				auto& paths = candidates[directory];
				std::error_code ec;
				for (fs::directory_iterator it(directory, ec), end; it != end && !ec; it.increment(ec))
				{
					auto file = Utf8(it->path());
					if (!LicenseName(file) || !it->is_regular_file(ec) || (GetFileAttributesW(it->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
					if (!source.is_absolute() && !FileSystemProperties::Instance()->CanUserRead(file)) continue;
					paths.push_back(file);
				}
			}
			auto& paths = candidates.at(directory);
			for (auto& path : paths)
			{
				auto license = Native(path);
				auto target = Native(transfer.target) / relative / license.filename();
				bool confident = MatchesLicense(source, license, paths.size() == 1);
				transfer.licenses.push_back({copy.source, path, Version(license), Utf8(target), confident});
				companions.insert(path);
			}
			if (!paths.empty() || relative.empty()) break;
			relative = relative.parent_path();
			directory = directory.parent_path();
		}
	}
	std::erase_if(transfer.files, [&](auto& copy) { return companions.contains(copy.source); });
}

void WindowVault::LicenseChoices()
{
	if (transfer.licenses.empty()) return;
	ImGui::SeparatorText("License links");
	ImGui::TextWrapped("Check the matches before adding. Unchecked licenses will not be linked.");
	for (auto& choice : transfer.licenses)
	{
		ImGui::PushID(&choice);
		ImGui::Checkbox("##link", &choice.link);
		ImGui::SameLine();
		ImGui::TextWrapped("%s  /  %s", Utf8(Native(choice.asset).filename()).c_str(), Utf8(Native(choice.source).filename()).c_str());
		ImGui::SetItemTooltip("%s\n%s", choice.asset.c_str(), choice.source.c_str());
		ImGui::PopID();
	}
}

void WindowVault::PlanImport()
{
	std::set<std::string> planned;
	for (auto& copy : transfer.files)
	{
		auto source = transfer.toVault ? Native(copy.source) : catalog.Path(copy.source);
		auto path = Native(transfer.target) / Native(copy.relative);
		copy.destination = Utf8(path);
		auto dest = transfer.toVault ? catalog.Path(copy.destination) : Destination(copy.destination);
		copy.observed = Version(source);
		bool exists = fs::exists(dest);
		copy.existing = fs::is_regular_file(dest) ? Version(dest) : "";
		copy.conflict = exists || !planned.insert(LowerCase(copy.destination)).second ||
			(!transfer.toVault && fs::exists(Native(copy.destination + ".meta")));
		copy.identical = exists && SameFileContents(source, dest);
		copy.choice = copy.identical ? 3 : 0;
	}
}

void WindowVault::ImportFiles()
{
	if (!transfer.toVault && ScriptUI::Scene().Playing()) throw std::runtime_error("Stop Play before importing.");
	std::map<std::string, std::string> targets, ids;
	Paths changed;
	std::map<std::string, Json> metadata;
	for (auto& copy : transfer.files)
	{
		if (!copy.include || (copy.conflict && copy.choice == 0)) continue;
		auto source = transfer.toVault ? Native(copy.source) : catalog.Path(copy.source);
		if (Version(source) != copy.observed) throw std::runtime_error("Source changed. Review the selection again.");
		auto target = copy.destination;
		auto destination = [&](const std::string& path) { return transfer.toVault ? catalog.Path(path) : Destination(path); };
		auto dest = destination(target);
		if (copy.conflict && copy.choice == 1)
		{
			auto name = Native(target);
			for (int n = 2; fs::exists(dest) || (!transfer.toVault && fs::exists(Native(target + ".meta"))); ++n)
			{
				target = Utf8(name.parent_path() / name.stem()) + " (" + std::to_string(n) + ")" + Utf8(name.extension());
				dest = destination(target);
			}
		}
		bool replace = copy.conflict && copy.choice == 2;
		bool reuse = copy.conflict && copy.choice == 3;
		if (reuse && !SameFileContents(source, dest)) throw std::runtime_error("Existing asset no longer matches.");
		if (replace && (copy.existing.empty() || Version(dest) != copy.existing))
			throw std::runtime_error("Destination changed. Review the conflict again.");
		if (replace && (!fs::is_regular_file(dest) || (!transfer.toVault && ModelFile(target))))
			throw std::runtime_error("Cannot replace this entry safely. Choose Rename.");
		fs::create_directories(dest.parent_path());
		if (transfer.toVault)
		{
			if (replace) GameFiles::Replace(dest, GameFiles::Read(source));
			else if (!reuse) fs::copy_file(source, dest);
			Json data = {{"ids", copy.ids}, {"dependencies", Json::array()}};
			for (auto& dependency : copy.dependencies)
			{
				if (targets.contains(dependency)) data["dependencies"].push_back(targets.at(dependency));
			}
			metadata[target] = std::move(data);
			changed.push_back(target);
		}
		else
		{
			auto remapped = Remapped(source, ids);
			Temporary staged;
			if (!remapped.empty())
			{
				staged.file = fs::temp_directory_path() / Native(LS_UUID::Generate() + Extension(target));
				GameFiles::Write(staged.file, remapped);
				source = staged.file;
			}
			std::string id;
			if (replace || reuse)
			{
				id = library->identify(target);
				if (id.empty()) throw std::runtime_error("Refresh Library before replacing this asset.");
				if (replace)
				{
					auto& history = *ProjectHistory::current;
					history.Review(target);
					history.Protect(target);
					if (ImageFile(target)) LoadPicture(source, 128);
					auto original = GameFiles::Read(dest);
					try
					{
						GameFiles::Replace(dest, GameFiles::Read(source));
						history.Refresh();
					}
					catch (...)
					{
						GameFiles::Replace(dest, original);
						history.Refresh();
						throw;
					}
				}
			}
			else id = library->transfer(source, target);
			auto imported = Ids(target);
			for (size_t j = 0; j < std::min(copy.ids.size(), imported.size()); ++j) ids[copy.ids[j]] = imported[j];
			metadata[copy.source]["imports"][id] = copy.observed;
			changed.push_back(copy.source);
		}
		targets[copy.source] = target;
	}
	if (!changed.empty())
	{
		catalog.Edit(changed, [&](auto& file, Json& data)
		{
			if (transfer.toVault)
			{
				if (!metadata.at(file).at("ids").empty() || !data.contains("ids")) data.update(metadata.at(file));
			}
			else data.merge_patch(metadata.at(file));
		});
		if (!transfer.toVault) ProjectHistory::current->Imported();
		else
		{
			std::map<std::string, Paths> owners;
			for (auto& choice : transfer.licenses)
			{
				if (choice.link && targets.contains(choice.asset)) owners[choice.source].push_back(targets.at(choice.asset));
			}
			for (auto& choice : transfer.licenses)
			{
				if (!owners.contains(choice.source)) continue;
				auto file = Native(choice.source);
				if (Version(file) != choice.version) throw std::runtime_error("License changed. Review the association again.");
				catalog.ChangeLicense(owners.at(choice.source), file, {}, choice.destination);
				owners.erase(choice.source);
			}
		}
	}
	message.clear();
}

void WindowVault::ImportDialog()
{
	ImGui::SetNextWindowSize({580, 420}, ImGuiCond_Appearing);
	if (!ImGui::BeginPopupModal("Import assets", nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
	ImGui::TextWrapped("%s / %s", transfer.toVault ? "Vault" : "Project", transfer.target.c_str());
	if (!transfer.toVault)
	{
		ImGui::SameLine();
		if (ImGui::Button("Browse...")) Choose(true, true);
	}
	size_t included = 0;
	for (auto& copy : transfer.files)
	{
		if (copy.include && (!copy.conflict || copy.choice != 0)) ++included;
	}
	ImGui::Text("%zu selected   %zu unsupported (skipped)", included, transfer.unsupported);
	ImGui::Checkbox("Apply conflict choice to all", &transfer.applyAll);
	if (ImGui::BeginChild("##copies", {0, -ImGui::GetFrameHeightWithSpacing() * 2}, ImGuiChildFlags_Borders))
	{
		LicenseChoices();
		if (!transfer.warning.empty()) ImGui::TextWrapped("%s", transfer.warning.c_str());
		for (auto& copy : transfer.files)
		{
			ImGui::PushID(&copy);
			ImGui::Checkbox("##include", &copy.include);
			ImGui::SameLine();
			ImGui::Text("%s%s", copy.dependency ? "Dependency   " : "", copy.relative.c_str());
			ImGui::SetItemTooltip("%s", copy.source.c_str());
			if (copy.conflict)
			{
				const bool canReplace = transfer.toVault || !ModelFile(copy.source);
				const char* choices[] = {"Skip", "Rename", "Replace", "Reuse identical"};
				if (ImGui::BeginCombo("Already exists", choices[copy.choice]))
				{
					for (int i = 0; i < 4; ++i)
					{
						if ((i == 3 && !copy.identical) || (i == 2 && !canReplace)) continue;
						if (ImGui::Selectable(choices[i], copy.choice == i))
						{
							copy.choice = i;
							if (transfer.applyAll)
							{
								for (auto& other : transfer.files)
								{
									if (!other.conflict || (i == 3 && !other.identical) ||
										(i == 2 && !transfer.toVault && ModelFile(other.source))) continue;
									other.choice = i;
								}
							}
						}
					}
					ImGui::EndCombo();
				}
			}
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	ImGui::BeginDisabled(!included || picker.valid());
	if (ImGui::Button(transfer.toVault ? "Add to Vault" : "Import"))
	{
		try { ImportFiles(); }
		catch (const std::exception& e) { message = std::string("Transfer stopped. Earlier copies may remain. ") + e.what(); }
		transfer = {};
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel"))
	{
		transfer = {};
		ImGui::CloseCurrentPopup();
	}
	if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
	ImGui::EndPopup();
}

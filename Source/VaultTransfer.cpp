#define NOMINMAX
#include "WindowVault.h"
#include "VaultMetadata.h"
#include "ShaderManager.h"
#include "ScenePreviews.h"
#include "GameConfig.h"
#include "ProjectCatalog.h"
#ifdef _WIN32
#include <windows.h>
#endif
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
		if (ext.empty()) return false;
		return ext == ".material" || ext == ".mat" || ext == ".prefab" || ext == ".sc" ||
			ext == ".playlist" || ext == ".skybox" || ext == ".lighting" || ext == ".renderprofile" ||
			ext == ".rendertexture" || ext == ".spriteatlas" || ext == ".uitheme" || ext == ".uianim" ||
			ModuleResources::GetResourceType(ext.substr(1)) == RESOURCE_TYPE::ANIMATION_DATA;
	}

	template<class Document>
	void References(Document& data, const std::function<void(std::string&)>& visit)
	{
		if (data.is_string()) visit(data.template get_ref<std::string&>());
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

	void MapIds(IdMap& ids, const Paths& old, const Paths& current, const std::string& path)
	{
		if (old.empty()) return;
		if (old.size() != current.size())
			throw std::runtime_error("Resource or mesh count changed during import: " + path);
		for (size_t i = 0; i < old.size(); ++i)
		{
			if (old[i].empty() || current[i].empty()) throw std::runtime_error("Missing asset ID: " + path);
			auto [it, inserted] = ids.emplace(old[i], current[i]);
			if (!inserted && it->second != current[i]) throw std::runtime_error("Conflicting asset ID: " + path);
		}
	}

	std::string Remapped(const fs::path& source, const IdMap& ids, const std::string& owner = {})
	{
		auto name = Utf8(source);
		if (!Serialized(name)) return {};
		auto data = nlohmann::ordered_json::parse(GameFiles::Read(source), nullptr, false);
		if (data.is_discarded()) return {};
		bool changed = false;
		References(data, [&](auto& value)
		{
			auto found = ids.find(value);
			if (found == ids.end() || value == found->second) return;
			value = found->second;
			changed = true;
		});
		const auto ext = Extension(name);
		if ((ext == ".material" || ext == ".mat") && !owner.empty() && data.is_object() && data.value("UUID", "") != owner)
		{
			data["UUID"] = owner;
			changed = true;
		}
		return changed ? data.dump(4) : "";
	}

	std::string ImportNew(Ember::Vault& library, const fs::path& source, const std::string& target, const Json& settings, const IdMap& ids)
	{
		const auto meta = NewMetadata(target, settings, ids);
		const auto remapped = Remapped(source, ids, meta.empty() ? "" : meta.value("UUID", ""));
		if (remapped.empty()) return library.transfer(source, target, meta);
		Temporary staged;
		staged.file = fs::temp_directory_path() / Native(LS_UUID::Generate() + Extension(target));
		GameFiles::Write(staged.file, remapped);
		return library.transfer(staged.file, target, meta);
	}

	void ReplaceImported(const fs::path& source, const std::string& target, const std::string& id, const Json& settings, const IdMap& ids)
	{
		const auto dest = Destination(target);
		auto& history = *ProjectHistory::current;
		history.Review(target);
		history.Protect(target);
		if (ImageFile(target)) LoadPicture(source, 128);
		const auto before = ProjectSettings(target, ReadSidecar(dest));
		const auto original = GameFiles::Read(dest);
		const auto remapped = Remapped(source, ids, id);
		try
		{
			GameFiles::Replace(dest, remapped.empty() ? GameFiles::Read(source) : remapped);
			ReplaceSettings(id, settings);
			if (settings.contains("textureSettings")) history.Imported();
			else history.Refresh();
		}
		catch (...)
		{
			GameFiles::Replace(dest, original);
			ReplaceSettings(id, before);
			history.Refresh();
			throw;
		}
	}

	bool SameAsset(const fs::path& source, const fs::path& dest, const IdMap& ids, const Paths& existing)
	{
		auto remapped = Remapped(source, ids, existing.empty() ? "" : existing.front());
		if (remapped.empty()) return SameFileContents(source, dest);
		return Json::parse(remapped) == Json::parse(GameFiles::Read(dest), nullptr, false);
	}

	Json MappedSettings(const Json& settings, const IdMap& ids)
	{
		auto result = settings;
		if (result.contains("modelMaterials"))
		{
			References(result.at("modelMaterials"), [&](auto& value)
			{
				if (ids.contains(value)) value = ids.at(value);
			});
		}
		return result;
	}

	Json Record(const Catalog& catalog, const std::string& path)
	{
		auto found = catalog.Data().files.find(path);
		if (found == catalog.Data().files.end()) return Json::object();
		return found->second.metadata;
	}

	std::string SidecarVersion(const fs::path& asset)
	{
		auto file = asset;
		file += ".meta";
		return fs::is_regular_file(file) ? Version(file) : "";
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
		MapIds(ids, found->second.metadata.value("ids", Paths{}), ResourceIds(ReadSidecar(Native(existing))), existing);
	}
	const auto source = catalog.Path(item.path);
	if (Version(source) != item.version) throw EditorIssue("Refresh Vault before importing the changed asset.");
	auto id = ImportNew(*library, source, target, VaultSettings(item.path, item.metadata), ids);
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
			if (Extension(relative) == ".meta")
			{
				auto asset = path;
				asset.replace_extension();
				if (project || (fs::is_regular_file(asset) && !ReadSidecar(asset).empty())) return;
			}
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
	std::map<std::string, std::string> external;
	for (size_t i = 0; i < copies.size(); ++i)
	{
		known[copies[i].source] = i;
		auto source = Native(copies[i].source);
		if (transfer.toVault && source.is_absolute())
		{
			for (const auto& id : ResourceIds(ReadSidecar(source))) external[id] = copies[i].source;
		}
	}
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
			copies[i].settings = VaultSettings(source, meta);
			for (auto& path : meta.value("dependencies", Paths{}))
			{
				if (!CanCopyDependency(path, source)) throw std::runtime_error("Missing or unsupported Vault dependency: " + path);
				dependencies.insert(path);
			}
		}
		else
		{
			const auto file = Native(source);
			copies[i].sidecarVersion = SidecarVersion(file);
			auto meta = ReadSidecar(file);
			copies[i].ids = ResourceIds(meta);
			copies[i].settings = ProjectSettings(source, meta);
			if (!file.is_absolute()) ProjectReferences(source, dependencies);
			else if (Serialized(source) && !external.empty())
			{
				auto data = Json::parse(GameFiles::Read(file), nullptr, false);
				References(data, [&](auto& value)
				{
					if (external.contains(value)) dependencies.insert(external.at(value));
				});
			}
			auto& settings = copies[i].settings;
			if (settings.contains("modelMaterials"))
			{
				References(settings.at("modelMaterials"), [&](auto& value)
				{
					if (file.is_absolute())
					{
						if (external.contains(value)) dependencies.insert(external.at(value));
						return;
					}
					auto asset = library->resolve(value);
					if (asset.starts_with("Assets/")) dependencies.insert(asset);
				});
			}
		}
		const auto ext = Extension(source);
		if (ModelFile(source) && ext != ".gltf" && ext != ".glb") ModelTextures(source, names, dependencies);
		for (auto& path : dependencies)
		{
			if (path == source) continue;
			if (!known.contains(path) && !CanCopyDependency(path, source)) continue;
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
	const auto ext = Extension(source);
	if (ext == ".shader" || ext == ".lss")
	{
		if (auto* shader = ShaderManager::Find(library->identify(source)))
		{
			for (const auto& [path, content] : shader->Includes())
			{
				if (path.starts_with("Assets/")) dependencies.insert(path);
			}
		}
	}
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
	IdMap ids;
	for (auto& copy : transfer.files)
	{
		auto source = transfer.toVault ? Native(copy.source) : catalog.Path(copy.source);
		auto path = Native(transfer.target) / Native(copy.relative);
		copy.destination = Utf8(path);
		auto dest = transfer.toVault ? catalog.Path(copy.destination) : Destination(copy.destination);
		copy.observed = Version(source);
		copy.existing = fs::is_regular_file(dest) ? Version(dest) : "";
		if (!transfer.toVault) copy.sidecarVersion = SidecarVersion(dest);
		const bool unique = planned.insert(LowerCase(copy.destination)).second;
		copy.conflict = !unique || fs::exists(dest) || (!transfer.toVault && !copy.sidecarVersion.empty());
		copy.choice = 0;
		copy.identical = false;
		copy.differentSettings = false;
		if (!copy.conflict) continue;
		if (!copy.existing.empty() && unique)
		{
			const auto data = transfer.toVault ? Record(catalog, copy.destination) : ReadSidecar(dest);
			const auto current = transfer.toVault ? VaultSettings(copy.destination, data) : ProjectSettings(copy.destination, data);
			const auto existing = transfer.toVault ? data.value("ids", Paths{}) : ResourceIds(data);
			copy.differentSettings = !copy.settings.empty() && MappedSettings(copy.settings, ids) != current;
			copy.identical = !copy.differentSettings && SameAsset(source, dest, ids, existing);
			if (copy.identical && !existing.empty()) MapIds(ids, copy.ids, existing, copy.destination);
		}
		if (copy.identical) copy.choice = 3;
		else if (copy.dependency) copy.choice = 1;
	}
}

void WindowVault::StartSettingsImport(const std::string& source)
{
	transfer = {};
	transfer.settingsOnly = true;
	transfer.target = "Assets";
	try
	{
		std::set<std::string> seen;
		Paths pending{source};
		while (!pending.empty())
		{
			auto path = pending.back();
			pending.pop_back();
			if (!seen.insert(path).second) continue;
			const auto& item = catalog.Data().files.at(path);
			for (auto& dependency : item.metadata.value("dependencies", Paths{})) pending.push_back(dependency);
			if (!item.metadata.contains("imports")) continue;
			auto settings = VaultSettings(path, item.metadata);
			if (!settings.contains("textureSettings") && !settings.contains("audioSettings")) continue;
			for (const auto& [id, version] : item.metadata.at("imports").items())
			{
				auto target = library->resolve(id);
				if (!target.starts_with("Assets/") || Extension(target) != Extension(path)) continue;
				auto file = Destination(target);
				if (!fs::is_regular_file(file) || ProjectSettings(target, ReadSidecar(file)) == settings) continue;
				if (!SameFileContents(catalog.Path(path), file))
				{
					transfer.warning += "Skipped changed file: " + target + "\n";
					continue;
				}
				auto& copy = transfer.files.emplace_back();
				copy.source = path;
				copy.relative = copy.destination = target;
				copy.ids = {id};
				copy.observed = item.version;
				copy.existing = Version(file);
				copy.sidecarVersion = SidecarVersion(file);
				copy.settings = settings;
			}
		}
		if (transfer.files.empty())
		{
			message = transfer.warning.empty() ? "No matching assets need updated import settings." : transfer.warning;
			transfer = {};
			return;
		}
		dialog = "Import assets";
	}
	catch (const std::exception& e)
	{
		transfer = {};
		message = e.what();
	}
}

void WindowVault::RestoreSettings()
{
	auto& history = *ProjectHistory::current;
	std::map<std::string, Json> originals;
	for (const auto& copy : transfer.files)
	{
		if (!copy.include) continue;
		auto dest = Destination(copy.destination);
		auto source = catalog.Path(copy.source);
		if (Version(source) != copy.observed || Version(dest) != copy.existing || SidecarVersion(dest) != copy.sidecarVersion ||
			library->identify(copy.destination) != copy.ids.front() || !SameFileContents(source, dest) ||
			VaultSettings(copy.source, catalog.Data().files.at(copy.source).metadata) != copy.settings)
			throw std::runtime_error("Asset changed. Review the settings again.");
		history.Review(copy.destination);
		originals.emplace(copy.ids.front(), ProjectSettings(copy.destination, ReadSidecar(dest)));
	}
	try
	{
		for (const auto& copy : transfer.files)
		{
			if (copy.include) ReplaceSettings(copy.ids.front(), copy.settings);
		}
		history.Imported();
	}
	catch (...)
	{
		for (const auto& [id, settings] : originals) ReplaceSettings(id, settings);
		history.Refresh();
		throw;
	}
	message.clear();
}

void WindowVault::ImportFiles()
{
	if (!transfer.toVault && ScriptUI::Scene().Playing()) throw std::runtime_error("Stop Play before importing.");
	if (transfer.settingsOnly)
	{
		RestoreSettings();
		return;
	}
	// Validate the full selection before writing any file. Dependencies are ordered before their owners.
	std::set<std::string> selectedFiles;
	for (const auto& copy : transfer.files)
	{
		if (!copy.include || (copy.conflict && copy.choice == 0)) continue;
		for (const auto& dependency : copy.dependencies)
		{
			if (!selectedFiles.contains(dependency)) throw std::runtime_error("Include the required dependency: " + dependency);
		}
		selectedFiles.insert(copy.source);
	}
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
		if (replace && (copy.existing.empty() || Version(dest) != copy.existing))
			throw std::runtime_error("Destination changed. Review the conflict again.");
		if (replace && (!fs::is_regular_file(dest) || (!transfer.toVault && ModelFile(target))))
			throw std::runtime_error("Cannot replace this entry safely. Choose Rename.");
		if ((transfer.toVault && SidecarVersion(source) != copy.sidecarVersion) ||
			(!transfer.toVault && (replace || reuse) && SidecarVersion(dest) != copy.sidecarVersion))
			throw std::runtime_error("Asset settings changed. Review the selection again.");
		if (!transfer.toVault && VaultSettings(copy.source, catalog.Data().files.at(copy.source).metadata) != copy.settings)
			throw std::runtime_error("Vault settings changed. Review the selection again.");
		fs::create_directories(dest.parent_path());
		if (transfer.toVault)
		{
			auto data = Record(catalog, target);
			auto existing = data.value("ids", Paths{});
			auto settings = MappedSettings(copy.settings, ids);
			if (reuse && (!SameAsset(source, dest, ids, existing) ||
				(!settings.empty() && VaultSettings(target, data) != settings)))
				throw std::runtime_error("Existing Vault asset no longer matches.");
			auto canonical = copy.ids;
			if ((replace || reuse) && !existing.empty())
			{
				MapIds(ids, copy.ids, existing, target);
				canonical = existing;
			}
			if (!reuse)
			{
				const auto remapped = Remapped(source, ids, canonical.empty() ? "" : canonical.front());
				if (replace) GameFiles::Replace(dest, remapped.empty() ? GameFiles::Read(source) : remapped);
				else if (!remapped.empty())
				{
					Temporary staged;
					staged.file = fs::temp_directory_path() / Native(LS_UUID::Generate() + Extension(target));
					GameFiles::Write(staged.file, remapped);
					fs::copy_file(staged.file, dest);
				}
				else fs::copy_file(source, dest);
			}
			if (!reuse || existing.empty())
			{
				Json entry = {{"ids", copy.ids.empty() ? Paths{} : canonical}, {"dependencies", Json::array()}};
				SaveSettings(entry, settings);
				for (const auto& dependency : copy.dependencies) entry["dependencies"].push_back(targets.at(dependency));
				metadata[target] = std::move(entry);
				changed.push_back(target);
			}
		}
		else
		{
			std::string id;
			if (replace || reuse)
			{
				id = library->identify(target);
				if (id.empty()) throw std::runtime_error("Refresh Library before replacing this asset.");
				if (reuse)
				{
					const auto data = ReadSidecar(dest);
					if (!SameAsset(source, dest, ids, ResourceIds(data)) ||
						(!copy.settings.empty() && MappedSettings(copy.settings, ids) != ProjectSettings(target, data)))
						throw std::runtime_error("Existing asset no longer matches.");
				}
				else ReplaceImported(source, target, id, copy.settings, ids);
			}
			else id = ImportNew(*library, source, target, copy.settings, ids);
			MapIds(ids, copy.ids, ResourceIds(ReadSidecar(dest)), target);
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
				const auto& entry = metadata.at(file);
				// Replacing the source bytes from Explorer carries no new project settings.
				if (entry.at("ids").empty() && data.contains("ids") && !data.at("ids").empty()) return;
				if (VaultSettings(file, data) != VaultSettings(file, entry) && data.contains("imports"))
				{
					for (auto& version : data.at("imports")) version = "";
				}
				SaveSettings(data, entry);
				data.update(entry);
			}
			else data.merge_patch(metadata.at(file));
		});
		if (scenePreviews)
		{
			for (const auto& [source, target] : targets)
			{
				if (Extension(target) != ".sc") continue;
				if (!transfer.toVault)
				{
					scenePreviews->Project(target, true);
					continue;
				}
				try
				{
					scenePreviews->Vault(catalog.root, target, Version(catalog.Path(target)));
				}
				catch (const std::exception&)
				{
					// The copy succeeded. A rescan can retry the preview if the file moved.
				}
			}
		}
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
	if (transfer.settingsOnly)
	{
		ImGui::TextWrapped("Restore the selected textures and audio clips to their Vault import settings. This replaces local settings and keeps the source files and asset IDs.");
	}
	else if (!transfer.toVault)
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
	if (!transfer.settingsOnly) ImGui::Checkbox("Apply conflict choice to all", &transfer.applyAll);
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
				if (copy.differentSettings) ImGui::TextDisabled("Different import settings");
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
	const char* action = transfer.toVault ? "Add to Vault" : "Import";
	if (transfer.settingsOnly) action = "Restore settings";
	if (ImGui::Button(action))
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

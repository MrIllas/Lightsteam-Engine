#define NOMINMAX
#include "WindowVault.h"
#include "VaultMetadata.h"
#include "VaultPlayback.h"
#include "ShaderManager.h"
#include "ScenePreviews.h"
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
#include "Tools/AssimpUtilities.h"
#include <assimp/scene.h>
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
			for (Document& value : data) References(value, visit);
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

	void ModelReferences(Json& settings, const std::function<void(std::string&)>& visit)
	{
		if (settings.contains("modelMaterials")) References(settings.at("modelMaterials"), visit);
		if (settings.contains("clipEdits")) ClipReferences(settings.at("clipEdits"), visit);
	}

	Json MappedSettings(const Json& settings, const IdMap& ids)
	{
		Json result = settings;
		ModelReferences(result, [&](std::string& value)
		{
			const IdMap::const_iterator mapped = ids.find(value);
			if (mapped != ids.end()) value = mapped->second;
		});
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

	std::string ExtractionName(const Asset& item, const VaultModel& model, const Extraction& extraction)
	{
		const auto stem = Utf8(Native(item.name).stem());
		if (extraction.mode == ExtractMode::Skeleton) return stem + ".skeleton";
		if (extraction.mode == ExtractMode::Model) return stem + ".glb";
		const bool animation = extraction.mode == ExtractMode::Clip;
		auto label = extraction.clip;
		if (!animation)
		{
			label = "Selection";
			if (extraction.parts.size() == 1) label = model.model.parts.at(extraction.parts.front()).name;
		}
		for (char& ch : label)
		{
			if (static_cast<unsigned char>(ch) < 32 || std::string_view("\\/:*?\"<>|").contains(ch)) ch = '_';
		}
		return stem + (label.empty() ? "" : "_" + label) + (animation ? ".lsanim" : ".glb");
	}

	bool IsGltf(const std::string& path)
	{
		const auto ext = Extension(path);
		return ext == ".gltf" || ext == ".glb";
	}

	fs::path SelectionRoot(const fs::path& file, const std::string& relative)
	{
		// A folder selection can contain Models/scene.gltf and Textures/map.png.
		// A single selected file may only discover dependencies beneath its own folder.
		auto root = file.parent_path();
		auto folder = Native(relative).parent_path();
		while (folder.has_parent_path() && !folder.has_root_path())
		{
			root = root.parent_path();
			folder = folder.parent_path();
		}
		return root;
	}

	bool ConvertTexture(const std::string& path)
	{
		const auto ext = Extension(path);
		return ext == ".psd" || (ImageFile(path) && ModuleResources::GetResourceType(ext.substr(1)) == RESOURCE_TYPE::UNKNOWN);
	}
}

std::string WindowVault::Imported(const Asset& item) const
{
	if (!library || !item.metadata.contains("imports")) return {};
	std::string previous;
	for (auto& [id, version] : item.metadata.at("imports").items())
	{
		if (item.metadata.contains("extractions") && item.metadata.at("extractions").contains(id))
		{
			if (item.category != "Animations" || item.clips.size() != 1) continue;
			const auto& extraction = item.metadata.at("extractions").at(id);
			if (!extraction.contains("clip") || extraction.at("clip") != item.clips.front()) continue;
		}
		auto path = library->resolve(id);
		if (!path.starts_with("Assets/")) continue;
		if (item.category != "Animations" || version == item.version) return path;
		if (previous.empty()) previous = path;
	}
	return previous;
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

void WindowVault::StartImport(const Paths& files, const std::string& target, const std::string& filename)
{
	try
	{
		transfer = {};
		if (!library) throw std::runtime_error("Open a project before importing into Library.");
		transfer.target = target.starts_with("Assets") ? target : "Assets";
		std::map<std::string, std::vector<Extraction>> selections;
		for (const auto& key : files)
		{
			auto path = key;
			Extraction options;
			if (filename.empty()) options = ImportOptions(path);
			else path = SourcePath(key);
			auto& item = catalog.Data().files.at(path);
			// Reimport the previously registered resource, regardless of the current preview mode.
			if (!filename.empty() && ModelFile(path) && Extension(filename) == ".lsanim")
			{
				options.mode = ExtractMode::Clip;
				options.clip = ClipName(key);
				if (options.clip.empty() && item.clips.size() == 1) options.clip = item.clips.front();
			}
			else if (!filename.empty() && Extension(filename) != Extension(path))
				throw std::runtime_error("The Library resource type changed. Import it as a new asset.");
			for (auto& license : item.licenses)
			{
				if (!catalog.Data().licenses.contains(license)) transfer.warning += "Missing license for " + path + ": " + license + "\n";
			}
			if (options.mode != ExtractMode::Complete) selections[path].push_back(std::move(options));
			else if (!item.supported) ++transfer.unsupported;
			else transfer.files.push_back({path, filename.empty() ? item.name : filename});
		}
		for (auto& [path, options] : selections)
		{
			const auto& item = catalog.Data().files.at(path);
			const auto source = catalog.Path(path);
			if (Version(source) != item.version) throw std::runtime_error("Refresh Vault before extracting a changed asset.");
			auto preview = options.front().preview;
			if (!preview) preview = std::make_shared<VaultModel>(LoadModel(catalog.root, path));
			if (!preview->error.empty()) throw std::runtime_error(preview->error);
			std::map<std::string, std::string> inputs;
			for (const auto& input : preview->inputs)
			{
				const auto file = catalog.Path(input);
				inputs[Utf8(file)] = Version(file);
			}
			std::set<std::string> clips;
			auto extract = [&](Extraction option)
			{
				if (option.mode == ExtractMode::Clip && !clips.insert(option.clip).second) return;
				Copy copy{path, filename.empty() ? ExtractionName(item, *preview, option) : filename};
				copy.observed = item.version;
				copy.inputs = inputs;
				if (option.mode == ExtractMode::Model || option.mode == ExtractMode::Objects)
				{
					for (const auto& [index, slots] : preview->textures)
					{
						for (const auto& [slot, texture] : slots)
						{
							if (!texture.error.empty())
							{
								transfer.warning += slot + ": " + texture.error + "\n";
								continue;
							}
							if (texture.path.empty()) continue;
							auto image = catalog.Path(texture.path);
							copy.inputs[Utf8(image)] = Version(image);
						}
					}
				}
				copy.generated = Extract(*preview, option);
				option.preview.reset();
				copy.extraction = std::move(option);
				transfer.files.push_back(std::move(copy));
			};
			for (auto& option : options)
			{
				if (option.mode == ExtractMode::AllClips)
				{
					const auto& takes = preview->model.rig.clips;
					if (takes.empty()) throw std::runtime_error("No animation clips in " + item.name);
					for (const auto& take : takes) extract({ExtractMode::Clip, take.name});
				}
				else extract(std::move(option));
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
		if (copies[i].extraction.mode != ExtractMode::Complete) continue;
		known[copies[i].source] = i;
		auto source = Native(copies[i].source);
		if (transfer.toVault && source.is_absolute())
		{
			for (const auto& id : ResourceIds(ReadSidecar(source))) external[id] = copies[i].source;
		}
	}
	for (size_t i = 0; i < copies.size(); ++i)
	{
		if (copies[i].extraction.mode != ExtractMode::Complete) continue;
		const auto source = copies[i].source;
		std::set<std::string> dependencies;
		if (IsGltf(source))
		{
			const auto file = transfer.toVault ? Native(source) : catalog.Path(source);
			copies[i].observed = Version(file);
			const auto root = transfer.toVault ? SelectionRoot(file, copies[i].relative) : catalog.root;
			try
			{
				copies[i].generated = GltfInputs(root, file, copies[i].inputs, !transfer.toVault);
			}
			catch (const std::exception& e)
			{
				if (!transfer.toVault) throw;
				copies[i].inputs.clear();
				transfer.warning += "Adding original " + source + " without unresolved references. " + e.what() + "\n";
			}
			if (transfer.toVault)
			{
				for (const auto& [path, version] : copies[i].inputs)
				{
					if (!known.contains(path) && !CanCopyDependency(path, source))
						throw std::runtime_error("Unavailable glTF dependency: " + path);
					dependencies.insert(path);
				}
			}
		}
		if (!transfer.toVault)
		{
			if (ConvertTexture(source))
			{
				const auto image = catalog.Path(source);
				copies[i].observed = Version(image);
				copies[i].generated = LoadPicture(image, 16384).Png();
				copies[i].relative += ".png";
			}
			auto& meta = catalog.Data().files.at(source).metadata;
			copies[i].ids = meta.value("ids", Paths{});
			copies[i].settings = VaultSettings(source, meta);
			for (auto& path : meta.value("dependencies", Paths{}))
			{
				if (copies[i].inputs.contains(Utf8(catalog.Path(path)))) continue;
				if (!CanCopyDependency(path, source)) throw std::runtime_error("Missing or unsupported Vault dependency: " + path);
				dependencies.insert(path);
			}
		}
		else
		{
			const fs::path file = Native(source);
			copies[i].sidecarVersion = SidecarVersion(file);
			const Json meta = ReadSidecar(file);
			copies[i].ids = ResourceIds(meta);
			copies[i].settings = ProjectSettings(source, meta);
			if (!file.is_absolute()) ProjectReferences(source, dependencies);
			else if (Serialized(source) && !external.empty())
			{
				Json data = Json::parse(GameFiles::Read(file), nullptr, false);
				References(data, [&](std::string& value)
				{
					if (external.contains(value)) dependencies.insert(external.at(value));
				});
			}
			ModelReferences(copies[i].settings, [&](std::string& value)
			{
				if (file.is_absolute())
				{
					if (external.contains(value)) dependencies.insert(external.at(value));
					return;
				}
				const std::string asset = library->resolve(value);
				if (asset.starts_with("Assets/")) dependencies.insert(asset);
			});
		}
		if (ModelFile(source) && !IsGltf(source)) ModelTextures(source, names, dependencies);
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

// Match the preview's pack-local lookup. A project may also reference an existing Library resource by name.
void WindowVault::ModelTextures(const std::string& source, NameIndex& names, std::set<std::string>& dependencies)
{
	const auto model = transfer.toVault ? Native(source) : catalog.Path(source);
	const auto root = !transfer.toVault ? catalog.root : model.is_absolute() ? model.parent_path() : Path("Assets");
	const auto folder = model.parent_path().lexically_relative(root);
	try
	{
		// Read material references without flattening the scene or requiring any triangles.
		const auto modelName = Utf8(model.filename());
		auto scene = AssimpUtilities::Import(modelName, [&](const std::string& request) -> Path
		{
			const auto relative = Native(request).lexically_normal();
			if (relative == model.filename()) return model;
			if (!transfer.toVault || Extension(modelName) != ".obj" || Extension(request) != ".mtl") return {};
			auto material = CheckedPath(model.parent_path(), Utf8(relative));
			if (!fs::is_regular_file(material) || !CanCopyDependency(Utf8(material), source)) return {};
			dependencies.insert(Utf8(material));
			return material;
		});
		std::set<std::string> textures;
		for (unsigned i = 0; i < scene->mNumMaterials; ++i)
		{
			for (int type = aiTextureType_DIFFUSE; type <= aiTextureType_UNKNOWN; ++type)
			{
				aiString name;
				if (scene->mMaterials[i]->GetTexture(aiTextureType(type), 0, &name) != AI_SUCCESS) continue;
				if (name.length && name.C_Str()[0] != '*' && !scene->GetEmbeddedTexture(name.C_Str()))
					textures.insert(name.C_Str());
			}
		}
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
				const auto local = ResolveTexture(root, folder, isImage ? texture : Utf8(filename));
				if (transfer.toVault)
				{
					const auto& matches = names[key];
					if (!local.empty()) dependencies.insert(Utf8(root / Native(local)));
					else if (matches.size() == 1) dependencies.insert(matches.front());
					else if (isImage || !matches.empty()) transfer.warning += "Missing or ambiguous: " + key + "\n";
					continue;
				}
				if (!local.empty() && catalog.Data().files.contains(local))
				{
					dependencies.insert(local);
					continue;
				}
				if (!local.empty())
				{
					// Windows may have matched a differently cased path. Keep the catalog spelling.
					if (names.empty())
					{
						for (const auto& [path, asset] : catalog.Data().files) names[LowerCase(path)].push_back(path);
					}
					auto found = names.find(LowerCase(local));
					if (found != names.end() && found->second.size() == 1)
					{
						dependencies.insert(found->second.front());
						continue;
					}
				}
				if (isImage) transfer.warning += "Missing or ambiguous: " + key + "\n";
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
		if (found != catalog.Data().files.end() && (found->second.supported || (ModelFile(source) && ConvertTexture(path)))) return true;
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
	std::vector<Copy*> ordered;
	std::set<std::string> visiting, done;
	auto visit = [&](auto& self, Copy& copy) -> void
	{
		if (copy.extraction.mode != ExtractMode::Complete)
		{
			ordered.push_back(&copy);
			return;
		}
		if (done.contains(copy.source)) return;
		if (!visiting.insert(copy.source).second)
		{
			transfer.warning += "Circular reference: " + copy.source + "\n";
			return;
		}
		for (auto& dependency : copy.dependencies) self(self, copies.at(known.at(dependency)));
		visiting.erase(copy.source);
		done.insert(copy.source);
		ordered.push_back(&copy);
	};
	for (auto& copy : copies) visit(visit, copy);
	std::vector<Copy> sorted;
	sorted.reserve(ordered.size());
	for (auto* copy : ordered) sorted.push_back(std::move(*copy));
	copies = std::move(sorted);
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
		const auto version = Version(source);
		if (!copy.observed.empty() && version != copy.observed)
			throw std::runtime_error("Source changed. Review the selection again.");
		copy.observed = version;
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
			copy.identical = !copy.differentSettings && (copy.generated.empty() ? SameAsset(source, dest, ids, existing) :
				fs::file_size(dest) == copy.generated.size() && GameFiles::Read(dest) == copy.generated);
			if (copy.identical && !existing.empty()) MapIds(ids, copy.ids, existing, copy.destination);
		}
		if (copy.identical) copy.choice = 3;
		else if (copy.dependency || (!unique && copy.extraction.mode != ExtractMode::Complete)) copy.choice = 1;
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
	auto destination = [&](const std::string& path) { return transfer.toVault ? catalog.Path(path) : Destination(path); };
	std::map<std::string, std::string> targets, ids;
	std::set<std::string> reserved;
	std::map<const Copy*, std::string> planned;
	for (const Copy& copy : transfer.files)
	{
		if (!copy.include || (copy.conflict && (copy.choice == 0 || copy.choice == 1))) continue;
		if (!reserved.insert(LowerCase(copy.destination)).second)
			throw std::runtime_error("Choose Rename for duplicate destinations.");
	}
	for (const Copy& copy : transfer.files)
	{
		if (!copy.include || (copy.conflict && copy.choice == 0)) continue;
		Path source = transfer.toVault ? Native(copy.source) : catalog.Path(copy.source);
		if (Version(source) != copy.observed) throw std::runtime_error("Source changed. Review the selection again.");
		for (const std::pair<const std::string, std::string>& dependency : copy.inputs)
		{
			const Path root = transfer.toVault ? SelectionRoot(source, copy.relative) : catalog.root;
			const Path input = CheckedPath(root, Utf8(Native(dependency.first).lexically_relative(root)));
			if (Version(input) != dependency.second) throw std::runtime_error("A model dependency changed. Review the selection again.");
		}
		std::string target = copy.destination;
		if (copy.conflict && copy.choice == 1)
		{
			const Path name = Native(target);
			for (int n = 2; reserved.contains(LowerCase(target)) || fs::exists(destination(target)) ||
				(!transfer.toVault && fs::exists(Native(target + ".meta"))); ++n)
			{
				target = Utf8(name.parent_path() / name.stem()) + " (" + std::to_string(n) + ")" + Utf8(name.extension());
			}
			reserved.insert(LowerCase(target));
		}
		for (const std::string& dependency : copy.dependencies)
		{
			if (!targets.contains(dependency)) throw std::runtime_error("Include the required dependency: " + dependency);
			if (transfer.toVault && copy.inputs.contains(dependency))
			{
				const Path relative = Native(dependency).lexically_relative(source.parent_path());
				if ((Native(target).parent_path() / relative).lexically_normal() != Native(targets.at(dependency)))
					throw std::runtime_error("Choose a folder where the original glTF dependency names are available.");
			}
			if (!transfer.toVault && ConvertTexture(dependency) &&
				Native(targets.at(dependency)).filename() != Native(dependency + ".png").filename())
				throw std::runtime_error("Keep the converted image filename so the model can find its texture.");
		}
		planned[&copy] = target;
		if (copy.extraction.mode == ExtractMode::Complete) targets[copy.source] = target;
	}
	Paths changed;
	std::map<std::string, Json> metadata;
	for (Copy& copy : transfer.files)
	{
		if (!copy.include || (copy.conflict && copy.choice == 0)) continue;
		Path source = transfer.toVault ? Native(copy.source) : catalog.Path(copy.source);
		if (Version(source) != copy.observed) throw std::runtime_error("Source changed. Review the selection again.");
		const std::string& target = planned.at(&copy);
		const Path dest = destination(target);
		bool replace = copy.conflict && copy.choice == 2;
		bool reuse = copy.conflict && copy.choice == 3;
		if (replace && (copy.existing.empty() || Version(dest) != copy.existing))
			throw std::runtime_error("Destination changed. Review the conflict again.");
		if (replace && (!fs::is_regular_file(dest) || (!transfer.toVault && ModelFile(target))))
			throw std::runtime_error("Cannot replace this entry safely. Choose Rename.");
		if ((transfer.toVault && SidecarVersion(source) != copy.sidecarVersion) ||
			(!transfer.toVault && (replace || reuse) && SidecarVersion(dest) != copy.sidecarVersion))
			throw std::runtime_error("Asset settings changed. Review the selection again.");
		if (!transfer.toVault && copy.extraction.mode == ExtractMode::Complete &&
			VaultSettings(copy.source, catalog.Data().files.at(copy.source).metadata) != copy.settings)
			throw std::runtime_error("Vault settings changed. Review the selection again.");
		fs::create_directories(dest.parent_path());
		if (transfer.toVault)
		{
			const Json data = Record(catalog, target);
			const Paths existing = data.value("ids", Paths{});
			const Json settings = MappedSettings(copy.settings, ids);
			if (reuse && (!SameAsset(source, dest, ids, existing) ||
				(!settings.empty() && VaultSettings(target, data) != settings)))
				throw std::runtime_error("Existing Vault asset no longer matches.");
			Paths canonical = copy.ids;
			if ((replace || reuse) && !existing.empty())
			{
				MapIds(ids, copy.ids, existing, target);
				canonical = existing;
			}
			if (!reuse)
			{
				const std::string remapped = Remapped(source, ids, canonical.empty() ? "" : canonical.front());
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
				AssetVault::SaveSettings(entry, settings);
				for (const std::string& dependency : copy.dependencies) entry["dependencies"].push_back(targets.at(dependency));
				metadata[target] = std::move(entry);
				changed.push_back(target);
			}
		}
		else
		{
			Temporary staged;
			if (!copy.generated.empty())
			{
				staged.file = fs::temp_directory_path() / Native(LS_UUID::Generate() + Extension(target));
				GameFiles::Write(staged.file, copy.generated);
				source = staged.file;
			}
			std::string id;
			if (replace || reuse)
			{
				id = library->identify(target);
				if (id.empty()) throw std::runtime_error("Refresh Library before replacing this asset.");
				if (reuse)
				{
					const Json data = ReadSidecar(dest);
					if (!SameAsset(source, dest, ids, ResourceIds(data)) ||
						(!copy.settings.empty() && MappedSettings(copy.settings, ids) != ProjectSettings(target, data)))
						throw std::runtime_error("Existing asset no longer matches.");
				}
				else ReplaceImported(source, target, id, copy.settings, ids);
			}
			else id = ImportNew(*library, source, target, copy.settings, ids);
			MapIds(ids, copy.ids, ResourceIds(ReadSidecar(dest)), target);
			if (!metadata.contains(copy.source)) changed.push_back(copy.source);
			metadata[copy.source]["imports"][id] = copy.observed;
			if (copy.extraction.mode != ExtractMode::Complete)
			{
				Json& record = metadata[copy.source]["extractions"][id];
				record = {{"file", target}, {"parts", copy.extraction.parts}};
				if (copy.extraction.mode == ExtractMode::Clip)
				{
					record["clip"] = copy.extraction.clip;
					metadata[copy.source]["clips"][copy.extraction.clip]["imports"][id] = copy.observed;
				}
			}
		}
	}
	if (!changed.empty())
	{
		catalog.Edit(changed, [&](const std::string& file, Json& data)
		{
			if (transfer.toVault)
			{
				const Json& entry = metadata.at(file);
				// Replacing the source bytes from Explorer carries no new project settings.
				if (entry.at("ids").empty() && data.contains("ids") && !data.at("ids").empty()) return;
				if (VaultSettings(file, data) != VaultSettings(file, entry) && data.contains("imports"))
				{
					for (Json& version : data.at("imports")) version = "";
				}
				AssetVault::SaveSettings(data, entry);
				data.update(entry);
			}
			else data.merge_patch(metadata.at(file));
		});
		if (scenePreviews)
		{
			for (const std::pair<const std::string, std::string>& entry : targets)
			{
				const std::string& target = entry.second;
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
			for (const Association& choice : transfer.licenses)
			{
				if (choice.link && targets.contains(choice.asset)) owners[choice.source].push_back(targets.at(choice.asset));
			}
			for (const Association& choice : transfer.licenses)
			{
				if (!owners.contains(choice.source)) continue;
				const Path file = Native(choice.source);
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
				const bool canReplace = transfer.toVault || !ModelFile(copy.destination);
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
										(i == 2 && !transfer.toVault && ModelFile(other.destination))) continue;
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

#include "UIStyle.h"
#include "Tools/NlohmannUtilities.h"
#include "AudioTypes.h"
#include "GameBuilder.h"
#include "AnimationEdit.h"
#include "BackgroundJobManager.h"
#include "Primitives.h"
#include "EmberActions.h"
#include "EmberPaths.h"
#include "Authoring.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleEvolveEmber.h"
#include "ProjectCatalog.h"
#include "GameArchive.h"
#include "SceneFormat.h"
#include "Prefabs.h"
#include "Resource.h"
#include "ResourceAnimation.h"
#include "Component.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "Pipelines/Polyx/PolyxSettings.h"
#include "LSUUID.h"
#include "MeshRenderer.h"
#include "MeshImporter.h"
#include "Material.h"
#include "CameraAsset.h"
#include "Radiance.h"
#include "BlockCompression.h"
#include "ShaderManager.h"
#include "TextureLease.h"
#include <algorithm>
#include <map>
#include <set>
#include <SDL3/SDL.h>
#include <stdexcept>

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;
using Type = RESOURCE_TYPE;

namespace
{
	constexpr const char* settingsFile = "BuildSettings.json";

	void CheckBuild(const std::stop_token& stop)
	{
		if (stop.stop_requested())
			throw BackgroundJobCancelled();
	}

	void CopyBuildFolder(const fs::path& source, const fs::path& target, const std::stop_token& stop)
	{
		CheckBuild(stop);
		fs::create_directory(target);
		for (const std::filesystem::directory_entry& entry : fs::directory_iterator(source))
		{
			CheckBuild(stop);
			const std::filesystem::path destination = target / entry.path().filename();
			if (entry.is_directory())
				CopyBuildFolder(entry.path(), destination, stop);
			else
				fs::copy_file(entry.path(), destination);
		}
	}

	std::string PathText(const fs::path& path)
	{
		const std::u8string bytes = path.generic_u8string();
		return {bytes.begin(), bytes.end()};
	}

	fs::path ProjectFile(const fs::path& path, const fs::path& folder)
	{
		std::filesystem::path file = fs::weakly_canonical(path);
		std::filesystem::path relative = file.lexically_relative(fs::canonical(folder));
		if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(file))
		{
			throw std::runtime_error("Missing or invalid " + PathText(folder) + " file: " + PathText(path));
		}
		return file;
	}

	fs::path AssetFile(const std::string& path)
	{
		const ProjectFolder* root = FileSystemProperties::Instance()->RootOf(path);
		if (!root)
		{
			throw std::runtime_error("Missing or invalid project asset file: " + path);
		}
		return ProjectFile(Projects::FromUtf8(path), Projects::FromUtf8(root->path));
	}

	void CollectPlayFolders(const ProjectFolder& folder, GameBuilder::PlayAccess& folders)
	{
		if (!folder.CanAIRead() || !folder.CanUserRead() || Ember::VaultPath(folder.path))
			return;
		folders.insert(folder.path);
		for (const ProjectFolder* child : folder.children)
		{
			CollectPlayFolders(*child, folders);
		}
	}

	bool IsLink(const fs::path& path)
	{
		return (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
	}

	bool IsGameResource(Type type)
	{
		return type != Type::UNKNOWN && type != Type::SCENE && type != Type::SCRIPT && !IsEditorDocument(type);
	}

	void CheckOutput(const fs::path& output, const fs::path& folder)
	{
		const std::filesystem::path relative = output.lexically_relative(fs::weakly_canonical(fs::absolute(folder)));
		if (!relative.empty() && *relative.begin() != "..")
		{
			throw std::runtime_error("Choose an output folder outside the Library roots and Project.");
		}
	}

	struct Asset
	{
		Type type;
		std::string source, project, name, version, model;
		bool linear = false;
		Json sprites = Json::object();
		Json audio = Json::object();
		bool nearest = false, mipmaps = false, compressed = false;
		Json sampling;
		Json clips = Json::object();
	};

	// A metadata file cannot redirect a staged resource to an arbitrary project file.
	bool IsImportedFile(const fs::path& path, const std::string& id, Type type)
	{
		const std::filesystem::path folder = path.parent_path();
		if (folder.parent_path() != PROJECT_ROOT || IsLink(PROJECT_ROOT) || IsLink(folder) || IsLink(path))
			return false;
		if (type == Type::MODEL)
			return folder == PROJECT_MODELS && path.extension() == ".mdl";
		if (type == Type::MESH)
			return folder == PROJECT_MESHES && path.filename() == id + ".mh";
		if (type == Type::TEXTURE)
			return folder == PROJECT_TEXTURES && path.filename() == id + ".dds";
		if (folder != PROJECT_MATERIALS || path.stem() != id)
			return false;
		const std::string extension = PathText(path.extension());
		return !extension.empty() && ModuleResources::GetResourceType(extension.substr(1)) == type;
	}

	class Exporter
	{
		GameArchive archive;
		const GraphicsPipeline pipeline;
		const std::stop_token stop;
		std::map<std::string, Asset> assets;
		std::map<std::string, std::string> modelMaterials;
		std::map<std::string, std::string> materialSources;
		bool indexedMaterials = false;
		std::map<std::string, CompiledShader> shaders, builtinShaders;
		std::set<std::string> fullScreenMaterials, particleMaterials;
		Json database = Json::object();
		Json imageRequirements = Json::object();
		const Authoring::Project* scripting = nullptr;
		const GameBuilder::PlayAccess* playFolders = nullptr;
		Shader::IncludeAccess canRead;
		std::set<std::string> packingPrefabs, packingStyles;
		std::set<std::string> soundVariables;
		std::map<std::string, std::set<std::string>> styleVariables;

		Prefabs::Reader prefabSource = [this](const std::string& id) -> Json
		{
			CheckBuild(stop);
			std::map<std::string, Asset>::iterator it = assets.find(id);
			if (it == assets.end() || it->second.type != Type::PREFAB)
			{
				throw std::runtime_error("Missing prefab " + id);
			}
			std::string& path = it->second.source;
			return Json::parse(GameFiles::Read(SourceFile(path))).at("GameObjects");
		};

		fs::path SourceFile(const std::string& path) const
		{
			if (!playFolders)
				return AssetFile(path);
			const std::filesystem::path file = Projects::FromUtf8(path);
			if (!canRead(path) || IsLink(file))
				throw std::runtime_error("Unavailable play resource.");
			return ProjectFile(file, file.parent_path());
		}

		void RegisterAsset(const std::string& id, const Asset& asset)
		{
			CheckBuild(stop);
			if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos || !assets.emplace(id, asset).second)
			{
				throw std::runtime_error("Invalid or duplicate resource UUID: " + id + " in " + asset.source);
			}
		}

		void IndexAssets(const fs::path& folder)
		{
			CheckBuild(stop);
			if (playFolders && IsLink(folder))
				return;
			if (!fs::exists(folder))
				return;
			for (fs::recursive_directory_iterator entry(folder); entry != fs::recursive_directory_iterator(); ++entry)
			{
				CheckBuild(stop);
				std::filesystem::path path = entry->path();
				if (playFolders && entry->is_directory())
				{
					if (!playFolders->contains(PathText(path)) || IsLink(path))
						entry.disable_recursion_pending();
					continue;
				}
				if (path.extension() != ".meta" || !entry->is_regular_file())
					continue;
				std::filesystem::path source = path;
				source.replace_extension();
				if (!fs::is_regular_file(source))
					continue;
				Type sourceType = Type::UNKNOWN;
				if (playFolders)
				{
					const std::string extension = PathText(source.extension());
					if (extension.empty() || IsLink(path) || IsLink(source))
						continue;
					sourceType = ModuleResources::GetResourceType(extension.substr(1));
					if (!IsGameResource(sourceType))
						continue;
				}
				try
				{
					nlohmann::ordered_json meta = Json::parse(GameFiles::Read(path));
					RESOURCE_TYPE type = meta.at("Type").get<Type>();
					if (!IsGameResource(type) || (playFolders && sourceType != type))
						continue;
					std::string id = meta.at("UUID").get<std::string>();
					RegisterAsset(id,
						{type, PathText(source), meta.at("Project Filepath"), meta.value("Name", ""), meta.value("Version", ""), "",
							meta.value("Linear", false), meta.value("Sprites", Json::object()), meta.value("Audio", Json::object()),
							meta.value("Nearest", false), meta.value("Mipmaps", false), meta.value("Compressed", false),
							meta.value("Sampling", Json()), meta.value("Clip Edits", Json::object())});
					if (type == Type::MODEL)
					{
						if (playFolders && meta.contains("Imported Materials"))
						{
							for (const Json& slot : meta.at("Imported Materials"))
							{
								if (slot.is_object() && slot.value("SourceModel", "") == id && slot.contains("UUID"))
									modelMaterials.emplace(slot.at("UUID").get<std::string>(), id);
							}
						}
						for (nlohmann::ordered_json& mesh : meta.at("Model Meshes"))
						{
							RegisterAsset(mesh.at("Uuid"), {Type::MESH, PathText(source), mesh.at("Project Path"), "", "", id});
						}
					}
				}
				catch (const std::exception& e)
				{
					CheckBuild(stop);
					throw std::runtime_error(PathText(path) + ": " + e.what());
				}
			}
		}

		// The sandbox compiles the pending scripts. Their nested field values can
		// already reference assets even when the editor has no matching schema.
		void IncludePlayBindings(const Json& value)
		{
			CheckBuild(stop);
			if (value.is_string())
			{
				const std::string& id = value.get_ref<const std::string&>();
				if (assets.contains(id))
					Include(id, Type::UNKNOWN);
			}
			else if (value.is_structured())
			{
				for (const nlohmann::ordered_json& child : value)
					IncludePlayBindings(child);
			}
		}

		void ValidateScripts(const Json& objects)
		{
			if (!scripting)
				return;
			const Authoring::Result result = scripting->Validate(objects, [&](std::string id, Type expected)
			{
				Include(id, expected);
			});
			if (!result.ok)
				throw std::runtime_error(result.Message());
		}

		void IncludeEvents(const Json& events)
		{
			for (const Json& event : events)
			{
				Include(event.value("audio", ""), Type::AUDIO_CLIP);
				Include(event.value("prefab", ""), Type::PREFAB);
			}
		}

		void PrepareObjects(Json& objects, bool importedModel = false)
		{
			for (nlohmann::ordered_json& node : objects)
			{
				CheckBuild(stop);
				if (node.contains("Lighting"))
					Include(node.at("Lighting"), Type::LIGHTING);
				if (node.contains("PostProcessing"))
					Include(node.at("PostProcessing"), Type::RENDER_PROFILE);
				if (node.contains("Prefab"))
					Include(node.at("Prefab").at("Asset"), Type::PREFAB);
				for (nlohmann::ordered_json& c : node.at("Components"))
				{
					if (c.contains("UI"))
					{
						const nlohmann::ordered_json& fields = c.at("UI");
						for (const char* key : {"soundClick", "soundHover", "soundSelect", "soundChange", "soundSubmit"})
							Include(fields.value(key, ""), Type::AUDIO_CLIP);
						if (c.at("Type") == UI_TEXT && fields.value("richText", true))
						{
							std::string content = fields.value("content", "");
							for (size_t pos = 0; (pos = content.find("<sprite=", pos)) != content.npos;)
							{
								pos += 8;
								size_t end = content.find('>', pos);
								if (end == content.npos)
									break;
								Include(content.substr(pos, end - pos), Type::TEXTURE);
								pos = end + 1;
							}
						}
						for (const char* k : {"style", "font", "fallback", "texture", "atlas", "animation", "material", "prefab", "target"})
						{
							std::string id = fields.value(k, "");
							if (id.empty() || (std::string_view(k) == "target" && c.at("Type") != UI_CANVAS))
								continue;
							Include(id, Type::UNKNOWN);
						}
					}
					switch (c.at("Type").get<int>())
					{
						case SCRIPT:
							if (playFolders)
							{
								for (const nlohmann::ordered_json& entry : c.at("Entries"))
								{
									for (const nlohmann::ordered_json& field : entry.at("fields"))
										IncludePlayBindings(field.at("value"));
								}
							}
							break;
						case ANIMATOR:
							// The imported model owns this animator and retains its self-reference.
							if (!importedModel)
								Include(c.at("Animator").value("model", ""), Type::MODEL);
							Include(c.at("Animator").value("controller", ""), Type::ANIMATION_DATA);
							if (c.at("Animator").contains("sources"))
							{
								for (const nlohmann::ordered_json& source : c.at("Animator").at("sources"))
									Include(source.value("model", ""), Type::MODEL);
							}
							for (const Json& clip : c.at("Animator").value("clips", Json::array()))
								Include(clip, Type::ANIMATION_DATA);
							IncludeEvents(c.at("Animator").at("events"));
							break;
						case DIRECTOR:
							Include(c.at("Timeline").value("sequence", ""), Type::ANIMATION_DATA);
							for (const nlohmann::ordered_json& track : c.at("Timeline").at("tracks"))
							{
								Include(track.value("audio", ""), Type::AUDIO_CLIP);
								Include(track.value("prefab", ""), Type::PREFAB);
							}
							break;
						case PARTICLE_EMITTER:
						{
							const std::string id = c.at("Burst").value("material", "");
							if (id.empty())
								break;
							Include(id, Type::MATERIAL);
							if (!particleMaterials.contains(id))
								throw std::runtime_error(
									"Choose a mesh material for the particle emitter on " + node.at("Name").get<std::string>());
							break;
						}
						case MESH_RENDERER:
						{
							if (pipeline != GraphicsPipeline::Polyx)
								PolyxMeshSettings::Strip(c);
							std::string id = c.value("Mesh Uuid", "");
							if (!playFolders && id.empty() && c.value("Active", false))
							{
								throw std::runtime_error("Missing mesh on " + node.at("Name").get<std::string>());
							}
							if (!id.empty())
							{
								Include(id, Type::MESH);
								std::string model = c.value("Model Uuid", "");
								if (!model.empty() && assets.at(id).model != model)
								{
									throw std::runtime_error("Invalid model for mesh " + id);
								}
							}
							if (c.contains("lods"))
							{
								for (const nlohmann::ordered_json& level : c.at("lods"))
								{
									const std::string mesh = level.at("mesh").get<std::string>();
									if (mesh.empty())
										throw std::runtime_error("Missing LOD mesh on " + node.at("Name").get<std::string>());
									Include(mesh, Type::MESH);
								}
							}
							Include(c.value("Material Uuid", ""), Type::MATERIAL);
							if (c.contains("Lightmap"))
								Include(c.at("Lightmap").at("atlas"), Type::TEXTURE);
							if (c.contains("MaterialOverrides"))
							{
								for (const nlohmann::ordered_json& saved : c.at("MaterialOverrides"))
								{
									ShaderValue value = ShaderValues::Read(saved);
									TextureReference* texture = std::get_if<TextureReference>(&value);
									if (texture && !TextureLease::IsBuiltin(texture->id))
										Include(texture->id, Type::TEXTURE);
								}
							}
							break;
						}
						case AUDIO_SOURCE:
							for (const nlohmann::ordered_json& entry : c.at("Entries"))
								Include(entry.value("clip", ""), Type::AUDIO_CLIP);
							break;
						case MUSIC_PLAYER:
							Include(c.at("Audio").value("clip", ""), Type::AUDIO_CLIP);
							Include(c.at("Audio").value("playlist", ""), Type::AUDIO_PLAYLIST);
							break;
						case CAMERA:
							if (c.contains("Camera"))
							{
								nlohmann::ordered_json& view = c.at("Camera");
								if (pipeline != GraphicsPipeline::Polyx)
									PolyxViewSettings::Strip(view);
								Include(view.value("skybox", ""), Type::SKYBOX);
								Include(view.value("targetTexture", ""), Type::RENDER_TEXTURE);
							}
							break;
						case REFLECTION_PROBE:
							Include(c.at("ReflectionProbe").value("texture", ""), Type::TEXTURE);
							break;
						case TESTING:
							Include(c.value("Texture Uuid", ""), Type::TEXTURE);
							break;
					}
				}
			}
		}

		// Includes what the material uses and rejects values that its shader cannot accept.
		std::string PackMaterial(const std::string& source, const std::string& id)
		{
			Material material;
			material.Load(Json::parse(source));
			if (playFolders)
				material.uuid = id;
			const std::string& shaderId = material.ShaderId();
			if (ShaderManager::IsPrivatePass(shaderId))
				throw std::runtime_error(material.Problem());
			const std::span<const ShaderManager::Builtin> builtins = ShaderManager::Builtins();
			std::span<const ShaderManager::Builtin>::iterator builtin = std::ranges::find_if(builtins, [&](const ShaderManager::Builtin& entry)
			{
				return shaderId == entry.name;
			});
			if (builtin == builtins.end())
				Include(shaderId, Type::SHADER);
			else if (!builtinShaders.contains(shaderId))
				builtinShaders.emplace(shaderId, ShaderCompiler::CompileForPlayer(builtin->Source(), builtin->name, pipeline));
			const CompiledShader& shader = builtin == builtins.end() ? shaders.at(shaderId) : builtinShaders.at(shaderId);
			if (!shader.program.generator.empty())
			{
				throw std::runtime_error("Material cannot use render texture generator " + shader.name);
			}
			if (shader.program.usesObject && !shader.features.Has(ShaderFeature::Decal))
				particleMaterials.insert(id);
			material.BindForExport(shader);
			const std::vector<Graphics::TextureField>& textures = shader.program.textures;
			const std::vector<Graphics::TextureField>::const_iterator sourceInput =
				std::ranges::find(textures, "source", &Graphics::TextureField::name);
			if (!shader.program.usesObject && sourceInput != textures.end())
				fullScreenMaterials.insert(id);
			for (const std::pair<const std::string, ShaderValue>& nameEntry : material.Values())
			{
				const std::string& name = nameEntry.first;
				const ShaderValue& value = nameEntry.second;
				std::vector<ShaderProperty>::const_iterator property = std::ranges::find(shader.properties, name, &ShaderProperty::name);
				if (property == shader.properties.end())
				{
					auto usesTexture = [&](const Graphics::Program& program)
					{
						return std::ranges::find(program.textures, name, &Graphics::TextureField::name) != program.textures.end();
					};
					if (!usesTexture(shader.program) &&
						!std::ranges::any_of(shader.passes, [&](const std::pair<const ShaderPass, Graphics::Program>& pass)
					{
						return usesTexture(pass.second);
					}))
						continue;
					if (!std::holds_alternative<TextureReference>(value))
						throw std::runtime_error("Material texture type mismatch for " + name);
				}
				else if (!ShaderValues::Accepts(property->type, value))
					throw std::runtime_error("Material property type mismatch for " + name);
				const TextureReference* texture = std::get_if<TextureReference>(&value);
				if (texture && !TextureLease::IsBuiltin(texture->id))
					Include(texture->id, Type::TEXTURE);
			}
			return material.Save().dump();
		}

		void IncludeEffect(const std::string& id)
		{
			if (id.empty())
				return;
			Include(id, Type::MATERIAL);
			if (!fullScreenMaterials.contains(id))
				throw std::runtime_error(assets.at(id).source + " requires a full-screen shader with a source texture and no object inputs");
		}

		// Regenerated sidecars can leave the model and material source pointing at the original UUID.
		std::string ResolvePlayMaterial(const std::string& id)
		{
			if (!indexedMaterials)
			{
				for (const std::pair<const std::string, Asset>& entry : assets)
				{
					CheckBuild(stop);
					if (entry.second.type != Type::MATERIAL)
						continue;
					const Json source = Json::parse(GameFiles::Read(SourceFile(entry.second.source)), nullptr, false);
					if (!source.contains("UUID") || !source.at("UUID").is_string())
						continue;
					const std::string original = source.at("UUID").get<std::string>();
					if (!modelMaterials.contains(original))
						continue;
					if (!materialSources.emplace(original, entry.first).second)
						materialSources.at(original).clear();
				}
				indexedMaterials = true;
			}
			const std::string& model = modelMaterials.at(id);
			if (!materialSources.contains(id))
				throw Ember::EditorIssue("Play staging failed. Model " + model + " requires material " + id +
					". No accessible material matches. Check folder access and the material metadata.");
			if (materialSources.at(id).empty())
				throw Ember::EditorIssue("Play staging failed. Multiple accessible materials claim " + id + " for model " + model +
					". Resolve the duplicate material IDs before retrying.");
			return materialSources.at(id);
		}

		void Include(const std::string& id, Type required)
		{
			CheckBuild(stop);
			if (id.empty() && required != Type::UNKNOWN)
				return;
			std::string importedId = id;
			if (playFolders && required == Type::MATERIAL && !assets.contains(id) && modelMaterials.contains(id) &&
				id.size() == 36 && id.find_first_not_of("0123456789abcdefABCDEF-") == std::string::npos)
			{
				importedId = ResolvePlayMaterial(id);
			}
			std::map<std::string, Asset>::iterator found = assets.find(importedId);
			if (found == assets.end())
			{
				const char* hint = playFolders ? ". Its folder may be hidden from Ember." : "";
				throw std::runtime_error("Missing resource " + id + hint);
			}
			Asset& asset = found->second;
			if (required != Type::UNKNOWN && asset.type != required && !(required == Type::TEXTURE && asset.type == Type::RENDER_TEXTURE))
			{
				throw std::runtime_error("Incorrect resource type for " + id);
			}
			if (database.contains(id))
				return;
			try
			{
				std::string bytes, path;
				if (asset.type == Type::MESH || asset.type == Type::MODEL || asset.type == Type::TEXTURE || asset.type == Type::MATERIAL ||
					asset.type == Type::SKYBOX || asset.type == Type::RENDER_TEXTURE)
				{
					const std::filesystem::path imported = Projects::FromUtf8(asset.project);
					if (playFolders && !IsImportedFile(imported, importedId, asset.type))
						throw std::runtime_error("Missing or invalid imported resource.");
					bytes = GameFiles::Read(ProjectFile(imported, PROJECT_ROOT));
				}
				else if (asset.type != Type::SHADER && asset.type != Type::PREFAB)
				{
					bytes = GameFiles::Read(SourceFile(asset.source));
				}
				switch (asset.type)
				{
					case Type::ANIMATION_DATA:
						path = "Animations/" + id + PathText(Projects::FromUtf8(asset.source).extension());
						if (!Json::accept(bytes))
							throw std::runtime_error("Invalid animation asset.");
						if (ResourceAnimation::IsClipFile(path))
						{
							const Animation::Rig take = Animation::ReadTake(Json::parse(bytes));
							IncludeEvents(take.clips.front().events);
						}
						break;
					case Type::AUDIO_CLIP:
						path = "Audio/" + id + PathText(Projects::FromUtf8(asset.source).extension());
						break;
					case Type::AUDIO_PLAYLIST:
					{
						nlohmann::ordered_json playlist = Json::parse(bytes);
						Audio::ValidatePlaylist(playlist);
						for (const nlohmann::ordered_json& track : playlist.at("tracks"))
							Include(track.at("clip"), Type::AUDIO_CLIP);
						path = "Audio/" + id + ".playlist";
						break;
					}
					case Type::UI_THEME:
					case Type::UI_STYLE:
					{
						if (!packingStyles.insert(id).second)
							return;
						UI::Sheet sheet = UI::Parse(bytes);
						for (const std::pair<const std::string, std::string>& keyEntry : sheet.variables)
						{
							const std::string& key = keyEntry.first;
							const std::string& value = keyEntry.second;
							styleVariables[key].insert(value);
						}
						for (const UI::Rule& rule : sheet.rules)
						{
							for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : rule.fields.items())
							{
								const std::string& key = keyEntry.key();
								const nlohmann::ordered_json& value = keyEntry.value();
								if (!key.starts_with("sound"))
									continue;
								std::string clip = value.get<std::string>();
								if (clip.starts_with("var("))
									soundVariables.insert(clip.substr(4, clip.size() - 5));
								else
									Include(clip, Type::AUDIO_CLIP);
							}
						}
						for (const std::string& file : sheet.imports)
						{
							const std::map<std::string, Asset>::iterator imported =
								std::ranges::find_if(assets, [&](const std::pair<const std::string, Asset>& item)
							{
								const Asset& info = item.second;
								return info.type == Type::UI_STYLE &&
									(item.first == file || info.name == file || info.name + ".lssui" == file ||
										PathText(Projects::FromUtf8(info.source).filename()) == file);
							});
							if (imported == assets.end())
								throw std::runtime_error("Missing UI import " + file);
							if (playFolders)
								Include(imported->first, Type::UI_STYLE);
						}
						packingStyles.erase(id);
						path = "UI/" + id + ".lssui";
						break;
					}
					case Type::UI_ATLAS:
					{
						std::string idTexture = Json::parse(bytes).value("texture", "");
						if (!idTexture.empty())
							Include(idTexture, Type::TEXTURE);
						path = "UI/" + id + ".spriteatlas";
						break;
					}
					case Type::UI_ANIMATION:
						path = "UI/" + id + ".uianim";
						break;
					case Type::UI_FONT:
						path = "UI/" + id + ".font";
						break;
					case Type::PREFAB:
					{
						if (!packingPrefabs.insert(id).second)
							return;
						nlohmann::ordered_json rows = Prefabs::Resolve(id, prefabSource);
						ValidateScripts(rows);
						PrepareObjects(rows);
						Prefabs::StripLinks(rows);
						path = "Prefabs/" + id + ".prefab";
						bytes = Json{{"GameObjects", rows}}.dump();
						packingPrefabs.erase(id);
						break;
					}
					case Type::MODEL:
					{
						path = "Models/" + id + ".mdl";
						nlohmann::ordered_json model = Json::parse(bytes);
						SceneFormat::Validate({{"GameObjects", model.at("Model")}}, false);
						PrepareObjects(model.at("Model"), true);
						for (const Json& edit : asset.clips)
							IncludeEvents(edit.value("events", Json::array()));
						if (pipeline != GraphicsPipeline::Polyx)
							bytes = model.dump();
						break;
					}
					case Type::MESH:
					{
						path = "Meshes/" + id + ".mh";
						MeshImporter::DecodeMesh(bytes);
						break;
					}
					case Type::LIGHTING:
					{
						const nlohmann::ordered_json data = CameraAsset::Validate(asset.type, Json::parse(bytes));
						path = "Materials/" + id + ".lighting";
						Include(data.value("skybox", ""), Type::SKYBOX);
						bytes = data.dump();
						break;
					}
					case Type::RENDER_PROFILE:
					{
						const nlohmann::ordered_json data = CameraAsset::Validate(asset.type, Json::parse(bytes));
						path = "Materials/" + id + ".renderprofile";
						if (data.at("effects").contains("ColorLookup"))
							Include(data.at("effects").at("ColorLookup").at("texture"), Type::TEXTURE);
						for (const Json& entry : data.at("materials"))
							IncludeEffect(entry.at("material").get<std::string>());
						bytes = data.dump();
						break;
					}
					case Type::SKYBOX:
					case Type::RENDER_TEXTURE:
					{
						const nlohmann::ordered_json data = CameraAsset::Validate(asset.type, Json::parse(bytes));
						path = "Materials/" + id + (asset.type == Type::SKYBOX ? ".skybox" : ".rendertexture");
						if (asset.type == Type::RENDER_TEXTURE)
						{
							const std::string generator = data.at("generator").get<std::string>();
							if (!generator.empty())
							{
								Include(generator, Type::SHADER);
								if (shaders.at(generator).program.generator.empty())
									throw std::runtime_error("Render Texture generator requires a #pragma generate shader");
								imageRequirements[path] = {
									{"format", "RGBA8 storage"}, {"width", data.at("width")}, {"height", data.at("height")}};
							}
							break;
						}
						for (const nlohmann::ordered_json& field : data)
						{
							if (!field.is_string() || field == "")
								continue;
							if (assets.at(field.get<std::string>()).type != Type::TEXTURE)
								throw std::runtime_error("Skyboxes require imported textures");
							Include(field, Type::TEXTURE);
						}
						break;
					}
					case Type::MATERIAL:
					{
						path = "Materials/" + id + ".material";
						bytes = PackMaterial(bytes, id);
						break;
					}
					case Type::SHADER:
					{
						path = "Shaders/" + id + ".lssbin";
						CompiledShader shader =
							ShaderCompiler::CompileForPlayer(GameFiles::Read(SourceFile(asset.source)), asset.source, pipeline, canRead);
						asset.name = shader.name;
						bytes = Shader::Encode(shader);
						shaders.emplace(id, std::move(shader));
						break;
					}
					case Type::TEXTURE:
						path = "Textures/" + id + ".dds";
						if (bytes.size() < 128 || !bytes.starts_with("DDS "))
							throw std::runtime_error("Invalid DDS.");
						if (asset.compressed && BlockCompression::Validate(bytes).linear != asset.linear)
							throw std::runtime_error("Compressed texture color space changed. Reimport the texture.");
						if (Radiance::IsSource(asset.source))
						{
							const std::pair<int, int> widthPair = Radiance::Dimensions(bytes, bytes.size());
							const int& width = widthPair.first;
							const int& height = widthPair.second;
							imageRequirements[path] = {{"format", "RGBA16F sampled"}, {"width", width}, {"height", height}};
						}
						break;
					default:
						throw std::runtime_error("Unsupported resource type.");
				}
				if (playFolders && asset.type != Type::TEXTURE && asset.type != Type::MESH && asset.type != Type::SHADER &&
					asset.type != Type::AUDIO_CLIP && asset.type != Type::UI_FONT && Ember::SensitiveText(bytes))
				{
					throw std::runtime_error("Play resource may contain credentials.");
				}
				CheckBuild(stop);
				archive.Add(path, bytes);
				database[id] = {{"type", asset.type}, {"path", path}, {"name", asset.name}, {"version", asset.version}, {"model", asset.model}};
				if (asset.type == Type::AUDIO_CLIP)
					database[id]["audio"] = asset.audio;
				if (!asset.clips.empty())
					database[id]["clips"] = asset.clips;
				if (asset.linear)
					database[id]["linear"] = true;
				if (asset.nearest)
					database[id]["nearest"] = true;
				if (asset.sampling.is_object())
					database[id]["Sampling"] = asset.sampling;
				if (asset.mipmaps)
					database[id]["mipmaps"] = true;
				if (asset.compressed)
					database[id]["compressed"] = true;
				if (!asset.sprites.empty())
					database[id]["sprites"] = asset.sprites;
			}
			catch (const Ember::EditorIssue&)
			{
				throw;
			}
			catch (const std::exception& e)
			{
				CheckBuild(stop);
				throw std::runtime_error(asset.source + " (" + id + "): " + e.what());
			}
		}

		void Begin(const GameConfig& game)
		{
			if (playFolders)
			{
				for (const std::string& path : *playFolders)
				{
					if (!path.contains('/'))
						IndexAssets(Projects::FromUtf8(path));
				}
			}
			else
			{
				for (const std::unique_ptr<ProjectFolder>& root : FileSystemProperties::Instance()->Roots())
				{
					IndexAssets(Projects::FromUtf8(root->path));
				}
				for (const std::pair<const std::string, Asset>& idEntry : assets)
				{
					const std::string& id = idEntry.first;
					const Asset& info = idEntry.second;
					CheckBuild(stop);
					if (info.type == Type::UI_STYLE)
						Include(id, Type::UI_STYLE);
				}
			}
			for (const GraphicsProfile& profile : game.graphics.profiles)
			{
				if (playFolders && profile.pipeline != pipeline)
					continue;
				if (!profile.postProcessing.empty())
					Include(profile.postProcessing, Type::RENDER_PROFILE);
			}
			if (!game.uiTheme.empty())
				Include(game.uiTheme, Type::UI_THEME);
		}

		void PackScenes(GameConfig& game, const GameBuilder::Settings& settings)
		{
			std::erase_if(game.scenes, [&](const std::string& path)
			{
				return std::find(settings.disabledScenes.begin(), settings.disabledScenes.end(), path) != settings.disabledScenes.end();
			});
			if (game.scenes.empty())
				throw std::runtime_error("Enable at least one scene.");
			std::set<std::string> paths;
			// Leave one step for finalizing the resource archive.
			BackgroundJobManager::ReportProgress(0, game.scenes.size() + 1);
			for (std::string& path : game.scenes)
			{
				CheckBuild(stop);
				try
				{
					if (!SceneFormat::IsAssetPath(path))
					{
						throw std::runtime_error("Expected a .sc scene in a project asset folder.");
					}
					const std::filesystem::path file = AssetFile(path);
					nlohmann::ordered_json scene = Json::parse(GameFiles::Read(file));
					Prefabs::Refresh(scene.at("GameObjects"), true, prefabSource);
					SceneFormat::Validate(scene, true);
					ValidateScripts(scene.at("GameObjects"));
					PrepareObjects(scene.at("GameObjects"));
					Prefabs::StripLinks(scene.at("GameObjects"));
					std::string name = "Scenes/" + path.substr(path.find_last_of('/') + 1);
					if (!paths.insert(name).second)
						throw std::runtime_error("Duplicate scene filename.");
					archive.Add(name, scene.dump());
					path = name;
					BackgroundJobManager::ReportProgress(paths.size(), game.scenes.size() + 1);
				}
				catch (const std::exception& e)
				{
					CheckBuild(stop);
					throw std::runtime_error(path + ": " + e.what());
				}
			}
		}

		Json Finish(const std::vector<std::string>& include)
		{
			for (const std::pair<const std::string, Asset>& idEntry : assets)
			{
				const std::string& id = idEntry.first;
				const Asset& asset = idEntry.second;
				CheckBuild(stop);
				if (asset.type != Type::MESH && asset.type != Type::MATERIAL)
					continue;
				const std::filesystem::path file = Projects::FromUtf8(asset.source);
				if (file.parent_path() != Primitives::folder)
					continue;
				Include(id, asset.type);
				database[id]["primitive"] = PathText(file.filename());
			}
			for (const std::string& id : include)
			{
				Include(id, Type::UNKNOWN);
			}
			// A cue variable can be supplied by a theme or an imported sheet.
			for (const std::string& key : soundVariables)
			{
				if (!styleVariables.contains(key))
					throw std::runtime_error("Missing UI sound variable " + key);
				for (const std::string& clip : styleVariables.at(key))
					Include(clip, Type::AUDIO_CLIP);
			}
			Json requirements = {{"vulkan", "1.3"}, {"viewBlockBytes", sizeof(Graphics::ViewData)},
				{"objectBlockBytes", sizeof(Graphics::ObjectData)}, {"depth", "D32_SFLOAT"}, {"optionalHDR", "R16G16B16A16_SFLOAT"},
				{"optionalCompute", "clustered lights and skinning"}};
			auto describe = [&](const std::string& path, const CompiledShader& shader)
			{
				uint32_t bytes = shader.program.blockSize;
				size_t images = shader.program.textures.size();
				for (const std::pair<const ShaderPass, Graphics::Program>& roleEntry : shader.passes)
				{
					const Graphics::Program& pass = roleEntry.second;
					bytes = (std::max)(bytes, pass.blockSize);
					images = (std::max)(images, pass.textures.size());
				}
				requirements["programs"][path] = {{"uniformBlockBytes", bytes}, {"sampledImages", images},
					{"generator", !shader.program.generator.empty()}, {"passes", 1 + shader.passes.size()},
					{"instancing", shader.passes.contains(ShaderPass::Instanced)}};
			};
			for (std::pair<const std::string, CompiledShader>& idEntry : shaders)
			{
				const std::string& id = idEntry.first;
				CompiledShader& shader = idEntry.second;
				describe(database.at(id).at("path").get<std::string>(), shader);
			}
			for (const ShaderManager::Builtin& builtin : ShaderManager::Builtins())
			{
				CheckBuild(stop);
				if (!builtin.package)
					continue;
				if (pipeline != GraphicsPipeline::Polyx && std::string_view(builtin.name) == Shader::splat)
					continue;
				if (!builtinShaders.contains(builtin.name))
					builtinShaders.emplace(builtin.name, ShaderCompiler::CompileForPlayer(builtin.Source(), builtin.name, pipeline));
				const CompiledShader& shader = builtinShaders.at(builtin.name);
				describe(builtin.package, shader);
				archive.Add(builtin.package, Shader::Encode(shader));
			}
			CheckBuild(stop);
			const std::string resources = database.dump();
			if (playFolders && Ember::SensitiveText(resources))
				throw std::runtime_error("Play metadata may contain credentials.");
			archive.Add("ResourceDatabase.json", resources);
			archive.Finish();
			requirements["images"] = std::move(imageRequirements);
			return requirements;
		}

	public:
		Exporter(const fs::path& data, const GameConfig& game, std::stop_token cancellation, const GameBuilder::PlayAccess* folders = nullptr)
			: archive(data, !folders && game.compressed), pipeline(game.graphics.pipeline), stop(std::move(cancellation)), playFolders(folders)
		{
		}

		void Stage(const GameConfig& game, Json objects)
		{
			canRead = [this](const std::string& path)
			{
				return playFolders->contains(PathText(Projects::FromUtf8(path).parent_path()));
			};
			Begin(game);
			PrepareObjects(objects);
			Finish({});
		}

		void Run(const GameBuilder::Settings& settings, const fs::path& data, const Authoring::Project& scripts)
		{
			scripting = &scripts;
			GameConfig game = settings.game;
			game.graphics.PrepareBuild();
			Begin(game);
			PackScenes(game, settings);
			Json manifest = game;
			manifest["format"] = 2;
			manifest["shaderRequirements"] = Finish(settings.include);
			GameFiles::Write(data / "GameConfig.json", manifest.dump(2));
			BackgroundJobManager::ReportProgress(game.scenes.size() + 1, game.scenes.size() + 1);
		}
	};

	// Convert the ICO directory into a Windows group resource with one RT_ICON per image.
	void SetIcon(const fs::path& exe, const fs::path& icon)
	{
		for (const std::filesystem::path& part : fs::weakly_canonical(fs::absolute(icon)))
		{
			if (!_wcsicmp(part.c_str(), L"Ember's Vault"))
				throw std::runtime_error("Import the icon into the Library first.");
		}
		std::string file = GameFiles::Read(icon);
		auto word = [&](size_t i)
		{
			uint16_t n;
			memcpy(&n, file.data() + i, 2);
			return n;
		};
		auto dword = [&](size_t i)
		{
			uint32_t n;
			memcpy(&n, file.data() + i, 4);
			return n;
		};
		if (file.size() < 6 || word(0) || word(2) != 1 || !word(4) || file.size() < 6u + 16u * word(4))
		{
			throw std::runtime_error("Select a valid .ico file.");
		}
		HANDLE handle = BeginUpdateResourceW(exe.c_str(), FALSE);
		if (!handle)
			throw std::runtime_error("Cannot update application icon.");
		std::string group = file.substr(0, 6);
		bool ok = true;
		for (unsigned i = 0; ok && i < word(4); ++i)
		{
			size_t pos = 6 + i * 16;
			uint32_t bytes = dword(pos + 8), offset = dword(pos + 12);
			WORD id = WORD(i + 1);
			group.append(file, pos, 12);
			group.append(reinterpret_cast<const char*>(&id), sizeof id);
			ok = bytes && uint64_t(offset) + bytes <= file.size() &&
				UpdateResourceW(handle, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), 0, file.data() + offset, bytes);
		}
		ok = ok && UpdateResourceW(handle, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1), 0, group.data(), DWORD(group.size()));
		if (!EndUpdateResourceW(handle, !ok) || !ok)
			throw std::runtime_error("Invalid or unreadable icon.");
	}
}

GameBuilder::PlayAccess GameBuilder::PlayFolders()
{
	PlayAccess folders;
	for (const std::unique_ptr<ProjectFolder>& root : FileSystemProperties::Instance()->Roots())
	{
		CollectPlayFolders(*root, folders);
	}
	return folders;
}

void GameBuilder::StagePlay(const fs::path& data, const GameConfig& game, const Json& objects, const PlayAccess& folders, std::stop_token stop)
{
	CheckBuild(stop);
	Exporter(data, game, stop, &folders).Stage(game, objects);
}

GameBuilder::Settings GameBuilder::LoadSettings()
{
	if (!fs::exists(settingsFile))
		return {};
	GameBuilder::Settings settings = Json::parse(GameFiles::Read(settingsFile)).get<Settings>();
	settings.game.graphics.Validate();
	if (settings.game.gameId.empty())
	{
		// Legacy projects keep the same ID across launches until their next settings save.
		std::string key = fs::weakly_canonical(fs::current_path()).generic_string();
		settings.game.gameId = std::to_string(std::hash<std::string>{}(key));
	}
	return settings;
}

void GameBuilder::SaveSettings(const Settings& settings)
{
	settings.game.graphics.Validate();
	GameFiles::Replace(settingsFile, Json(settings).dump(2));
}

fs::path GameBuilder::Build(const Settings& settings)
{
	settings.game.Validate();
	Authoring::Project& scripts = Authoring::GetProject();
	Authoring::Result compiled = scripts.Verify();
	if (!compiled.ok)
		throw std::runtime_error(compiled.Message());
	return Package(settings, scripts, {});
}

fs::path GameBuilder::Package(const Settings& settings, const Authoring::Project& scripts, std::stop_token stop)
{
	CheckBuild(stop);
	settings.game.Validate();
	if (settings.output.empty())
		throw std::runtime_error("Select an output folder.");
	std::filesystem::path output = fs::weakly_canonical(fs::absolute(settings.output));
	if (Ember::VaultPath(output))
		throw std::runtime_error("Choose an output folder outside Ember's Vault.");
	CheckOutput(output, "Project");
	for (const std::unique_ptr<ProjectFolder>& root : FileSystemProperties::Instance()->Roots())
	{
		CheckOutput(output, Projects::FromUtf8(root->path));
	}
	fs::create_directories(output);
	std::filesystem::path staging = output / (".lightsteam-" + LS_UUID::Generate());
	if (!fs::create_directory(staging))
		throw std::runtime_error("Cannot create temporary build directory.");
	try
	{
		std::filesystem::path bin = GameFiles::Binaries();
		std::string name = settings.game.product + ".exe";
		std::filesystem::path exe = staging / name;
		const GraphicsPipeline pipeline = settings.game.graphics.pipeline;
		const std::string variant = pipeline == GraphicsPipeline::RayTracing ? "RayTracing" : GraphicsPipelineName(pipeline);
		const std::string player = "LightsteamPlayer." + variant;
		const std::filesystem::path source = bin / (player + ".exe");
		if (!fs::is_regular_file(source))
			throw std::runtime_error("Missing " + player + ".exe. Rebuild or repair the engine installation.");
		fs::copy_file(source, exe);
		if (!settings.icon.empty())
			SetIcon(exe, settings.icon);
		for (const char* dll :
			{"SDL3.dll", "SDL3_ttf.dll", "Roboto-Medium.ttf", "physfs.dll", "DevIL.dll", "ILU.dll", "libpng16.dll", "zlib.dll"})
		{
			CheckBuild(stop);
			fs::copy_file(bin / dll, staging / dll);
		}
		if (settings.symbols)
			fs::copy_file(bin / (player + ".pdb"), staging / (player + ".pdb"));
		CopyBuildFolder(bin / "Licences", staging / "Licences", stop);
		if (!scripts.Assembly().empty())
		{
			CheckBuild(stop);
			// Runtime libraries have long names, and staging includes a UUID.
			CopyBuildFolder(bin / "DotNet", fs::path(L"\\\\?\\" + (staging / "DotNet").wstring()), stop);
			std::filesystem::path managed = staging / "Managed";
			fs::create_directory(managed);
			for (const char* file : {"Lightsteam.dll", "Lightsteam.runtimeconfig.json", "Lightsteam.deps.json"})
			{
				CheckBuild(stop);
				fs::copy_file(bin / "Managed" / file, managed / file);
			}
			std::filesystem::path dll = fs::path(scripts.Assembly());
			fs::copy_file(dll, managed / "GameScripts.dll");
			fs::copy_file(dll.parent_path() / "GameScripts.types.json", managed / "GameScripts.types.json");
			if (settings.symbols || settings.game.development)
			{
				fs::copy_file(bin / "Managed/Lightsteam.pdb", managed / "Lightsteam.pdb");
				fs::copy_file(dll.replace_extension(".pdb"), managed / "GameScripts.pdb");
			}
		}
		std::filesystem::path data = staging / "Game_Data";
		CheckBuild(stop);
		Exporter(data, settings.game, stop).Run(settings, data, scripts);
		CheckBuild(stop);
		// Keep previous exports intact, including any saves or files the user added.
		std::filesystem::path target = output / settings.game.product;
		for (int i = 2; fs::exists(target); ++i)
		{
			CheckBuild(stop);
			target = output / (settings.game.product + "-" + std::to_string(i));
		}
		// A newly copied executable or runtime DLL can still have an open
		// Windows file handle. Retry only transient sharing/access failures.
		// MoveFileW never replaces a destination created by a concurrent build.
		for (unsigned attempt = 0;; ++attempt)
		{
			CheckBuild(stop);
			if (MoveFileW(staging.c_str(), target.c_str()))
				break;
			const DWORD error = GetLastError();
			if (attempt >= 20 || (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED))
			{
				throw fs::filesystem_error(
					"Cannot publish game", staging, target, std::error_code(static_cast<int>(error), std::system_category()));
			}
			SDL_Delay(50);
		}
		return target / name;
	}
	catch (...)
	{
		std::error_code ec;
		fs::remove_all(staging, ec);
		throw;
	}
}

void GameBuilder::Launch(const fs::path& exe)
{
	STARTUPINFOW startup{};
	startup.cb = sizeof startup;
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(exe.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &startup, &process))
	{
		throw std::system_error(GetLastError(), std::system_category(), "Failed to launch game");
	}
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
}

int GameBuilder::CommandLine()
{
	// Command-line builds run without the editor modules.
	FileSystemProperties::Instance()->AddRoot(ModuleEvolveEmber::DeclaredRoot());
	std::filesystem::path exe = Build(LoadSettings());
	printf("Built %s\n", exe.string().c_str());
	return EXIT_SUCCESS;
}

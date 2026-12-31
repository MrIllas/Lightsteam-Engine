#include "ProjectCreation.h"
#include "ProjectCatalog.h"

#include "Globals.h"
#include "GameBuilder.h"
#include "LSUUID.h"
#include "SceneFormat.h"
#include "PostProfile.h"
#include "SceneLighting.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "Material.h"
#include "ResourceModel.h"
#include "ResourceMaterial.h"
#include "RenderingPackage.h"
#include "ResourceTexture.h"
#include "CameraAsset.h"
#include <cmath>
#include "ResourceMesh.h"
#include "Component.h"

#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	using Json = nlohmann::ordered_json;

	constexpr char mainScenePath[] = "Assets/Scenes/Main.sc";
	constexpr char sampleRequest[] = ".lightsteam/RenderingShowcase.pending";

	std::string InitialScene(const fs::path& project, GraphicsPipeline pipeline)
	{
		auto data = SceneFormat::CreateDefault(pipeline);
		if (pipeline != GraphicsPipeline::Polyx)
		{
			auto& objects = data.at("GameObjects");
			objects[0]["Lighting"] = SceneLighting::CreateAsset(project, mainScenePath, {{"sun", objects.at(2).at("UUID")}});
		}
		return data.dump(4);
	}

	std::string StudioImage(int width, int height)
	{
		std::string tga(18 + width * height * 3, 0);
		tga[2] = 2;
		tga[12] = char(width & 255);
		tga[13] = char(width >> 8);
		tga[14] = char(height & 255);
		tga[15] = char(height >> 8);
		tga[16] = 24;
		tga[17] = 0x20;
		return tga;
	}

	// Fine circular grooves on the brushed sample. Keep the pattern periodic at the UV seam.
	std::string BrushedNormal()
	{
		constexpr int width = 256, height = 256;
		auto tga = StudioImage(width, height);
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				float u = 6.2831853f * (x + .5f) / width;
				float v = 6.2831853f * (y + .5f) / height;
				float groove = .16f * sinf(49 * v + .6f * sinf(3 * u)) + .07f * sinf(81 * v - sinf(8 * u));
				auto pixel = 18 + (y * width + x) * 3;
				tga[pixel] = char(uint8_t(128 + 127 * sqrtf(1 - groove * groove)));
				tga[pixel + 1] = char(uint8_t(128 + 127 * groove));
				tga[pixel + 2] = char(128);
			}
		}
		return tga;
	}

	// Equirectangular sRGB panorama with two softboxes and a cool overhead strip.
	std::string StudioPanorama()
	{
		constexpr int width = 512, height = 256;
		auto tga = StudioImage(width, height);
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				float u = (x + .5f) / width, v = (y + .5f) / height;
				auto box = [&](float cx, float cy, float w, float h)
				{
					float dx = fabsf((u - cx) / w);
					float dy = fabsf((v - cy) / h);
					return std::clamp(10 * (1 - (std::max)(dx, dy)), 0.f, 1.f);
				};
				float horizon = expf(-45 * (v - .52f) * (v - .52f));
				float warm = box(.14f, .34f, .072f, .135f);
				float cool = box(.83f, .37f, .044f, .16f) + box(.5f, .14f, .18f, .045f);
				auto pixel = 18 + (y * width + x) * 3;
				tga[pixel] = char(uint8_t((std::min)(255.f, 42 + 25 * horizon + 161 * warm + 211 * cool)));
				tga[pixel + 1] = char(uint8_t((std::min)(255.f, 27 + 16 * horizon + 194 * warm + 195 * cool)));
				tga[pixel + 2] = char(uint8_t((std::min)(255.f, 17 + 10 * horizon + 238 * warm + 140 * cool)));
			}
		}
		return tga;
	}

	void CreateSampleFiles(const fs::path& root, const std::string& scene)
	{
		const auto folder = root / "Assets/Rendering";
		fs::create_directories(folder);
		fs::copy_file(GameFiles::Binaries() / "Resources/Ember/Ember.glb", folder / "Ember.glb");
		GameFiles::Write(folder / "Studio.tga", StudioPanorama());
		GameFiles::Write(folder / "BrushedNormal.tga", BrushedNormal());
		GameFiles::Write(folder / "Studio.skybox", "{}");
		auto shaderFile = [&](const std::string& name, std::string source)
		{
			constexpr std::string_view templateName = "Custom/NewShader";
			source.replace(source.find(templateName), templateName.size(), "Showcase/" + name);
			GameFiles::Write(folder / (name + ".shader"), source);
		};
		shaderFile("StudioGrade", RenderingPackage::Read("Templates/Fullscreen.shader"));
		shaderFile("StudioWave", RenderingPackage::Read("Templates/Generator.shader"));
		shaderFile("Water", RenderingPackage::Read("Templates/Water.shader"));
		GameFiles::Write(folder / "StudioGrade.material", "");
		GameFiles::Write(folder / "Studio.renderprofile", "");
		GameFiles::Write(folder / "StudioWave.rendertexture", "{}");
		GameFiles::Write(folder / "Water.material", "");
		auto material = [&](const std::string& name, const char* shader, const Json& color, Json values = Json::object())
		{
			values["color"] = color;
			Json data = {{"Format", MaterialFormat::version}, {"Name", name}, {"UUID", LS_UUID::Generate()},
				{"Shader", shader}, {"Properties", values}, {"State", Json::object()}};
			GameFiles::Write(folder / (name + ".material"), data.dump(4));
		};
		material("Slate", Shader::pbr, {.14f, .20f, .26f, 1.f}, {{"metallic", .1f}, {"roughness", .72f}});
		material("Porcelain", Shader::pbr, {.94f, .88f, .75f, 1.f}, {{"metallic", 0.f}, {"roughness", .24f}});
		material("Copper", Shader::pbr, {.93f, .57f, .36f, 1.f}, {{"metallic", 1.f}, {"roughness", .2f}});
		material("Brushed copper", Shader::pbr, {.93f, .57f, .36f, 1.f}, {{"metallic", 1.f}, {"roughness", .65f}});
		material("Lagoon", Shader::cel, {.12f, .72f, .72f, 1.f});
		material("Coral", Shader::flat, {.92f, .30f, .22f, 1.f});
		material("Signal", Shader::unlit, {.65f, .86f, 1.f, 1.f});
		GameFiles::Write(root / sampleRequest, scene);
	}

	void Publish(const fs::path& staging, const fs::path& directory)
	{
		struct Entry
		{
			fs::path source;
			fs::path destination;
		};

		std::vector<Entry> entries;
		for (const auto& file : fs::directory_iterator(staging))
		{
			entries.push_back({file.path(), directory / file.path().filename()});
		}

		std::partition(entries.begin(), entries.end(), [](const Entry& entry)
		{
			return entry.source.filename() != Projects::manifestFile;
		});

		for (const auto& file : fs::directory_iterator(directory))
		{
			if (file.path() != staging)
			{
				throw std::runtime_error("The project folder is no longer empty.");
			}
		}

		for (auto current = entries.begin(); current != entries.end(); ++current)
		{
			if (MoveFileW(current->source.c_str(), current->destination.c_str()))
			{
				continue;
			}

			const auto error = std::error_code(GetLastError(), std::system_category());
			while (current != entries.begin())
			{
				--current;
				MoveFileW(current->destination.c_str(), current->source.c_str());
			}
			throw fs::filesystem_error("Cannot publish project files", directory, error);
		}
	}
}

void Projects::PopulateEmptyFolder(
	const fs::path& directory,
	const std::function<void(const fs::path&)>& populate)
{
	if (!directory.is_absolute() || !directory.has_relative_path())
	{
		throw std::runtime_error("Choose an absolute path for the project folder.");
	}

	for (const auto& part : directory.relative_path())
	{
		if (part.empty() || part == "." || part == "..")
		{
			continue;
		}

		const auto& text = part.native();
		if (text.back() == L' ' || text.back() == L'.' || text.find_first_of(L"<>:\"|?*") != std::wstring::npos)
		{
			throw std::runtime_error("Choose a valid Windows folder path.");
		}
	}

	const auto root = fs::weakly_canonical(directory);
	if (InAssetVault(root))
	{
		throw std::runtime_error("The shared Vault is reserved for assets. Choose a different project folder.");
	}
	if (!root.has_relative_path() || (fs::exists(root) && (!fs::is_directory(root) || !fs::is_empty(root))))
	{
		throw std::runtime_error("Choose a new or empty project folder.");
	}

	const auto staging = root / (".lightsteam-" + LS_UUID::Generate());
	const bool createdRoot = fs::create_directories(root);
	bool createdStaging = false;
	try
	{
		createdStaging = fs::create_directory(staging);
		if (!createdStaging)
		{
			throw std::runtime_error("Cannot reserve a temporary folder for the project.");
		}

		populate(staging);
		Publish(staging, root);
	}
	catch (...)
	{
		std::error_code ignored;
		if (createdStaging) fs::remove_all(staging, ignored);
		if (createdRoot) fs::remove(root, ignored);
		throw;
	}

	std::error_code ignored;
	fs::remove(staging, ignored);
}

std::string Projects::StartupScene(GameBuilder::Settings& settings, bool settingsLoaded)
{
	auto available = [](const std::string& path)
	{
		return SceneFormat::IsAssetPath(path) && fs::is_regular_file(FromUtf8(path));
	};

	if (fs::is_regular_file(lastSceneFile))
	{
		auto last = GameFiles::Read(lastSceneFile);
		if (available(last)) return last;
	}
	for (const auto& path : settings.game.scenes)
	{
		if (std::ranges::find(settings.disabledScenes, path) != settings.disabledScenes.end()) continue;
		if (available(path)) return path;
	}

	std::string first;
	fs::create_directories("Assets");
	for (auto it = fs::recursive_directory_iterator("Assets"); it != fs::recursive_directory_iterator(); ++it)
	{
		if (GetFileAttributesW(it->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
		{
			it.disable_recursion_pending();
			continue;
		}
		if (it->path().extension() != ".sc" || !it->is_regular_file()) continue;
		const auto name = it->path().generic_u8string();
		const std::string path(name.begin(), name.end());
		if (first.empty() || path < first) first = path;
	}
	if (!first.empty()) return first;
	if (!SceneFormat::IsAssetPath(mainScenePath)) throw std::runtime_error("Cannot create the initial scene in Assets/Scenes.");

	const auto temporary = fs::path("Assets/Scenes") / (LS_UUID::Generate() + ".tmp");
	try
	{
		GameFiles::Write(temporary, InitialScene({}, settings.game.graphics.pipeline));
		if (!MoveFileW(temporary.c_str(), fs::path(mainScenePath).c_str()))
		{
			throw std::runtime_error("Cannot create Assets/Scenes/Main.sc.");
		}
	}
	catch (...)
	{
		std::error_code ignored;
		fs::remove(temporary, ignored);
		throw;
	}
	if (settingsLoaded)
	{
		settings.game.scenes = {mainScenePath};
		settings.disabledScenes.clear();
		GameBuilder::SaveSettings(settings);
	}
	return mainScenePath;
}

fs::path Projects::Create(const fs::path& directory, const std::string& name, GraphicsPipeline pipeline, bool showcase)
{
	ValidateName(name);
	GameBuilder::Settings settings;
	settings.game.gameId = LS_UUID::Generate();
	settings.game.product = name;
	settings.game.graphics = GraphicsSettings(pipeline);
	if (pipeline == GraphicsPipeline::Polyx) settings.game.graphics.Active().polyx.pixelRows = 180;
	settings.game.scenes = {mainScenePath};
	settings.game.Validate();

	PopulateEmptyFolder(directory, [&](const fs::path& root)
	{
		fs::create_directory(root / "Assets");
		fs::create_directories(root / "Ember's Vault/Generated");
		fs::create_directories(root / "Ember's Vault/Attachments");
		GameFiles::Write(root / ".gitignore", "/Ember's Vault/\n/.lightsteam/History/\n/.lightsteam/Undo/\n/.lightsteam/Trash/\n");
		const auto scene = InitialScene(root, pipeline);
		if (pipeline != GraphicsPipeline::Polyx)
		{
			// Every scene uses this asset until it gets its own.
			settings.game.graphics.Active().postProcessing = PostProfile::CreateAsset(root, "Assets/Default Post-Processing.sc",
				{{"effects", {{"ToneMapping", Json::object()}}}});
		}
		GameFiles::Write(root / settings.game.scenes.front(), scene);
		if (showcase) CreateSampleFiles(root, scene);
		GameFiles::Write(root / "BuildSettings.json", Json(settings).dump(2));
		GameFiles::Write(root / "AGENTS.md", "");
		WriteManifest(root, name);
	});

	return fs::canonical(directory);
}

void Projects::PrepareRenderingShowcase(ModuleResources& resources)
{
	// Mesh UUIDs are assigned on first import. Never replace a scene edited since creation.
	if (!fs::is_regular_file(sampleRequest) || !fs::is_regular_file(mainScenePath)) return;
	const auto original = GameFiles::Read(sampleRequest);
	if (GameFiles::Read(mainScenePath) != original) return;
	auto scene = Json::parse(original);
	auto& objects = scene.at("GameObjects");
	auto* files = FileSystemProperties::Instance();
	resources.RefreshPackage(files->packagesFolder);
	resources.RefreshPackage(files->rootFolder);
	auto* pool = ResourceProperties::Instance();
	auto find = [&](const std::string& path, RESOURCE_TYPE kind)
	{
		for (const auto& [id, resource] : pool->resources)
		{
			if (resource->GetType() == kind && resource->GetAssetsFile() == path) return id;
		}
		throw std::runtime_error("Rendering showcase requires " + path);
	};
	auto model = [&](const std::string& path)
	{
		const auto id = find(path, RESOURCE_TYPE::MODEL);
		auto* resource = pool->Find<ResourceModel>(id.c_str());
		if (!resource || resource->meshes.empty()) throw std::runtime_error("Cannot import " + path);
		return resource;
	};
	const auto panorama = find("Assets/Rendering/Studio.tga", RESOURCE_TYPE::TEXTURE);
	auto* texture = pool->Find<ResourceTexture>(panorama.c_str());
	texture->SetEnvironment(true);
	const auto skybox = find("Assets/Rendering/Studio.skybox", RESOURCE_TYPE::SKYBOX);
	auto* sky = CameraAsset::Find(skybox, RESOURCE_TYPE::SKYBOX);
	if (auto* lighting = CameraAsset::Find(objects.at(0).value("Lighting", ""), RESOURCE_TYPE::LIGHTING))
	{
		auto environment = lighting->Settings();
		environment["skybox"] = skybox;
		lighting->Store(environment);
	}
	sky->Store({{"panorama", panorama}, {"irradianceIntensity", .65f}, {"specularIntensity", 1.4f}});

	const auto normal = find("Assets/Rendering/BrushedNormal.tga", RESOURCE_TYPE::TEXTURE);
	auto* grooves = pool->Find<ResourceTexture>(normal.c_str());
	grooves->SetMipFilter(true, 0);
	const auto copperId = find("Assets/Rendering/Brushed copper.material", RESOURCE_TYPE::MATERIAL);
	auto* copper = pool->Find<ResourceMaterial>(copperId.c_str());
	auto finish = copper->Get();
	if (!finish) throw std::runtime_error(copper->Problem());
	finish->Set("normalMap", TextureReference{normal});
	copper->Store();

	const auto gradeId = find("Assets/Rendering/StudioGrade.material", RESOURCE_TYPE::MATERIAL);
	auto* gradeAsset = pool->Find<ResourceMaterial>(gradeId.c_str());
	auto grade = gradeAsset->Get();
	if (!grade) throw std::runtime_error(gradeAsset->Problem());
	grade->SetShader(find("Assets/Rendering/StudioGrade.shader", RESOURCE_TYPE::SHADER));
	if (!grade->GetShader()) throw std::runtime_error(grade->Problem());
	grade->Set("tint", float4(1, .991f, .98f, .3f));
	grade->Set("brightness", 1.015f);
	grade->Set("depthMix", 0.f);
	gradeAsset->Store();
	const auto profileId = find("Assets/Rendering/Studio.renderprofile", RESOURCE_TYPE::RENDER_PROFILE);
	auto* profile = CameraAsset::Find(profileId, RESOURCE_TYPE::RENDER_PROFILE);
	profile->Store({{"effects", {{"ToneMapping", Json::object()}}}, {"materials", Json::array({{{"material", gradeId}}})}});

	// Leave the optional water material in the Library for a subdivided XZ surface.
	const auto waterId = find("Assets/Rendering/Water.material", RESOURCE_TYPE::MATERIAL);
	auto* waterAsset = pool->Find<ResourceMaterial>(waterId.c_str());
	auto water = waterAsset->Get();
	if (!water) throw std::runtime_error(waterAsset->Problem());
	water->SetShader(find("Assets/Rendering/Water.shader", RESOURCE_TYPE::SHADER));
	if (!water->GetShader()) throw std::runtime_error(water->Problem());
	waterAsset->Store();

	const auto waveId = find("Assets/Rendering/StudioWave.rendertexture", RESOURCE_TYPE::RENDER_TEXTURE);
	auto* wave = CameraAsset::Find(waveId, RESOURCE_TYPE::RENDER_TEXTURE);
	wave->Store({{"width", 256}, {"height", 256}, {"depthBuffer", false}, {"parameter", .5f},
		{"generator", find("Assets/Rendering/StudioWave.shader", RESOURCE_TYPE::SHADER)}});
	const auto signalId = find("Assets/Rendering/Signal.material", RESOURCE_TYPE::MATERIAL);
	auto* signalAsset = pool->Find<ResourceMaterial>(signalId.c_str());
	auto signal = signalAsset->Get();
	if (!signal) throw std::runtime_error(signalAsset->Problem());
	signal->Set("albedo", TextureReference{waveId});
	signalAsset->Store();

	const auto root = objects.at(0).at("UUID");
	objects[0]["Ambient"] = {.36f, .4f, .47f};
	objects[0]["PostProcessing"] = profileId;
	auto& camera = objects.at(1).at("Components");
	camera[0]["Position"] = {0, 2.8f, 6.4f};
	camera[0]["Rotation"] = {17.f, 180.f, 0};
	camera[1]["Camera"].update({{"fov", 40}, {"skybox", skybox}, {"clearFlags", 1},
		{"background", {.07f, .1f, .16f, 1}}});
	auto& sun = objects.at(2).at("Components").at(1).at("Light");
	sun["shadows"] = true;
	sun["shadowDistance"] = 24.f;
	sun["shadowResolution"] = 1024;
	sun["intensity"] = 2.4f;
	sun["color"] = {1, .94f, .85f};

	auto add = [&](const std::string& name, const Json& position, const Json& scale, Json component)
	{
		auto transform = objects.at(1).at("Components").at(0);
		transform["UUID"] = LS_UUID::Generate();
		transform["Position"] = position;
		transform["Rotation"] = {0, 0, 0};
		transform["Scale"] = scale;
		component["UUID"] = LS_UUID::Generate();
		component["Active"] = true;
		objects.push_back({{"Name", name}, {"UUID", LS_UUID::Generate()}, {"Parent_UUID", root},
			{"Components", Json::array({transform, component})}});
	};
	auto mesh = [&](const std::string& name, const std::string& shape, const Json& position,
		const Json& scale, const std::string& material)
	{
		auto* source = model("Packages/Primitives/" + shape + ".fbx");
		auto id = find("Assets/Rendering/" + material + ".material", RESOURCE_TYPE::MATERIAL);
		add(name, position, scale, {{"Type", MESH_RENDERER}, {"Mesh Uuid", source->meshes.front()->GetUUID()},
			{"Model Uuid", source->GetUUID()}, {"Material Uuid", id}, {"Normals", 0}, {"Normals_Magnitude", .25f}});
	};
	mesh("Studio floor", "cube", {0, -.1f, 1.5f}, {12, .2f, 11}, "Slate");
	mesh("Center stage", "cylinder", {0, .1f, 0}, {1.84f, .2f, 1.84f}, "Porcelain");
	mesh("Signal band", "cylinder", {0, .103f, 0}, {1.86f, .045f, 1.86f}, "Signal");
	const char* finishes[] = {"Lagoon", "Copper", "Brushed copper", "Coral"};
	for (int i = 0; i < 4; ++i)
	{
		float x = (i < 2 ? i - 2.f : i - 1.f) * 1.62f;
		float h = (i == 0 || i == 3) ? .65f : .38f;
		mesh(std::string(finishes[i]) + " plinth", "cube", {x, h / 2, -.4f}, {1.1f, h, 1.1f}, "Porcelain");
		mesh(finishes[i], "uvSphere", {x, h + .55f, -.4f}, {1.1f, 1.1f, 1.1f}, finishes[i]);
		auto* coarse = model("Packages/Primitives/icoSphere.fbx")->meshes.front();
		objects.back()["Components"][1]["lods"] = Json::array({{{"pixels", 100.f}, {"mesh", coarse->GetUUID()}}});
	}

	auto* ember = model("Assets/Rendering/Ember.glb");
	auto actor = Json::parse(GameFiles::Read(ember->GetProjectFile())).at("Model");
	actor[0]["Parent_UUID"] = root;
	actor[0]["Name"] = "Ember";
	for (auto& component : actor[0]["Components"])
	{
		if (component.at("Type") != TRANSFORM) continue;
		component["Position"] = {0, .2f, 0};
		component["Scale"] = {1.55f, 1.55f, 1.55f};
	}
	for (auto& node : actor)
	{
		for (auto& component : node["Components"])
		{
			if (component.at("Type") != MESH_RENDERER) continue;
			component["polyxSnap"] = 2;
			component["polyxStatic"] = false;
		}
		objects.push_back(std::move(node));
	}

	add("Cool rim", {2.3f, 2.6f, -1.6f}, {1, 1, 1},
		{{"Type", LIGHT}, {"Light", {{"type", "Point"}, {"color", {.42f, .78f, 1}}, {"intensity", 8}, {"range", 7}}}});
	add("Warm fill", {-2.6f, 2.1f, 2.f}, {1, 1, 1},
		{{"Type", LIGHT}, {"Light", {{"type", "Point"}, {"color", {1, .66f, .37f}}, {"intensity", 5}, {"range", 7}}}});
	add("Portrait", {0, 1.f, 4.f}, {1, 1, 1}, {{"Type", CAMERA}, {"Main_camera", false},
		{"Camera", {{"projection", 1}, {"skybox", skybox}, {"orthographicSize", .91f},
			{"aspectMode", 5},
			{"poseRate", 12}, {"renderMode", 1}, {"depth", 1}, {"viewport", {.845f, .032f, .13f, .23f}},
			{"background", {.11f, .17f, .24f, 1}}}}});
	objects.back()["Components"][0]["Rotation"] = {0, 180.f, 0};
	if (GameBuilder::LoadSettings().game.graphics.pipeline == GraphicsPipeline::Polyx)
	{
		// Both alternatives render only when selected as the main camera.
		for (bool splat : {true, false})
		{
			auto name = splat ? "Polyx perspective" : "Polyx perspective low resolution";
			add(name, {0, 2.8f, 6.4f}, {1, 1, 1}, {{"Type", CAMERA}, {"Main_camera", false},
				{"Camera", {{"projection", 0}, {"fov", 40}, {"skybox", skybox}, {"clearFlags", 1},
					{"texelSplatting", splat}}}});
			objects.back()["Components"][0]["Rotation"] = {17.f, 180.f, 0};
		}
	}
	SceneFormat::Validate(scene, true);
	GameFiles::Replace(mainScenePath, scene.dump(4));
	fs::remove(sampleRequest);
}

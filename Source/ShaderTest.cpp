#include "ShaderTest.h"
#include "BaseShaders.h"
#include "GameConfig.h"
#include "GraphicsDepth.h"
#include "GraphicsTest.h"
#include "LSUUID.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ShaderAuthoring.h"
#include "ShaderCompiler.h"
#include "ShaderManager.h"
#include "ShaderProblem.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>

namespace
{
	Graphics::Frame ShaderFrame()
	{
		for (int i = 0; i < 10; ++i)
		{
			auto frame = Graphics::BeginFrame();
			if (frame.Recording()) return frame;
			Graphics::Present(frame, nullptr);
			SDL_PumpEvents();
		}
		throw std::runtime_error("No frame for the surface pass test");
	}

	void TestShaderInstances()
	{
		const auto compiled = ShaderCompiler::Compile(InEngineShaders::unlit, Shader::unlit);
		Shader shader(Shader::Decode(Shader::Encode(compiled)), "Test/Instanced");
		const auto& program = shader.PassProgram(ShaderPass::Instanced);
		const auto handle = shader.PassHandle(ShaderPass::Instanced);
		if (!program.instanced || !program.usesObject || shader.Program().instanced ||
			program.textures.size() != 1 || program.uniforms.size() != 1 || program.uniforms[0].name != "color")
		{
			throw std::runtime_error("Instanced unlit lost its instance or material layout");
		}
		std::vector<uint8_t> block(program.blockSize);
		const float green[4] = {0, 1, 0, 1};
		std::memcpy(block.data() + program.uniforms[0].offset, green, sizeof(green));
		Graphics::ViewData view{};
		std::vector<Graphics::InstanceData> instances(2);
		for (int i = 0; i < 16; i += 5)
		{
			view.viewProjection[i] = 1;
			for (auto& instance : instances)
			{
				instance.object.objectToWorld[i] = 1;
				instance.object.worldToObject[i] = 1;
			}
		}
		instances[0].object.objectToWorld[12] = -.5f;
		instances[1].object.objectToWorld[12] = .5f;
		instances[1].tint[0] = 1;
		instances[1].tint[3] = .5f;
		const Graphics::VertexData vertices[] = {{{-.48f, -1, .5f}}, {{.48f, -1, .5f}}, {{0, 1, .5f}}};
		const auto mesh = Graphics::CreateMesh(vertices, 3, nullptr, 0);
		const auto target = Graphics::CreateTarget(32, 32);
		const uint32_t white = 0xffffffff;
		const auto texture = Graphics::CreateTexture(1, 1, &white);
		const auto frame = ShaderFrame();
		Graphics::BeginTarget(target);
		Graphics::SetView(view);
		Graphics::DrawOptions options;
		options.state.cull = Graphics::CullMode::Off;
		options.instances = uint32_t(instances.size());
		options.writeAlpha = true;
		const auto binding = Graphics::BindMaterial(handle, block, {{texture}});
		Graphics::Draw(mesh, handle, options, binding, nullptr, instances.data());
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		const auto pixels = Graphics::Test::Rgba(target);
		Graphics::Destroy(target);
		Graphics::Destroy(mesh);
		Graphics::Destroy(texture);
		const auto left = pixels.at(16 * 32 + 8);
		const auto right = pixels.at(16 * 32 + 24);
		if (left != 0xff00ff00 || (right != 0x800000ff && right != 0x7f0000ff))
		{
			throw std::runtime_error("Instanced positions, fallback color or replacement RGBA tint are incorrect");
		}
		puts("PASS Vulkan surface instancing, independent transforms and replacement RGBA tint");
	}

	void TestSurfacePasses()
	{
		const auto source = R"(Shader "Test/Passes"
{
	HLSLPROGRAM
	#pragma surface Shade
	#pragma deform Wind
	#include "Lightsteam.hlsl"
	void Wind(inout SurfaceVertex vertex, float time)
	{
		vertex.position.x += time;
	}
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		clip(input.uv.x - 0.5);
		context.normalWS = float3(0, 0, 1);
		if (_Time.z > 0)
		{
			context.positionWS = float3(_Time.z - 1, 0, 0);
			context.viewWS = float3(0, 0, 1);
			return float4(SampleReflection(context, 0), 1);
		}
		if (GetLightCount(context) > 0)
		{
			LightSample sun;
			if (TryGetMainLight(context, sun)) return float4(sun.color, 1);
			LightSample local = GetLight(0, context);
			return float4(sun.color.r, float(local.type), local.shadowVisibility, 1);
		}
		float3 color = GetIndirectDiffuse(context) + SampleReflection(context, 0) + SampleReflection(context, 1);
		return float4(color, 1);
	}
	ENDHLSL
}
)";
		Shader shader(Shader::Decode(Shader::Encode(ShaderCompiler::Compile(source, "Passes.shader"))), "Test/Passes");
		if (!shader.HasPass(ShaderPass::Shadow) || shader.PassHandle(ShaderPass::Depth) != shader.PassHandle(ShaderPass::Shadow))
		{
			throw std::runtime_error("Surface shadows should share the generated depth program");
		}
		struct Sample
		{
			ShaderPass pass;
			int rgb[3];
			bool environment = false;
			uint32_t lights = 0;
			float probePosition = -1;
		};
		// Read back from an sRGB attachment. Linear 0.25 and 0.5 encode to 137 and 188.
		const Sample samples[] = {
			{ShaderPass::Forward, {0, 255, 0}},
			{ShaderPass::Forward, {137, 137, 188}, true},
			{ShaderPass::Forward, {255, 0, 0}, true, 0, 0},
			{ShaderPass::Forward, {0, 188, 188}, true, 0, 1.5f},
			{ShaderPass::Forward, {0, 255, 0}, true, 0, 3},
			{ShaderPass::Forward, {137, 0, 0}, true, 0, 5},
			{ShaderPass::Forward, {0, 255, 255}, false, 1},
			{ShaderPass::Forward, {0, 0, 255}, false, 3},
			{ShaderPass::Depth, {188, 188, 188}},
			{ShaderPass::Shadow, {188, 188, 188}},
			{ShaderPass::Motion, {137, 0, 0}},
			{ShaderPass::Selection, {255, 0, 188}},
			{ShaderPass::Capture, {188, 188, 255}}
		};
		Graphics::ViewData view{};
		Graphics::ObjectData object{};
		for (int i = 0; i < 16; i += 5)
		{
			view.viewProjection[i] = 1;
			object.objectToWorld[i] = 1;
			object.worldToObject[i] = 1;
			object.previousMVP[i] = 1;
		}
		view.time[1] = .5f;
		view.ambient[1] = 1;
		view.environment[0] = 1;
		view.environment[2] = .5f;
		view.environment[3] = .25f;
		// A point alone has no sun. With two suns, the chosen ID is the last one.
		view.lights[0].position[3] = 1;
		view.lights[0].spot[2] = 1;
		view.lights[1].spot[3] = 9;
		view.lights[1].color[0] = 1;
		view.lights[2].spot[3] = 7;
		view.lights[2].color[2] = 1;
		object.settings[1] = 1;
		// The deformation moves the cut edge from one quarter to half of each viewport.
		const Graphics::VertexData vertices[] = {
			{{-1.5f, -1, .5f}, {0, 0, 1}, {0, 0}},
			{{2.5f, -1, .5f}, {0, 0, 1}, {2, 0}},
			{{-1.5f, 3, .5f}, {0, 0, 1}, {0, 2}}
		};
		const uint32_t indices[] = {0, 1, 2};
		// Seven levels isolate smooth reflection (red), rough reflection (green)
		// and diffuse irradiance (blue). Missing panoramas must fall back to ambient.
		std::vector<uint32_t> mips;
		for (int level = 0; level < 7; ++level)
		{
			const auto size = (64 >> level) * (std::max)(1, 32 >> level);
			mips.insert(mips.end(), size, level < 3 ? 0xff000000u | (0xffu << (8 * level)) : 0xffffffffu);
		}
		const auto panorama = Graphics::CreateTexture(64, 32, mips.data(), false, true, true, true);
		// Looking along +Z from the primary center samples red. Moving toward
		// the wall projects into a blue stripe and blends into the green room.
		std::vector<uint32_t> room(64 * 32, 0xff0000ff);
		for (int y = 0; y < 32; ++y)
			for (int u = 54; u < 61; ++u) room[y * 64 + u] = 0xffff0000;
		const auto primaryRoom = Graphics::CreateTexture(64, 32, room.data());
		const uint32_t green = 0xff00ff00;
		const auto secondaryRoom = Graphics::CreateTexture(1, 1, &green);
		for (int i = 0; i < 2; ++i)
		{
			view.probeCenter[i][3] = 1;
			for (int j = 0; j < 3; ++j) view.probeExtents[i][j] = i == 0 ? 2.f : 4.f;
			view.probeExtents[i][3] = 1;
		}
		const auto mesh = Graphics::CreateMesh(vertices, 3, indices, 3);
		// Read the depth attachment through a separate color pass, including the clear region.
		const auto inspect = R"(Shader "Test/InspectDepth"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	Texture2D<float> sceneDepth;
	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position.xy + float2(0.5, 0), 0, 1);
	}
	float4 frag(float4 position : SV_Position) : SV_Target
	{
		float z = sceneDepth.Load(int3(int2(position.xy) % 32, 0));
		return z < 1 ? float4(z, z, z, 1) : float4(0, 0, 0, 1);
	}
	ENDHLSL
}
)";
		Shader depthReader(ShaderCompiler::Compile(inspect, "InspectDepth.shader"), "Test/InspectDepth");
		Shader fallback(ShaderCompiler::Compile(InEngineShaders::selection, Shader::selection), Shader::selection);
		const auto& layout = fallback.Program();
		if (layout.uniforms.size() != 1 || layout.uniforms[0].name != "primary")
			throw std::runtime_error("Selection fallback lost its primary uniform");
		std::vector<uint8_t> primary(layout.blockSize);
		const float selected = 1;
		std::memcpy(primary.data() + layout.uniforms[0].offset, &selected, sizeof(selected));
		const int width = 32 * (int(std::size(samples)) + 3);
		const auto target = Graphics::CreateTarget(width, 32);
		const auto frame = ShaderFrame();
		Graphics::BeginTarget(target);
		Graphics::DrawOptions options;
		options.state.cull = Graphics::CullMode::Off;
		const float black[4] = {0, 0, 0, 1};
		int x = 0;
		for (const auto& sample : samples)
		{
			object.settings[3] = sample.pass == ShaderPass::Selection ? 1.f : 0.f;
			view.lightCount[0] = sample.lights;
			view.lightCount[1] = sample.lights > 1 ? 7 : 0;
			Graphics::Viewport(x, 0, 32, 32, black, true);
			const auto program = shader.PassHandle(sample.pass);
			Graphics::Handle depth = 0;
			if (sample.pass == ShaderPass::Depth || sample.pass == ShaderPass::Shadow)
			{
				depth = Graphics::BeginEyeCapture(32, 32);
				if (!depth) throw std::runtime_error("Shader pass test needs sampleable scene depth");
			}
			Graphics::ReflectionMaps local{};
			view.time[2] = sample.probePosition + 1;
			if (sample.probePosition >= 0)
			{
				local[0] = {primaryRoom, true};
				local[1] = {secondaryRoom, true};
			}
			Graphics::SetView(view, {}, {sample.environment ? panorama : 0, true}, local);
			Graphics::Draw(mesh, program, options, Graphics::BindMaterial(program, {}, {}), &object);
			if (depth)
			{
				Graphics::EndEyeCapture();
				const auto reader = depthReader.Handle();
				Graphics::Draw(mesh, reader, options, Graphics::BindMaterial(reader, {}, {{depth, true, true}}));
			}
			x += 32;
		}
		// The same displaced cutout must be selectable without losing any of the ID bytes.
		const float clear[4]{};
		options.writeAlpha = true;
		object.settings[3] = -float(0xfb8904);
		Graphics::Viewport(x, 0, 32, 32, clear, true);
		Graphics::SetView(view);
		const auto picking = shader.PassHandle(ShaderPass::Selection);
		Graphics::Draw(mesh, picking, options, Graphics::BindMaterial(picking, {}, {}), &object);
		const auto mask = Graphics::BindMaterial(fallback.Handle(), primary, {});
		Graphics::Viewport(x + 32, 0, 32, 32, clear, true);
		Graphics::Draw(mesh, fallback.Handle(), options, mask, &object);
		object.settings[3] = 0;
		Graphics::Viewport(x + 64, 0, 32, 32, clear, true);
		Graphics::Draw(mesh, fallback.Handle(), options, mask, &object);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		const auto image = Graphics::Test::Rgba(target);
		Graphics::Destroy(target);
		Graphics::Destroy(mesh);
		Graphics::Destroy(panorama);
		Graphics::Destroy(primaryRoom);
		Graphics::Destroy(secondaryRoom);
		x = 16 * width;
		for (const auto& sample : samples)
		{
			for (int channel = 0; channel < 3; ++channel)
			{
				const int value = (image.at(x + 24) >> (8 * channel)) & 255;
				if ((image.at(x + 12) & 0xffffff) || std::abs(value - sample.rgb[channel]) > 1)
				{
					throw std::runtime_error("Unexpected coverage or color in surface sample " +
						std::to_string((x - 16 * width) / 32) + ", channel " + std::to_string(channel) +
						", value " + std::to_string(value));
				}
			}
			x += 32;
		}
		if (image.at(x + 12) != 0 || image.at(x + 24) != 0xfffb8904u || image.at(x + 32 + 24) != 0xfffb8904u ||
			(image.at(x + 64 + 24) & 0xffff) != 0x00ff)
		{
			throw std::runtime_error("Picking lost a 24-bit ID, coverage, or the fallback outline mask");
		}
		puts("PASS exact 24-bit visual picking, deformed coverage and fallback outline");
		puts("PASS local reflection parallax, priority, wall blending and outdoor fallback");
		puts("PASS Vulkan diffuse and reflection mips, deformation and clipping across color, depth, shadow, motion, selection and capture");
	}

	void TestBuiltinCache()
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;
		const auto folder = fs::temp_directory_path() / ("Lightsteam-shaders-" + LS_UUID::Generate());
		if (!fs::create_directory(folder)) throw std::runtime_error("Shader cache test folder already exists");
		const auto file = folder / "PBR.lssbin";
		auto cleanup = [&]
		{
			std::error_code error;
			fs::remove(file, error);
			fs::remove(folder, error);
		};
		try
		{
			const auto& source = InEngineShaders::pbr;
			const auto start = Clock::now();
			const auto cold = ShaderCompiler::CompileBuiltin(source, Shader::pbr, file);
			const auto compile = Clock::now() - start;
			fs::last_write_time(file, fs::last_write_time(file) - std::chrono::hours(1));
			const auto marker = fs::last_write_time(file);
			const auto reload = Clock::now();
			const auto warm = ShaderCompiler::CompileBuiltin(source, Shader::pbr, file);
			const auto read = Clock::now() - reload;
			if (fs::last_write_time(file) != marker || warm.program.fragment != cold.program.fragment ||
				warm.passes.at(ShaderPass::Instanced).vertex != cold.passes.at(ShaderPass::Instanced).vertex)
			{
				throw std::runtime_error("A warm built-in shader was recompiled or lost a pass");
			}
			auto damaged = GameFiles::Read(file);
			damaged.back() ^= 1;
			GameFiles::Replace(file, damaged);
			ShaderCompiler::CompileBuiltin(source, Shader::pbr, file);
			if (GameFiles::Read(file) == damaged) throw std::runtime_error("Accepted a bad shader checksum");

			auto changed = source;
			changed.insert(changed.find("surface.emission ="), "surface.metallic = 0;\n");
			const auto edited = ShaderCompiler::CompileBuiltin(changed, Shader::pbr, file);
			if (edited.program.fragment == cold.program.fragment) throw std::runtime_error("Ignored a built-in shader edit");
			const auto bytes = Shader::Encode(cold, source, Shader::pbr);
			if (Shader::DecodeCache(bytes, source, Shader::lit)) throw std::runtime_error("Ignored the built-in shader name");
			auto data = nlohmann::ordered_json::from_cbor(bytes.begin() + 4, bytes.end());
			data["cacheVersion"] = data.at("cacheVersion").get<uint64_t>() + 1;
			const auto invalid = nlohmann::ordered_json::to_cbor(data);
			const auto stale = bytes.substr(0, 4) + std::string(invalid.begin(), invalid.end());
			if (Shader::DecodeCache(stale, source, Shader::pbr)) throw std::runtime_error("Ignored the library or compiler version");
			using Milliseconds = std::chrono::duration<double, std::milli>;
			std::printf("PASS built-in shader cache validation and recovery, PBR cold %.2f ms, warm %.2f ms\n",
				Milliseconds(compile).count(), Milliseconds(read).count());
		}
		catch (...)
		{
			cleanup();
			throw;
		}
		cleanup();
	}

	void TestShaderEntry(std::string source, const std::string& kind)
	{
		const auto pragma = source.find("#pragma " + kind);
		const auto name = source.find(' ', pragma + 8) + 1;
		source.replace(name, source.find('\n', name) - name, "MissingEntry");
		const auto line = std::count(source.begin(), source.begin() + pragma, '\n') + 1;
		const std::string path = "Assets/Entry.shader";
		try
		{
			ShaderCompiler::Compile(source, path);
			throw std::runtime_error("Shader accepted a missing " + kind + " entry");
		}
		catch (const ShaderProblem& problem)
		{
			const auto issues = ShaderAuthoring::Diagnostics(path, problem.what());
			if (issues.empty() || issues.front().path != path || issues.front().line != line ||
				!issues.front().message.contains("MissingEntry"))
			{
				throw std::runtime_error("Incorrect location for #pragma " + kind + ". " + problem.what());
			}
		}
	}

	void TestShaderAuthoring()
	{
		using namespace ShaderAuthoring;
		TestShaderEntry(InEngineShaders::surfaceTemplate, "surface");
		TestShaderEntry(InEngineShaders::waterTemplate, "deform");
		TestShaderEntry(InEngineShaders::generatorTemplate, "generate");
		const auto lights = Complete("", "GetLight");
		const auto hasSignature = [&](const char* signature)
		{
			return std::ranges::any_of(lights, [&](const Suggestion& item)
			{
				return item.text == "GetLight" && item.label == signature;
			});
		};
		if (!hasSignature("Light GetLight(int index, float3 position)") ||
			!hasSignature("LightSample GetLight(int index, LightingContext context)"))
		{
			throw std::runtime_error("Shader completion lost an overload or offered a label as code");
		}
		const auto fields = Complete("LightSample key = GetLight(0, context);\nfloat facing = key.", "shadow");
		if (fields.size() != 1 || fields.front().label != "float shadowVisibility" ||
			fields.front().text != "shadowVisibility" || !Complete("untyped.", "shadow").empty())
		{
			throw std::runtime_error("Shader completion did not resolve LightSample members by type");
		}
		const auto snippets = Complete("\t\t", "ls");
		if (snippets.size() < 6) throw std::runtime_error("Missing HLSL editor snippets");
		for (const auto& snippet : snippets)
		{
			if (!snippet.label.starts_with("ls")) continue;
			auto source = InEngineShaders::surfaceTemplate;
			if (snippet.label.starts_with("lsWind"))
			{
				source.insert(source.find("float4 Shade"), snippet.text + "\n");
			}
			else if (snippet.label.starts_with("lsFog"))
			{
				source = InEngineShaders::fullscreenTemplate;
				source.insert(source.find("return float4(lerp"), snippet.text + "\n");
			}
			else
			{
				const bool generator = snippet.label.starts_with("lsChecker");
				if (generator) source = InEngineShaders::generatorTemplate;
				const auto first = source.find(generator ? "float radius" : "float3 lighting");
				const auto end = source.find("\n\t}", first);
				if (snippet.label.starts_with("lsLights") && !snippet.text.contains("\n\t\tfor ("))
				{
					throw std::runtime_error("HLSL snippet lost the indentation of the insertion line");
				}
				source.replace(first, end - first, snippet.text);
			}
			ShaderCompiler::Compile(source, "Snippet.shader");
		}
		const auto issues = Diagnostics("Assets/Hill.shader",
			"Assets/Hill.shader:8: error: Missing Properties\n.\\Shared\\Hill.hlsli:35:12: note: Expanded here\n");
		if (issues.size() != 2 || issues.front().column != 1 || issues.front().line != 8 ||
			issues.front().severity != "error" || issues.back().path != "Assets/Shared/Hill.hlsli" ||
			issues.back().line != 35 || issues.back().column != 12 || issues.back().message != "Expanded here")
		{
			throw std::runtime_error("Incorrect HLSL compiler diagnostic locations");
		}
		puts("PASS HLSL library completions, typed members, editor snippets and diagnostic parsing");
	}

	void TestShaderIncludes()
	{
		namespace fs = std::filesystem;
		const auto folder = fs::path("Assets") / LS_UUID::Generate();
		const auto shared = folder / "Shared";
		const auto include = shared / "Wind.hlsli";
		const auto phase = shared / "Phase.hlsli";
		const auto sourceFile = folder / "Foliage.shader";
		ResourceShader resource(LS_UUID::Generate());
		auto& pool = ResourceProperties::Instance()->resources;
		const auto cacheFolder = fs::path(PROJECT_SHADERS);
		const bool createdProject = fs::create_directory(cacheFolder.parent_path());
		const bool createdCache = fs::create_directory(cacheFolder);
		const bool createdRoot = fs::create_directory("Assets");
		if (!fs::create_directory(folder)) throw std::runtime_error("Shader test folder already exists");
		auto cleanup = [&]
		{
			std::error_code error;
			pool.erase(resource.GetUUID());
			fs::remove(cacheFolder / (resource.GetUUID() + ".lssbin"), error);
			if (createdCache) fs::remove(cacheFolder, error);
			if (createdProject) fs::remove(cacheFolder.parent_path(), error);
			fs::remove(sourceFile, error);
			fs::remove(include, error);
			fs::remove(phase, error);
			fs::remove(shared, error);
			fs::remove(folder, error);
			if (createdRoot) fs::remove("Assets", error);
		};
		try
		{
			fs::create_directory(shared);
			GameFiles::Write(phase, "float Phase(float time) { return sin(time); }");
			GameFiles::Write(include, "#include \"Phase.hlsli\"\nvoid Wind(inout SurfaceVertex vertex, float time) { vertex.position.x += Phase(time); }");
			auto source = InEngineShaders::surfaceTemplate;
			source.insert(source.find("float4 tint;"), R"(
	#pragma deform Wind
	#include "Shared/Wind.hlsli"
	#pragma shadow CustomShadow
	void CustomShadow(SurfaceInput input)
	{
		clip(input.uv.x - 0.5);
	}
	)");
			const auto path = sourceFile.generic_string();
			const auto compiled = ShaderCompiler::Compile(source, path);
			const auto& shadow = compiled.passes.at(ShaderPass::Shadow);
			if (compiled.includes.size() != 2 || shadow.fragmentEntry != "CustomShadow" || shadow.vertex != compiled.program.vertex)
			{
				throw std::runtime_error("A pass override lost the shared deformation or shader include");
			}
			const auto cache = Shader::Encode(compiled, source, path);
			const auto package = Shader::Encode(compiled);
			if (!Shader::DecodeCache(cache, source, path)) throw std::runtime_error("Clean include invalidated the shader cache");
			if (Shader::DecodeCache(cache, source, "Assets/Foliage.shader")) throw std::runtime_error("Moved shader reused old includes");
			GameFiles::Write(phase, "broken");
			if (Shader::DecodeCache(cache, source, path)) throw std::runtime_error("Changed include reused a stale shader");
			const auto player = Shader::Decode(package);
			if (!player.includes.empty() || player.passes.at(ShaderPass::Shadow).fragment != shadow.fragment)
			{
				throw std::runtime_error("Packaged shader depends on editor source or lost its pass override");
			}
			// A newly added include is absent from the last successful shader. Repairing
			// that include alone must make the edited shader work without another save.
			resource.SetAssetsFile(path);
			pool.emplace(resource.GetUUID(), &resource);
			GameFiles::Write(sourceFile, InEngineShaders::newShaderTextFile);
			if (ShaderManager::ImportToProject(&resource)) throw std::runtime_error(resource.Problem());
			auto* working = resource.GetShader();
			const auto revision = working->Revision();
			GameFiles::Write(sourceFile, source);
			if (!ShaderManager::ImportToProject(&resource) || resource.Problem().empty() ||
				resource.GetShader() != working || working->Revision() != revision)
			{
				throw std::runtime_error("A broken include replaced the working shader");
			}
			const auto issues = ShaderAuthoring::Diagnostics(path, resource.Problem());
			if (!ShaderManager::FailedInclude(resource, phase.generic_string()) ||
				!std::ranges::any_of(issues, [&](const auto& issue)
				{
					return issue.path == phase.generic_string() && issue.line == 1 && issue.severity == "error";
				}))
			{
				throw std::runtime_error("Missing link to nested include in compiler diagnostics. " + resource.Problem());
			}
			const auto modified = fs::last_write_time(phase);
			GameFiles::Write(phase, "float Phase(float time) { return cos(time); }");
			fs::last_write_time(phase, modified + std::chrono::seconds(2));
			ShaderManager::RefreshIncludes();
			if (!resource.Problem().empty() || ShaderManager::FailedInclude(resource, phase.generic_string()) ||
				working->Revision() <= revision || !working->HasPass(ShaderPass::Shadow))
			{
				throw std::runtime_error("Fixing a transitive include did not retry the failed shader. " + resource.Problem());
			}
			Material material("Test", resource.GetUUID());
			if (material.GetShader() != working || ShaderManager::IsGenerator(resource))
				throw std::runtime_error("A surface was classified as a texture generator");
			auto generator = InEngineShaders::generatorTemplate;
			generator.insert(generator.find("float4 Generate"), "#include \"Shared/Phase.hlsli\"\n");
			generator.insert(generator.find("float radius"), "parameter += Phase(time);\n");
			GameFiles::Write(phase, "float gain; float Phase(float time) { return time * gain; }");
			try
			{
				ShaderCompiler::Compile(generator, path);
				throw std::runtime_error("Accepted a generator uniform in an include");
			}
			catch (const ShaderProblem& problem)
			{
				if (!std::string(problem.what()).contains("extra uniforms") ||
					!std::ranges::contains(problem.includes, phase.generic_string()))
				{
					throw std::runtime_error("Reflection lost its include dependency. " + std::string(problem.what()));
				}
			}
			GameFiles::Write(sourceFile, InEngineShaders::generatorTemplate);
			if (ShaderManager::ImportToProject(&resource) || !ShaderManager::IsGenerator(resource) ||
				material.GetShader() || material.Problem().empty())
			{
				throw std::runtime_error("Material kept a graphics pass after reloading as a generator");
			}
			resource.CleanInstance();
			if (!ShaderManager::IsGenerator(resource) || resource.GetShader())
				throw std::runtime_error("Generator lookup lost the stage or loaded an unused asset");
		}
		catch (...)
		{
			cleanup();
			throw;
		}
		cleanup();
	}

	void TestShaderPassOverrides()
	{
		for (const auto* pass : {"depth", "shadow"})
		{
			auto invalid = InEngineShaders::newShaderTextFile;
			invalid.insert(invalid.find("ENDHLSL"), std::string("#pragma ") + pass + " frag\n");
			try
			{
				ShaderCompiler::Compile(invalid, "ColorInDepth.shader");
				throw std::runtime_error("Accepted a color output in a depth-only pass");
			}
			catch (const ShaderProblem& problem)
			{
				if (!std::string(problem.what()).contains("Remove SV_Target")) throw;
			}
		}
		const std::map<ShaderPass, std::string> overrides = {
			{ShaderPass::Depth, "DepthOnly"},
			{ShaderPass::Shadow, "CastShadow"},
			{ShaderPass::Motion, "Velocity"},
			{ShaderPass::Selection, "Mask"},
			{ShaderPass::Capture, "Normal"}
		};
		for (bool surface : {false, true})
		{
			auto source = surface ? InEngineShaders::surfaceTemplate : InEngineShaders::newShaderTextFile;
			std::string passes = R"(
	#pragma lighting
	#pragma depth DepthOnly
	#pragma shadow CastShadow
	#pragma motion Velocity
	#pragma selection Mask
	#pragma capture Normal
	void DepthOnly(TestInput input) { clip(input.uv.x - 0.5); }
	float CastShadow(TestInput input) : SV_Depth { return input.position.z; }
	float4 Velocity(TestInput input) : SV_Target { return float4(input.uv, 0, 1); }
	float4 Mask(TestInput input) : SV_Target { return SelectionMask(input.position.z); }
	float4 Normal(TestInput input) : SV_Target { return CaptureMask(float3(0, 0, 1), 1); }
	)";
			passes.insert(0, surface ? "#define TestInput SurfaceInput\n" : "#define TestInput Varyings\n");
			source.insert(source.find("ENDHLSL"), passes);
			const auto compiled = ShaderCompiler::Compile(source, "Overrides.shader");
			const auto package = Shader::Decode(Shader::Encode(compiled));
			if (package.passes.contains(ShaderPass::Instanced) != surface)
			{
				throw std::runtime_error("Pass overrides changed instancing eligibility");
			}
			for (const auto& [role, function] : overrides)
			{
				const auto& program = package.passes.at(role);
				if (program.instanced || program.vertex != package.program.vertex || program.fragmentEntry != function)
				{
					throw std::runtime_error("Lost a custom shader pass " + function);
				}
			}
		}
	}

	void TestGenerator()
	{
		const auto example = ShaderCompiler::Compile(InEngineShaders::generatorTemplate, "Generator.shader");
		if (example.program.generator.empty() || !example.program.vertex.empty() || !example.program.fragment.empty() ||
			!example.passes.empty())
		{
			throw std::runtime_error("Expected a compute-only texture generator");
		}
		const std::string source = R"(Shader "Test/Generator"
{
	HLSLPROGRAM
	#pragma generate Pixel
	float4 Pixel(float2 uv, float time, float parameter)
	{
		return float4(uv, time, parameter);
	}
	ENDHLSL
}
)";
		const auto compiled = ShaderCompiler::Compile(source, "Generator.shader");
		Shader shader(Shader::Decode(Shader::Encode(compiled)), "Test/Generator");
		if (!shader.IsGenerator() || shader.PassHandle(ShaderPass::Forward) ||
			shader.Program().generator != compiled.program.generator)
		{
			throw std::runtime_error("Generator did not survive the player package");
		}
		auto extra = source;
		extra.insert(extra.find("float4 Pixel"), "float scale;\n");
		extra.insert(extra.find("return float4"), "uv *= scale;\n");
		bool rejected = false;
		try
		{
			ShaderCompiler::Compile(extra, "Invalid.shader");
		}
		catch (const std::exception& e)
		{
			if (!std::string(e.what()).contains("extra uniforms")) throw;
			rejected = true;
		}
		if (!rejected) throw std::runtime_error("Generator accepted a custom uniform block");

		// Incomplete workgroups on both axes exercise the generated bounds check.
		const int width = 13, height = 9;
		const auto target = Graphics::CreateGeneratedTarget(width, height);
		for (const float time : {.25f, .75f})
		{
			const auto frame = ShaderFrame();
			bool generated = Graphics::GenerateTexture(shader.Handle(), target, time, 1 - time);
			Graphics::Present(frame, nullptr);
			if (!generated) throw std::runtime_error("Cannot dispatch a texture generator");
			const auto pixels = Graphics::Test::Rgba(target);
			for (int y = 0; y < height; ++y)
			{
				for (int x = 0; x < width; ++x)
				{
					const auto pixel = pixels.at(y * width + x);
					const float expected[] = {(x + .5f) / width, (y + .5f) / height, time, 1 - time};
					for (int c = 0; c < 4; ++c)
					{
						const auto channel = (pixel >> (c * 8)) & 255;
						if (std::abs(float(channel) - expected[c] * 255) > 1)
							throw std::runtime_error("Generator output does not match pixel centers, time or parameter");
					}
				}
			}
		}
		Graphics::Destroy(target);
		puts("PASS Vulkan compute generator, partial workgroups, parameters and repeated dispatch");
	}

	void TestWaterShader()
	{
		const auto shader = ShaderCompiler::Compile(InEngineShaders::waterTemplate, "Water.shader");
		const auto player = Shader::Decode(Shader::Encode(shader));
		if (player.state.blend != Graphics::BlendMode::Alpha || player.state.depthWrite ||
			player.state.cull != Graphics::CullMode::Off || !player.program.usesView || !player.program.usesObject)
		{
			throw std::runtime_error("Water template lost transparent state or lighting inputs");
		}
		for (auto pass : {ShaderPass::Depth, ShaderPass::Motion, ShaderPass::Selection, ShaderPass::Capture})
		{
			const auto& program = player.passes.at(pass);
			if (program.vertex != player.program.vertex ||
				!std::ranges::contains(program.uniforms, "waveHeight", &Graphics::Uniform::name))
			{
				throw std::runtime_error("Water template lost a shared wave deformation");
			}
		}
	}

	void TestFullscreenShader()
	{
		const auto shader = ShaderCompiler::Compile(InEngineShaders::fullscreenTemplate, "Fullscreen.shader");
		const auto compiled = Shader::Decode(Shader::Encode(shader));
		const auto& program = compiled.program;
		if (!compiled.passes.empty() || program.usesObject || program.usesView || program.inputs[0] == Graphics::unused ||
			std::ranges::count(program.inputs, Graphics::unused) != 5 || program.textures.size() != 2 ||
			compiled.state.cull != Graphics::CullMode::Off || compiled.state.depthWrite)
		{
			throw std::runtime_error("Fullscreen template does not match the camera triangle");
		}
		for (const auto* name : {"source", "sceneDepth"})
		{
			const auto texture = std::ranges::find(program.textures, name, &Graphics::TextureField::name);
			if (texture == program.textures.end() || texture->sampler == Graphics::unused)
			{
				throw std::runtime_error("Fullscreen template lost a camera input");
			}
		}
		auto fog = InEngineShaders::fullscreenTemplate;
		fog.insert(fog.find("Texture2D source;"), "Texture2D normals;\nSamplerState sampler_normals;\n");
		fog.insert(fog.find("return float4(lerp(pixel"), R"(
		float3 normalWS = SampleSceneNormal(normals, sampler_normals, input.uv);
		float depth = SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv);
		graded = ApplyFog(graded, abs(normalWS), LinearEyeDepth(depth), 0.01);
		)");
		const auto effect = ShaderCompiler::Compile(fog, "Fog.shader");
		if (!effect.program.usesView || effect.program.usesObject ||
			!std::ranges::contains(effect.program.textures, "normals", &Graphics::TextureField::name))
		{
			throw std::runtime_error("Fog helper lost its explicit normal input or camera projection");
		}
	}

	void TestIntegerTexture()
	{
		auto source = InEngineShaders::newShaderTextFile;
		source.insert(source.find("Texture2D albedo"), "Texture2D<uint4> indices;\n");
		source.insert(source.find("return surface;"), "surface *= float4(indices.Load(int3(0, 0, 0)));\n");
		try
		{
			ShaderCompiler::Compile(source, "IntegerTexture.shader");
		}
		catch (const std::exception& e)
		{
			if (std::string(e.what()).contains("must sample floating-point")) return;
			throw;
		}
		throw std::runtime_error("Accepted integer texture access to a normalized material texture");
	}
}

void TestFullscreenEffect(Graphics::Handle target)
{
	ResourceShader resource(LS_UUID::Generate());
	auto compiled = ShaderCompiler::Compile(InEngineShaders::fullscreenTemplate, "Fullscreen.shader");
	resource.SetShader(std::make_unique<Shader>(Shader::Decode(Shader::Encode(compiled)), resource.GetUUID()));
	auto& pool = ResourceProperties::Instance()->resources;
	const Graphics::VertexData vertices[] = {{{-1, -1, .25f}}, {{3, -1, .25f}}, {{-1, 3, .25f}}};
	const auto triangle = Graphics::CreateMesh(vertices, 3, nullptr, 0);
	pool.emplace(resource.GetUUID(), &resource);
	auto cleanup = [&]
	{
		pool.erase(resource.GetUUID());
		Graphics::Destroy(triangle);
	};
	try
	{
		auto effect = std::make_shared<Material>("Grade", resource.GetUUID());
		effect->Set("tint", float4(1, 1, 0, 1));
		auto identity = std::make_shared<Material>("Identity", resource.GetUUID());
		identity->Set("tint", float4(1, 1, 1, 1));
		const std::shared_ptr<Material> effects[] = {identity, identity, effect};
		Graphics::ViewData view{};
		Graphics::ObjectData object{};
		for (int i = 0; i < 16; i += 5)
		{
			view.viewProjection[i] = 1;
			object.objectToWorld[i] = 1;
		}
		auto render = [&](float depthMix)
		{
			effect->Set("depthMix", depthMix);
			const auto frame = ShaderFrame();
			Graphics::BeginTarget(target);
			Graphics::BeginLayer(16, 16);
			// A magenta foreground on the lower half and a cyan background expose upside-down UVs.
			const float cyan[] = {0, 1, 1, 1};
			Graphics::Viewport(0, 0, 16, 16, cyan, true);
			Graphics::Viewport(0, 8, 16, 8, nullptr, false);
			Graphics::SetView(view);
			Graphics::DrawOptions options;
			options.state.cull = Graphics::CullMode::Off;
			options.writeAlpha = true;
			const auto solid = ShaderManager::Find(Shader::error)->Handle();
			Graphics::Draw(triangle, solid, options, Graphics::BindMaterial(solid, {}, {}), &object);
			const float crop[] = {0, 0, 1, 1};
			Graphics::EndLayer(0, 0, 96, 96, crop, true, 0, false, false, {}, effects, &view);
			Graphics::EndTarget();
			Graphics::Present(frame, nullptr);
			return Graphics::Test::Rgba(target);
		};
		const auto color = render(0);
		if (color.at(24 * 96 + 48) != 0xff0000ff || color.at(72 * 96 + 48) != 0xff00ff00)
			throw std::runtime_error("Fullscreen post material lost scene color, UV orientation or tint");
		const auto depth = render(1);
		const auto nearPixel = depth.at(24 * 96 + 48);
		for (int channel = 0; channel < 3; ++channel)
		{
			const int value = (nearPixel >> (8 * channel)) & 255;
			if (std::abs(value - 137) > 1 || depth.at(72 * 96 + 48) != 0xffffffff)
				throw std::runtime_error("Fullscreen post material lost scene depth");
		}
	}
	catch (...)
	{
		cleanup();
		throw;
	}
	cleanup();
	puts("PASS fullscreen material color, depth, UV orientation and editable tint");
}

void TestShaderLibrary()
{
	const auto explicitShader = ShaderCompiler::Compile(InEngineShaders::newShaderTextFile, "Explicit.shader");
	if (!explicitShader.passes.empty()) throw std::runtime_error("Generated unexpected passes for an explicit shader");
	const auto surface = ShaderCompiler::Compile(InEngineShaders::surfaceTemplate, "Surface.shader");
	if (surface.passes.size() != 5 || surface.passes.contains(ShaderPass::Shadow) ||
		std::ranges::contains(surface.program.inputs, Graphics::unused))
	{
		throw std::runtime_error("Incomplete surface shader inputs or generated passes");
	}
	const auto player = Shader::Decode(Shader::Encode(surface));
	for (const auto& [role, pass] : surface.passes)
	{
		const auto& loaded = player.passes.at(role);
		const bool instanced = role == ShaderPass::Instanced;
		if (loaded.fragment != pass.fragment || loaded.vertex != pass.vertex || loaded.instanced != instanced ||
			(!instanced && loaded.vertex != surface.program.vertex) ||
			loaded.textures.size() != 1 || loaded.textures.front().name != "albedo")
		{
			throw std::runtime_error("Generated pass lost its deformation or alpha coverage");
		}
	}
	TestBuiltinCache();
	TestShaderAuthoring();
	TestShaderIncludes();
	TestFullscreenShader();
	TestWaterShader();
	TestShaderPassOverrides();
	TestGenerator();
	TestIntegerTexture();
	TestSurfacePasses();
	TestShaderInstances();
	puts("PASS Surface and explicit shaders, shared coverage, custom shadows, include dependencies and package round trip");
}

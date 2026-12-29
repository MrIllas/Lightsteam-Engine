#include "ShaderAuthoring.h"
#include "ImGuiColorTextEditUtilities.h"
#include "BaseShaders.h"
#include "ProjectCatalog.h"
#include "ShaderManager.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <map>
#include <sstream>

namespace
{
	using ShaderAuthoring::Suggestion;
	using Fields = std::map<std::string, std::vector<Suggestion>, std::less<>>;

	struct Snippet
	{
		const char* name;
		const char* placement;
		const char* code;
	};

	const Snippet snippets[] = {
		{"lsLights", "Surface Shade after clip, replaces lighting and return", R"(float3 lighting = GetIndirectDiffuse(context);
for (int i = 0; i < GetLightCount(context); i++)
{
	LightSample light = GetLight(i, context);
	lighting += light.color * saturate(dot(context.normalWS, light.direction));
}
return float4(base.rgb * lighting, base.a);)"},
		{"lsPBR", "Surface Shade after clip, replaces lighting and return", R"(PBRSurface surface;
surface.albedo = base.rgb;
surface.metallic = 0;
surface.roughness = 0.5;
surface.occlusion = 1;
surface.emission = 0;
return float4(ShadePBR(context, surface), base.a);)"},
		{"lsLayers", "Surface Shade after clip, replaces lighting and return", R"(PBRSurface surface = (PBRSurface)0;
surface.albedo = base.rgb;
surface.roughness = 0.45;
surface.occlusion = 1;
PBRLayers layers = DefaultPBRLayers(input.tangentWS);
layers.coat = 0.7;
return float4(ShadeLayeredPBR(context, surface, layers), base.a);)"},
		{"lsBands", "Surface Shade after clip, replaces lighting and return",
			"return float4(ShadeBands(context, base.rgb, 3, 0.15, 0.4), base.a);"},
		{"lsWind", "Surface before Shade, one deformation per shader", R"(#pragma deform Wind
#pragma bounds 0.05
void Wind(inout SurfaceVertex vertex, float time)
{
	vertex.position.x += 0.05 * sin(time * 2 + vertex.position.z) * saturate(vertex.uv.y);
})"},
		{"lsFog", "Fullscreen frag before return, modifies graded", R"(float sceneZ = SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv);
graded = ApplyFog(graded, float3(0.65, 0.78, 0.88), LinearEyeDepth(sceneZ), 0.02);)"},
		{"lsChecker", "Render texture generator, replaces Generate body", R"(float2 cell = floor(uv * max(2, 8 + parameter));
float value = frac((cell.x + cell.y) * 0.5) * 2;
return float4(value.xxx, 1);)"}};

	std::string Indent(const Snippet& snippet, std::string_view before)
	{
		const auto line = before.substr(before.rfind('\n') + 1);
		const auto indent = line.substr(0, line.find_first_not_of(" \t"));
		std::string result;
		for (char c : std::string_view(snippet.code))
		{
			result += c;
			if (c == '\n') result += indent;
		}
		return result;
	}

	// Read public declarations once from the same include DXC sees. The library
	// keeps each public signature and struct member on its own line.
	struct Library
	{
		TextEditor::Language language;
		std::vector<Suggestion> functions;
		Fields fields;
		std::vector<std::string> words;

		Library()
		{
			if (const auto* base = TextEditor::LookupLanguage("HLSL")) language = *base;
			for (auto* type : {"SurfaceInput", "SurfaceVertex", "LightingContext", "LightSample", "PBRSurface", "PBRLayers", "Light"})
			{
				fields.try_emplace(type);
				language.identifiers.insert(type);
			}
			for (auto* word : {"_Time", "_ScreenParams", "_WorldSpaceCameraPos", "HLSLPROGRAM", "ENDHLSL", "Properties"})
			{
				language.identifiers.insert(word);
			}
			std::istringstream source(InEngineShaders::library);
			std::string line;
			auto type = fields.end();
			while (std::getline(source, line))
			{
				if (!line.empty() && line.back() == '\r') line.pop_back();
				if (line.starts_with("struct ")) type = fields.find(line.substr(7));
				if (line.starts_with("};")) type = fields.end();
				if (type != fields.end() && line.starts_with('\t'))
				{
					const auto declaration = line.substr(1, line.find_first_of(";:") - 1);
					std::istringstream parts(declaration);
					std::string fieldType, name;
					if (!(parts >> fieldType >> name) || fieldType == "nointerpolation") continue;
					if (type->first == "LightingContext" && fieldType != "float3" && fieldType != "float2") continue;
					type->second.push_back({name, fieldType + " " + name});
				}
				if (!line.ends_with(')') || !std::isalpha(static_cast<unsigned char>(line.front()))) continue;
				const auto first = line.find(' ') + 1;
				const auto name = line.substr(first, line.find('(') - first);
				if (!first || name.starts_with("LS_")) continue;
				functions.push_back({name, line});
			}
			std::ranges::sort(functions, {}, &Suggestion::text);
			for (const auto* list : {&language.keywords, &language.declarations, &language.identifiers})
			{
				words.insert(words.end(), list->begin(), list->end());
			}
			std::ranges::sort(words);
			words.erase(std::unique(words.begin(), words.end()), words.end());
			for (const auto& entry : functions) language.identifiers.insert(entry.text);
		}
	};

	const Library& Api()
	{
		static const Library library;
		return library;
	}

	bool Identifier(char c)
	{
		return c == '_' || std::isalnum(static_cast<unsigned char>(c));
	}

	std::string_view PreviousWord(std::string_view source)
	{
		const auto end = source.find_last_not_of(" \t\r\n") + 1;
		auto start = end;
		while (start && Identifier(source[start - 1])) --start;
		return source.substr(start, end - start);
	}

	// Resolve simple declarations such as "LightSample key". Do not guess
	// a type from a variable name, especially for custom vertex outputs.
	const std::vector<Suggestion>* Members(std::string_view source)
	{
		source.remove_suffix(1);
		const auto variable = PreviousWord(source);
		if (variable.empty()) return nullptr;
		source = source.substr(0, source.rfind(variable));
		while (true)
		{
			const auto i = source.rfind(variable);
			if (i == std::string_view::npos) return nullptr;
			const auto end = i + variable.size();
			const bool whole = i && std::isspace(static_cast<unsigned char>(source[i - 1])) &&
				(end == source.size() || !Identifier(source[end]));
			source = source.substr(0, i);
			if (!whole) continue;
			const auto type = PreviousWord(source);
			const auto found = Api().fields.find(type);
			if (found != Api().fields.end()) return &found->second;
			if (Api().language.declarations.contains(std::string(type))) return nullptr;
		}
	}

	std::string BeforeWord(const TextEditor& editor, TextEditor::DocPos pos)
	{
		// Avoid copying a large document on every keystroke. Normal completions
		// only need indentation. Member lookup also needs the declaration.
		auto prior = editor.GetSectionText({pos.line, 0}, pos);
		if (prior.ends_with('.')) return editor.GetSectionText({0, 0}, pos);
		return prior;
	}
}

std::vector<ShaderAuthoring::Suggestion> ShaderAuthoring::Complete(std::string_view beforeWord, std::string_view word)
{
	std::vector<Suggestion> result;
	if (beforeWord.ends_with('.'))
	{
		if (const auto* list = Members(beforeWord))
		{
			for (const auto& field : *list)
			{
				if (field.text.starts_with(word)) result.push_back(field);
			}
		}
		return result;
	}
	for (const auto& snippet : snippets)
	{
		if (!std::string_view(snippet.name).starts_with(word)) continue;
		result.push_back({Indent(snippet, beforeWord), std::string(snippet.name) + "   " + snippet.placement});
	}
	for (const auto& entry : Api().functions)
	{
		if (entry.text.starts_with(word)) result.push_back(entry);
	}
	for (const auto& entry : Api().words)
	{
		if (entry.starts_with(word)) result.push_back({entry, entry});
	}
	return result;
}

void ShaderAuthoring::Configure(TextEditor& editor)
{
	TextEditor::AutoCompleteConfig config;
	config.triggerCodePoints = ".";
	config.suggestionWidth = 72;
	config.callback = [&editor](TextEditor::AutoCompleteState& state)
	{
		state.suggestions.clear();
		state.labels.clear();
		for (auto& item : Complete(BeforeWord(editor, state.searchTermStart), state.searchTerm))
		{
			state.suggestions.push_back(std::move(item.text));
			state.labels.push_back(std::move(item.label));
		}
	};
	editor.SetLanguage(&Api().language);
	editor.SetAutoCompleteConfig(&config);
	editor.SetTextHoverCallback([&editor](TextEditor::PopupData& hover)
	{
		const auto word = editor.GetWord(hover.pos);
		bool found = false;
		for (const auto& item : Api().functions)
		{
			if (item.text != word) continue;
			ImGui::TextUnformatted(item.label.c_str());
			found = true;
		}
		const auto type = Api().fields.find(word);
		if (type != Api().fields.end())
		{
			for (const auto& field : type->second) ImGui::TextUnformatted(field.label.c_str());
			found = true;
		}
		if (!found) ImGui::CloseCurrentPopup();
	});
}

void ShaderAuthoring::DrawSnippets(TextEditor& editor)
{
	if (ImGui::SmallButton("Snippets")) ImGui::OpenPopup("ShaderSnippets");
	if (!ImGui::BeginPopup("ShaderSnippets")) return;
	ImGui::TextDisabled("Type ls and press Ctrl+Space, or replace the selection here.");
	for (const auto& snippet : snippets)
	{
		if (ImGui::Selectable(snippet.name))
		{
			const auto pos = editor.GetCurrentCursorSelection().start;
			editor.ReplaceTextInCurrentCursor(Indent(snippet, editor.GetSectionText({pos.line, 0}, pos)));
			editor.SetFocus();
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", snippet.code);
		ImGui::SameLine(105);
		ImGui::TextUnformatted(snippet.placement);
	}
	ImGui::EndPopup();
}

void ShaderAuthoring::DrawApi(std::string& filter)
{
	ImGui::InputTextWithHint("##shaderApi", "Filter Lightsteam.hlsl", &filter);
	ImGui::TextDisabled("Use #pragma surface Shade or add #pragma lighting to a vertex and fragment shader.");
	const auto show = [&](const std::string& label)
	{
		if (filter.empty() || !std::ranges::search(label, filter, [](unsigned char a, unsigned char b)
			{
				return std::tolower(a) == std::tolower(b);
			}).empty())
		{
			ImGui::TextUnformatted(label.c_str());
		}
	};
	show("float4 Shade(SurfaceInput input, LightingContext context)");
	show("void Wind(inout SurfaceVertex vertex, float time)  // #pragma deform Wind");
	show("#pragma bounds 0.05  // maximum displacement per axis in local units");
	show("float3 BlendDetailNormal(float3 base, float3 detail)");
	show("float FilterRoughness(float roughness, float3 normalWS)  // pixel stage");
	show("float4 Generate(float2 uv, float time, float parameter)  // #pragma generate Generate");
	show("Fullscreen     Texture2D source, Texture2D<float> sceneDepth, sampler_source, sampler_sceneDepth");
	for (const auto& [name, fields] : Api().fields)
	{
		std::string label = name + "    ";
		for (const auto& field : fields) label += field.label + "    ";
		show(label);
	}
	for (const auto& entry : Api().functions) show(entry.label);
}

namespace
{
	// DXC appends :line:column, while shader format and reflection errors
	// append only :line. Work backwards to preserve drive letters.
	bool Number(std::string_view& location, int& number)
	{
		const auto separator = location.rfind(':');
		if (separator == location.npos) return false;
		const auto end = location.data() + location.size();
		int value = 0;
		const auto parsed = std::from_chars(location.data() + separator + 1, end, value);
		if (parsed.ec != std::errc{} || parsed.ptr != end || value <= 0) return false;
		number = value;
		location = location.substr(0, separator);
		return true;
	}

	std::string DiagnosticPath(const std::string& path, std::string_view file)
	{
		if (file.empty()) return {};
		const auto root = Projects::FromUtf8(path);
		const auto source = Projects::FromUtf8(std::string(file)).lexically_normal();
		if (source == root.lexically_normal()) return path;
		if (source.has_root_path()) return {};
		const auto ext = source.extension();
		if (_wcsicmp(ext.c_str(), L".hlsl") && _wcsicmp(ext.c_str(), L".hlsli")) return {};
		auto target = Projects::Utf8((root.parent_path() / source).lexically_normal());
		std::ranges::replace(target, '\\', '/');
		return target;
	}
}

std::vector<ShaderAuthoring::Diagnostic> ShaderAuthoring::Diagnostics(const std::string& path, const std::string& problem)
{
	std::vector<Diagnostic> result;
	std::istringstream lines(problem);
	std::string text;
	while (std::getline(lines, text))
	{
		for (std::string_view category : {": error: ", ": fatal error: ", ": warning: ", ": note: "})
		{
			const auto at = text.find(category);
			if (at == text.npos) continue;
			std::string_view location(text.data(), at);
			Diagnostic item;
			if (!Number(location, item.line)) continue;
			const int last = item.line;
			if (Number(location, item.line)) item.column = last;
			try
			{
				item.path = DiagnosticPath(path, location);
			}
			catch (const std::filesystem::filesystem_error&)
			{
				// Malformed file labels remain available in the raw compiler output.
				break;
			}
			if (item.path.empty()) break;
			item.severity = category.substr(2, category.size() - 4);
			item.message = text.substr(at + category.size());
			result.push_back(std::move(item));
			break;
		}
	}
	return result;
}

void ShaderAuthoring::DrawPasses(ResourceShader& resource, bool dirty)
{
	const auto* shader = ShaderManager::ImportFromProject(&resource);
	if (!shader)
	{
		ImGui::TextDisabled("No compiled program. See Problems.");
		return;
	}
	if (dirty || !resource.Problem().empty()) ImGui::TextDisabled("Showing the last successful compile.");
	if (shader->IsGenerator())
	{
		ImGui::TextUnformatted("Generator   1 variant   8 x 8 threads");
		ImGui::TextUnformatted("Inputs   float2 uv, float time, float parameter    Output   RGBA8 Render Texture");
		return;
	}
	constexpr const char* names[] = {"Forward", "Depth", "Shadow", "Motion", "Selection", "Capture", "Instanced"};
	constexpr const char* attributes[] = {"POSITION", "NORMAL", "TEXCOORD0", "TANGENT", "COLOR0", "TEXCOORD1", "PREVIOUSPOSITION"};
	constexpr const char* types[] = {"float", "int", "uint", "float2", "float3", "float4", "float4x4"};
	std::vector<const Graphics::Program*> variants;
	for (size_t i = 0; i < std::size(names); ++i)
	{
		const auto pass = static_cast<ShaderPass>(i);
		if (!shader->HasPass(pass)) continue;
		const auto& program = shader->PassProgram(pass);
		if (std::ranges::contains(variants, &program))
		{
			ImGui::TextDisabled("Shadow uses the Depth program.");
			continue;
		}
		variants.push_back(&program);
		std::string inputs;
		for (size_t v = 0; v < program.inputs.size(); ++v)
		{
			if (program.inputs[v] != Graphics::unused) inputs += std::string("  ") + attributes[v];
		}
		if (program.usesView) inputs += "  View";
		if (program.usesObject) inputs += program.instanced ? "  Instances" : "  Object";
		for (const auto& texture : program.textures) inputs += "  " + texture.name;
		ImGui::PushID(static_cast<int>(i));
		if (ImGui::TreeNode("inputs", "%s    %s + %s    %s", names[i], program.vertexEntry.c_str(),
			program.fragmentEntry.c_str(), inputs.c_str()))
		{
			ImGui::Text("Material inputs   %u bytes", program.blockSize);
			for (const auto& field : program.uniforms)
			{
				ImGui::Text("%s %s", types[static_cast<size_t>(field.type)], field.name.c_str());
			}
			for (const auto& texture : program.textures)
			{
				ImGui::Text("Texture2D %s%s", texture.name.c_str(), texture.sampler == Graphics::unused ? "" : " + sampler");
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	ImGui::Text("%zu compiled variant(s), %zu project include(s)", variants.size(), shader->Includes().size());
	for (const auto& [path, content] : shader->Includes()) ImGui::TextUnformatted(path.c_str());
}

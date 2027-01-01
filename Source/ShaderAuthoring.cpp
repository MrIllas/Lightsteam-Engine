#include "ShaderAuthoring.h"
#include "Tools/ImGuiColorTextEditUtilities.h"
#include "RenderingPackage.h"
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
	using ShaderAuthoring::Definition;
	using Fields = std::map<std::string, std::vector<Suggestion>, std::less<>>;

	struct Snippet
	{
		const char* name;
		const char* placement;
		const char* path;
	};

	const Snippet snippets[] = {{"lsLights", "Surface Shade after clip, replaces lighting and return", "Templates/Snippets/Lights.hlsli"},
		{"lsPBR", "Surface Shade after clip, replaces lighting and return", "Templates/Snippets/PBR.hlsli"},
		{"lsLayers", "Surface Shade after clip, replaces lighting and return", "Templates/Snippets/Layers.hlsli"},
		{"lsBands", "Surface Shade after clip, replaces lighting and return", "Templates/Snippets/Bands.hlsli"},
		{"lsWind", "Surface before Shade, one deformation per shader", "Templates/Snippets/Wind.hlsli"},
		{"lsFog", "Fullscreen frag before return, modifies graded", "Templates/Snippets/Fog.hlsli"},
		{"lsChecker", "Render texture generator, replaces Generate body", "Templates/Snippets/Checker.hlsli"}};

	std::string Indent(const Snippet& snippet, std::string_view before)
	{
		const std::string_view line = before.substr(before.rfind('\n') + 1);
		const std::string_view indent = line.substr(0, line.find_first_not_of(" \t"));
		std::string result;
		for (char c : RenderingPackage::Read(snippet.path))
		{
			result += c;
			if (c == '\n')
				result += indent;
		}
		return result;
	}

	// Index signatures and member declarations from the installed modules used by DXC.
	struct Library
	{
		TextEditor::Language language;
		std::vector<Suggestion> functions;
		Fields fields;
		std::map<std::string, Definition, std::less<>> definitions;
		std::vector<std::string> words;

		Library()
		{
			if (const TextEditor::Language* base = TextEditor::LookupLanguage("HLSL"))
				language = *base;
			for (const char* type : {"SurfaceInput", "SurfaceVertex", "RaySurface", "LightingContext", "LightSample", "PBRSurface", "PBRLayers",
					 "CelSettings", "CelLighting"})
			{
				fields.try_emplace(type);
				language.identifiers.insert(type);
			}
			for (const char* word : {"_Time", "_ScreenParams", "_WorldSpaceCameraPos", "HLSLPROGRAM", "ENDHLSL", "Properties"})
			{
				language.identifiers.insert(word);
			}
			for (const std::pair<const std::string, std::string>& pathEntry : RenderingPackage::Files())
			{
				const std::string& path = pathEntry.first;
				const std::string& text = pathEntry.second;
				if (path.starts_with("ShaderLibrary/"))
					Index(std::string(RenderingPackage::root) + path, text);
			}
			std::ranges::sort(functions, {}, &Suggestion::text);
			for (const std::unordered_set<std::string>* list : {&language.keywords, &language.declarations, &language.identifiers})
			{
				words.insert(words.end(), list->begin(), list->end());
			}
			std::ranges::sort(words);
			words.erase(std::unique(words.begin(), words.end()), words.end());
			for (const ShaderAuthoring::Suggestion& entry : functions)
				language.identifiers.insert(entry.text);
		}

		void Index(const std::string& path, const std::string& text)
		{
			std::istringstream source(text);
			int number = 0;
			std::string line;
			std::map<std::string, std::vector<ShaderAuthoring::Suggestion>>::iterator type = fields.end();
			while (std::getline(source, line))
			{
				++number;
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				if (line.starts_with("struct "))
				{
					type = fields.find(line.substr(7));
					definitions.try_emplace(line.substr(7), path, number);
				}
				if (line.starts_with("};"))
					type = fields.end();
				if (type != fields.end() && line.starts_with('\t'))
				{
					const std::string declaration = line.substr(1, line.find_first_of(";:") - 1);
					std::istringstream parts(declaration);
					std::string fieldType, name;
					if (!(parts >> fieldType >> name) || fieldType == "nointerpolation")
						continue;
					if (type->first == "LightingContext" && fieldType != "float3" && fieldType != "float2")
						continue;
					type->second.push_back({name, fieldType + " " + name});
				}
				if (line.empty() || !std::isalpha(static_cast<unsigned char>(line.front())))
					continue;
				const size_t first = line.find(' ') + 1;
				const size_t paren = line.find('(');
				if (!first || paren == line.npos || paren <= first)
					continue;
				const std::string name = line.substr(first, paren - first);
				if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != name.npos)
					continue;
				const int start = number;
				while (line.ends_with(','))
				{
					std::string continuation;
					if (!std::getline(source, continuation))
						break;
					++number;
					if (continuation.ends_with('\r'))
						continuation.pop_back();
					const size_t content = continuation.find_first_not_of(" \t");
					if (content == continuation.npos)
						break;
					line += " " + continuation.substr(content);
				}
				if (!line.ends_with(')'))
					continue;
				definitions.try_emplace(name, path, start);
				if (name.starts_with("LS_") || path.ends_with("Inputs.hlsl"))
					continue;
				functions.push_back({name, line});
			}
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
		const size_t end = source.find_last_not_of(" \t\r\n") + 1;
		size_t start = end;
		while (start && Identifier(source[start - 1]))
			--start;
		return source.substr(start, end - start);
	}

	// Resolve simple declarations such as "LightSample key". Do not guess
	// a type from a variable name, especially for custom vertex outputs.
	const std::vector<Suggestion>* Members(std::string_view source)
	{
		source.remove_suffix(1);
		const std::string_view variable = PreviousWord(source);
		if (variable.empty())
			return nullptr;
		source = source.substr(0, source.rfind(variable));
		while (true)
		{
			const size_t i = source.rfind(variable);
			if (i == std::string_view::npos)
				return nullptr;
			const size_t end = i + variable.size();
			const bool whole =
				i && std::isspace(static_cast<unsigned char>(source[i - 1])) && (end == source.size() || !Identifier(source[end]));
			source = source.substr(0, i);
			if (!whole)
				continue;
			const std::string_view type = PreviousWord(source);
			const std::map<std::string, std::vector<ShaderAuthoring::Suggestion>>::const_iterator found = Api().fields.find(type);
			if (found != Api().fields.end())
				return &found->second;
			if (Api().language.declarations.contains(std::string(type)))
				return nullptr;
		}
	}

	std::string BeforeWord(const TextEditor& editor, TextEditor::DocPos pos)
	{
		// Avoid copying a large document on every keystroke. Normal completions
		// only need indentation. Member lookup also needs the declaration.
		std::string prior = editor.GetSectionText({pos.line, 0}, pos);
		if (prior.ends_with('.'))
			return editor.GetSectionText({0, 0}, pos);
		return prior;
	}
}

const ShaderAuthoring::Definition* ShaderAuthoring::FindDefinition(std::string_view word)
{
	const std::map<std::string, ShaderAuthoring::Definition, std::less<void>>& definitions = Api().definitions;
	const std::map<std::string, ShaderAuthoring::Definition>::const_iterator it = definitions.find(word);
	return it == definitions.end() ? nullptr : &it->second;
}

std::vector<ShaderAuthoring::Suggestion> ShaderAuthoring::Complete(std::string_view beforeWord, std::string_view word)
{
	std::vector<Suggestion> result;
	if (beforeWord.ends_with('['))
	{
		if (std::string_view("Toggle").starts_with(word))
			result.push_back({"Toggle", "[Toggle]   Float or Int"});
		for (const ShaderValues::Semantic& slot : ShaderValues::Semantics())
		{
			const std::string attribute = slot.Attribute();
			if (attribute.starts_with(word))
				result.push_back({attribute, "[" + attribute + "]   " + ShaderValues::TypeName(slot.type)});
		}
		return result;
	}
	const std::string_view line = beforeWord.substr(beforeWord.rfind('\n') + 1);
	if (line.ends_with("#pragma "))
	{
		for (std::string directive : {"surface", "mesh", "vertex", "fragment", "deform", "bounds", "raySurface", "feature", "lighting", "depth",
				 "shadow", "motion", "selection", "capture", "generate"})
		{
			if (directive.starts_with(word))
				result.push_back({directive, "#pragma " + directive});
		}
		return result;
	}
	if (line.contains("#pragma feature ") && !beforeWord.ends_with('.'))
	{
		for (std::string feature : ShaderFeatures::Names())
		{
			if (feature.starts_with(word))
				result.push_back({feature, "#pragma feature " + feature});
		}
		return result;
	}
	if (beforeWord.ends_with('.'))
	{
		if (const std::vector<ShaderAuthoring::Suggestion>* list = Members(beforeWord))
		{
			for (const ShaderAuthoring::Suggestion& field : *list)
			{
				if (field.text.starts_with(word))
					result.push_back(field);
			}
		}
		return result;
	}
	for (const Snippet& snippet : snippets)
	{
		if (!std::string_view(snippet.name).starts_with(word))
			continue;
		result.push_back({Indent(snippet, beforeWord), std::string(snippet.name) + "   " + snippet.placement});
	}
	for (const ShaderAuthoring::Suggestion& entry : Api().functions)
	{
		if (entry.text.starts_with(word))
			result.push_back(entry);
	}
	for (const std::string& entry : Api().words)
	{
		if (entry.starts_with(word))
			result.push_back({entry, entry});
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
		for (ShaderAuthoring::Suggestion& item : Complete(BeforeWord(editor, state.searchTermStart), state.searchTerm))
		{
			state.suggestions.push_back(std::move(item.text));
			state.labels.push_back(std::move(item.label));
		}
	};
	editor.SetLanguage(&Api().language);
	editor.SetAutoCompleteConfig(&config);
	editor.SetTextHoverCallback([&editor](TextEditor::PopupData& hover)
	{
		const std::string word = editor.GetWord(hover.pos);
		bool found = false;
		for (const ShaderAuthoring::Suggestion& item : Api().functions)
		{
			if (item.text != word)
				continue;
			ImGui::TextUnformatted(item.label.c_str());
			found = true;
		}
		const std::map<std::string, std::vector<ShaderAuthoring::Suggestion>>::const_iterator type = Api().fields.find(word);
		if (type != Api().fields.end())
		{
			for (const ShaderAuthoring::Suggestion& field : type->second)
				ImGui::TextUnformatted(field.label.c_str());
			found = true;
		}
		if (!found)
			ImGui::CloseCurrentPopup();
	});
}

void ShaderAuthoring::DrawSnippets(TextEditor& editor)
{
	if (ImGui::SmallButton("Snippets"))
		ImGui::OpenPopup("ShaderSnippets");
	if (!ImGui::BeginPopup("ShaderSnippets"))
		return;
	ImGui::TextDisabled("Type ls and press Ctrl+Space, or replace the selection here.");
	for (const Snippet& snippet : snippets)
	{
		if (ImGui::Selectable(snippet.name))
		{
			const TextEditor::DocPos pos = editor.GetCurrentCursorSelection().start;
			editor.ReplaceTextInCurrentCursor(Indent(snippet, editor.GetSectionText({pos.line, 0}, pos)));
			editor.SetFocus();
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", RenderingPackage::Read(snippet.path).c_str());
		ImGui::SameLine(105);
		ImGui::TextUnformatted(snippet.placement);
	}
	ImGui::EndPopup();
}

void ShaderAuthoring::DrawApi(std::string& filter)
{
	ImGui::InputTextWithHint("##shaderApi", "Filter Lightsteam.hlsl", &filter);
	ImGui::TextDisabled("Use #pragma surface or #pragma mesh to generate matching passes. Manual stages can use #pragma lighting.");
	const auto show = [&](const std::string& label)
	{
		if (filter.empty() ||
			!std::ranges::search(label, filter, [](unsigned char a, unsigned char b)
		{
			return std::tolower(a) == std::tolower(b);
		}).empty())
		{
			ImGui::TextUnformatted(label.c_str());
		}
	};
	show("float4 Shade(SurfaceInput input, LightingContext context)");
	show("Varyings vert(SurfaceVertex input, uint vertexID, float time)  // #pragma mesh + #pragma vertex vert");
	show("Varyings    float4 position : SV_Position    float3 world    float3 normal    float2 uv");
	show("float4 frag(Varyings input)  // #pragma mesh + #pragma fragment frag");
	show("void Hit(SurfaceVertex vertex, inout RaySurface surface)  // #pragma raySurface Hit");
	show("void Wind(inout SurfaceVertex vertex, float time)  // #pragma deform Wind");
	show("#pragma bounds 0.05  // maximum displacement per axis in local units");
	show("float4 Generate(float2 uv, float time, float parameter)  // #pragma generate Generate");
	show("Fullscreen     Texture2D source, Texture2D<float> sceneDepth, sampler_source, sampler_sceneDepth");
	for (const std::pair<const std::string, std::vector<ShaderAuthoring::Suggestion>>& nameEntry : Api().fields)
	{
		const std::string& name = nameEntry.first;
		const std::vector<ShaderAuthoring::Suggestion>& fields = nameEntry.second;
		std::string label = name + "    ";
		for (const ShaderAuthoring::Suggestion& field : fields)
			label += field.label + "    ";
		show(label);
	}
	for (const ShaderAuthoring::Suggestion& entry : Api().functions)
		show(entry.label);
}

namespace
{
	// DXC appends :line:column, while shader format and reflection errors
	// append only :line. Work backwards to preserve drive letters.
	bool Number(std::string_view& location, int& number)
	{
		const size_t separator = location.rfind(':');
		if (separator == location.npos)
			return false;
		const char* const end = location.data() + location.size();
		int value = 0;
		const std::from_chars_result parsed = std::from_chars(location.data() + separator + 1, end, value);
		if (parsed.ec != std::errc{} || parsed.ptr != end || value <= 0)
			return false;
		number = value;
		location = location.substr(0, separator);
		return true;
	}

	std::string DiagnosticPath(const std::string& path, std::string_view file)
	{
		if (file.empty())
			return {};
		const std::filesystem::path root = Projects::FromUtf8(path);
		const std::filesystem::path source = Projects::FromUtf8(std::string(file)).lexically_normal();
		if (source == root.lexically_normal())
			return path;
		if (source.has_root_path())
			return {};
		const std::filesystem::path ext = source.extension();
		if (_wcsicmp(ext.c_str(), L".hlsl") && _wcsicmp(ext.c_str(), L".hlsli"))
			return {};
		std::string target = Projects::Utf8((root.parent_path() / source).lexically_normal());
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
			const size_t at = text.find(category);
			if (at == text.npos)
				continue;
			std::string_view location(text.data(), at);
			Diagnostic item;
			if (!Number(location, item.line))
				continue;
			const int last = item.line;
			if (Number(location, item.line))
				item.column = last;
			try
			{
				item.path = DiagnosticPath(path, location);
			}
			catch (const std::filesystem::filesystem_error&)
			{
				// Malformed file labels remain available in the raw compiler output.
				break;
			}
			if (item.path.empty())
				break;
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
	const Shader* shader = ShaderManager::ImportFromProject(&resource);
	if (!shader)
	{
		ImGui::TextDisabled("No compiled program. See Problems.");
		return;
	}
	if (dirty || !resource.Problem().empty())
		ImGui::TextDisabled("Showing the last successful compile.");
	if (shader->IsGenerator())
	{
		ImGui::TextUnformatted("Generator   1 variant   8 x 8 threads");
		ImGui::TextUnformatted("Inputs   float2 uv, float time, float parameter    Output   RGBA8 Render Texture");
		return;
	}
	if (ImGui::TreeNode("Shader features and material roles"))
	{
		for (const std::string& feature : shader->Features().List())
			ImGui::BulletText("%s", feature.c_str());
		for (const ShaderProperty& property : shader->Properties())
		{
			if (property.semantic.empty())
				continue;
			ImGui::Text("%s   %s", property.semantic.c_str(), property.name.c_str());
		}
		ImGui::TreePop();
	}
	constexpr const char* names[] = {"Forward", "Depth", "Shadow", "Motion", "Selection", "Capture", "Instanced", "Ray surface"};
	static_assert(std::size(names) == size_t(ShaderPass::RaySurface) + 1);
	constexpr const char* attributes[] = {"POSITION", "NORMAL", "TEXCOORD0", "TANGENT", "COLOR0", "TEXCOORD1", "PREVIOUSPOSITION"};
	constexpr const char* types[] = {"float", "int", "uint", "float2", "float3", "float4", "float4x4"};
	std::vector<const Graphics::Program*> variants;
	for (size_t i = 0; i < std::size(names); ++i)
	{
		const ShaderPass pass = static_cast<ShaderPass>(i);
		if (!shader->HasPass(pass))
			continue;
		const Graphics::Program& program = shader->PassProgram(pass);
		if (std::ranges::contains(variants, &program))
		{
			ImGui::TextDisabled("Shadow uses the Depth program.");
			continue;
		}
		variants.push_back(&program);
		std::string inputs;
		for (size_t v = 0; v < program.inputs.size(); ++v)
		{
			if (program.inputs[v] != Graphics::unused)
				inputs += std::string("  ") + attributes[v];
		}
		if (program.usesView)
			inputs += "  View";
		if (program.usesObject)
			inputs += program.instanced ? "  Instances" : "  Object";
		for (const Graphics::TextureField& texture : program.textures)
			inputs += "  " + texture.name;
		ImGui::PushID(static_cast<int>(i));
		if (ImGui::TreeNode(
				"inputs", "%s    %s + %s    %s", names[i], program.vertexEntry.c_str(), program.fragmentEntry.c_str(), inputs.c_str()))
		{
			if (pass == ShaderPass::RaySurface)
				ImGui::TextDisabled("Updates geometry and material inputs for ray hits before tracing.");
			ImGui::Text("Material inputs   %u bytes", program.blockSize);
			for (const Graphics::Uniform& field : program.uniforms)
			{
				ImGui::Text("%s %s", types[static_cast<size_t>(field.type)], field.name.c_str());
			}
			for (const Graphics::TextureField& texture : program.textures)
			{
				ImGui::Text("Texture2D %s%s", texture.name.c_str(), texture.sampler == Graphics::unused ? "" : " + sampler");
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	ImGui::Text("%zu compiled variant(s), %zu project include(s)", variants.size(), shader->Includes().size());
	for (const std::pair<const std::string, std::string>& pathEntry : shader->Includes())
	{
		const std::string& path = pathEntry.first;
		ImGui::TextUnformatted(path.c_str());
	}
}

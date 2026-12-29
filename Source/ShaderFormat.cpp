#include "ShaderFormat.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace
{
	bool ParseFloat(const std::string& text, float& value)
	{
#ifdef __APPLE__
		// Xcode 16 libc++ has integer from_chars only. Shader numbers always use a decimal point.
		if (text.empty() || text.front() == '+' || text.find_first_not_of("0123456789+-.eE") != text.npos) return false;
		std::istringstream input(text);
		input.imbue(std::locale::classic());
		input >> std::noskipws >> value;
		return input && input.eof() && std::isfinite(value);
#else
		auto end = text.data() + text.size();
		auto parsed = std::from_chars(text.data(), end, value);
		return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value);
#endif
	}

	struct Token
	{
		enum class Kind
		{
			End,
			Word,
			Number,
			Text,
			Symbol
		};
		Kind kind = Kind::End;
		std::string text;
		int line = 1;
	};

	bool IsWord(char c)
	{
		return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
	}

	class Parser
	{
	public:
		Parser(const std::string& text, const std::string& path) : text(text), path(path)
		{
			Advance();
		}

		ShaderSource Parse()
		{
			if (text.find("#version") != text.npos)
			{
				Fail("GLSL shaders are not supported. Write HLSL code inside a Shader block. See Shaders in the documentation");
			}
			if (!IsNamed("Shader")) Fail("a shader file starts with Shader \"Name\"");
			Advance();
			source.name = Take(Token::Kind::Text, "the shader name in quotes");
			if (source.name.empty()) Fail("the shader name is empty");
			Expect("{");
			while (!IsSymbol("}"))
			{
				if (!IsNamed("HLSLPROGRAM")) hasMaterialSettings = true;
				ParseStatement();
			}
			Advance();
			if (token.kind != Token::Kind::End) Fail("unexpected '" + token.text + "' after the shader");
			if (!hasCode) Fail("missing HLSLPROGRAM block");
			if (!source.generatorEntry.empty() && hasMaterialSettings)
			{
				FailAt(source.codeLine, "a texture generator cannot declare Properties or render states");
			}
			return std::move(source);
		}

	private:
		[[noreturn]] void FailAt(int errorLine, const std::string& reason) const
		{
			throw std::runtime_error(path + ":" + std::to_string(errorLine) + ": error: " + reason);
		}
		[[noreturn]] void Fail(const std::string& reason) const { FailAt(token.line, reason); }

		bool IsNamed(const char* name) const { return token.kind == Token::Kind::Word && _stricmp(token.text.c_str(), name) == 0; }
		bool IsSymbol(const char* symbol) const { return token.kind == Token::Kind::Symbol && token.text == symbol; }

		void SkipSpace()
		{
			while (position < text.size())
			{
				if (text.compare(position, 2, "//") == 0)
				{
					position = std::min(text.find('\n', position), text.size());
				}
				else if (text.compare(position, 2, "/*") == 0)
				{
					const auto end = text.find("*/", position + 2);
					if (end == text.npos) FailAt(line, "unfinished comment");
					line += int(std::count(text.begin() + position, text.begin() + end, '\n'));
					position = end + 2;
				}
				else if (std::isspace(static_cast<unsigned char>(text[position])))
				{
					if (text[position] == '\n') ++line;
					++position;
				}
				else return;
			}
		}

		void Advance()
		{
			SkipSpace();
			token = {Token::Kind::End, "", line};
			if (position >= text.size()) return;
			const char first = text[position];
			const auto start = position;
			if (first == '"')
			{
				const auto end = text.find('"', position + 1);
				if (end == text.npos || text.find('\n', position) < end) Fail("unfinished text");
				token.kind = Token::Kind::Text;
				token.text = text.substr(position + 1, end - position - 1);
				position = end + 1;
				return;
			}
			const char next = position + 1 < text.size() ? text[position + 1] : 0;
			const bool signedNumber = (first == '-' || first == '+' || first == '.') && (std::isdigit(static_cast<unsigned char>(next)) || next == '.');
			if (std::isdigit(static_cast<unsigned char>(first)) || signedNumber)
			{
				token.kind = Token::Kind::Number;
				++position;
				while (position < text.size() && (IsWord(text[position]) || text[position] == '.' ||
					((text[position] == '-' || text[position] == '+') && (text[position - 1] == 'e' || text[position - 1] == 'E'))))
				{
					++position;
				}
			}
			else if (IsWord(first))
			{
				token.kind = Token::Kind::Word;
				while (position < text.size() && IsWord(text[position]))
				{
					++position;
				}
			}
			else
			{
				token.kind = Token::Kind::Symbol;
				++position;
			}
			token.text = text.substr(start, position - start);
			// The 2D property type starts with a digit.
			if (token.text == "2D") token.kind = Token::Kind::Word;
		}

		std::string Take(Token::Kind kind, const char* expected)
		{
			if (token.kind != kind) Fail(std::string("expected ") + expected + (token.kind == Token::Kind::End ? "" : " before '" + token.text + "'"));
			auto result = token.text;
			Advance();
			return result;
		}

		void Expect(const char* symbol)
		{
			if (!IsSymbol(symbol))
			{
				Fail(std::string("expected '") + symbol + "'" + (token.kind == Token::Kind::End ? " at the end of the file" : " before '" + token.text + "'"));
			}
			Advance();
		}

		float TakeNumber()
		{
			auto digits = token.text;
			if (token.kind != Token::Kind::Number) Fail("expected a number before '" + token.text + "'");
			if (digits.starts_with('+')) digits.erase(0, 1);
			if (digits.ends_with('f')) digits.pop_back();
			float value = 0;
			if (!ParseFloat(digits, value)) Fail("invalid number '" + token.text + "'");
			Advance();
			return value;
		}

		void ParseStatement()
		{
			if (IsNamed("Properties"))
			{
				Advance();
				Expect("{");
				while (!IsSymbol("}"))
				{
					ParseProperty();
				}
				Advance();
			}
			else if (IsNamed("Blend")) ParseBlend();
			else if (IsNamed("Cull")) ParseCull();
			else if (IsNamed("ZWrite")) ParseDepthWrite();
			else if (IsNamed("HLSLPROGRAM")) ParseCode();
			else if (IsNamed("SubShader") || IsNamed("Pass") || IsNamed("Tags") || IsNamed("LOD"))
			{
				Fail("'" + token.text + "' is not used. A Lightsteam shader has one pass, so put render states and HLSLPROGRAM directly inside Shader");
			}
			else if (IsNamed("CGPROGRAM") || IsNamed("GLSLPROGRAM")) Fail("use HLSLPROGRAM and ENDHLSL");
			else if (token.kind == Token::Kind::End) Fail("missing '}' at the end of the shader");
			else Fail("unknown statement '" + token.text + "'. Use Properties, Blend, Cull, ZWrite or HLSLPROGRAM");
		}

		void ParseProperty()
		{
			bool toggle = false;
			while (IsSymbol("["))
			{
				Advance();
				if (!IsNamed("Toggle")) Fail("unknown attribute '" + token.text + "'. Only [Toggle] is supported");
				toggle = true;
				Advance();
				Expect("]");
			}
			ShaderProperty property;
			const int start = token.line;
			property.name = Take(Token::Kind::Word, "a property name");
			if (std::ranges::contains(source.properties, property.name, &ShaderProperty::name)) FailAt(start, "duplicate property '" + property.name + "'");
			Expect("(");
			property.label = Take(Token::Kind::Text, "the property label in quotes");
			Expect(",");
			ParseType(property);
			Expect(")");
			Expect("=");
			ParseDefault(property);
			if (toggle)
			{
				if (property.type != PropertyType::Float && property.type != PropertyType::Int) FailAt(start, "[Toggle] needs a Float or Int property");
				property.type = PropertyType::Toggle;
			}
			source.properties.push_back(std::move(property));
		}

		void ParseType(ShaderProperty& property)
		{
			if (IsNamed("Float")) property.type = PropertyType::Float;
			else if (IsNamed("Int") || IsNamed("Integer")) property.type = PropertyType::Int;
			else if (IsNamed("Color")) property.type = PropertyType::Color;
			else if (IsNamed("Vector")) property.type = PropertyType::Vector;
			else if (IsNamed("2D")) property.type = PropertyType::Texture;
			else if (IsNamed("Range"))
			{
				property.type = PropertyType::Range;
				Advance();
				Expect("(");
				property.minimum = TakeNumber();
				Expect(",");
				property.maximum = TakeNumber();
				if (property.minimum >= property.maximum) Fail("the Range minimum must be less than its maximum");
				Expect(")");
				return;
			}
			else Fail("unknown property type '" + token.text + "'. Use Float, Range, Int, Color, Vector or 2D");
			Advance();
		}

		void ParseDefault(ShaderProperty& property)
		{
			const int start = token.line;
			switch (property.type)
			{
				case PropertyType::Texture:
				{
					auto name = Take(Token::Kind::Text, "a default texture in quotes");
					if (name.empty()) name = "white";
					if (name != "white" && name != "black" && name != "gray" && name != "bump")
					{
						FailAt(start, "unknown default texture '" + name + "'. Use white, black, gray or bump");
					}
					property.initial = TextureReference{name};
					// Unity files may end a texture default with an empty block.
					if (IsSymbol("{"))
					{
						Advance();
						Expect("}");
					}
					break;
				}
				case PropertyType::Color:
				case PropertyType::Vector:
				{
					float4 value(0, 0, 0, 1);
					Expect("(");
					for (int i = 0; i < 4; ++i)
					{
						if (i == 3 && IsSymbol(")")) break;
						if (i) Expect(",");
						value[i] = TakeNumber();
						if (i == 2 && IsSymbol(")")) break;
					}
					Expect(")");
					property.initial = value;
					break;
				}
				case PropertyType::Int:
				{
					const float value = TakeNumber();
					if (value != std::floor(value) || std::fabs(value) > 16777216) FailAt(start, "an Int default must be a whole number");
					property.initial = int(value);
					break;
				}
				default:
				{
					const float value = TakeNumber();
					if (property.type == PropertyType::Range && (value < property.minimum || value > property.maximum))
					{
						FailAt(start, "the default is outside its Range");
					}
					property.initial = value;
					break;
				}
			}
		}

		void ParseBlend()
		{
			using Graphics::BlendMode;
			const int start = token.line;
			Advance();
			auto first = Take(Token::Kind::Word, "a blend factor or Off");
			if (_stricmp(first.c_str(), "Off") == 0)
			{
				source.state.blend = BlendMode::Opaque;
				return;
			}
			if (_stricmp(first.c_str(), "Alpha") == 0)
				FailAt(start, "Blend Alpha is a material setting. In shader source use Blend SrcAlpha OneMinusSrcAlpha");
			if (token.kind != Token::Kind::Word || IsNamed("ZWrite") || IsNamed("Cull") ||
				IsNamed("HLSLPROGRAM") || IsNamed("Properties") || IsNamed("Blend"))
				FailAt(start, "Blend " + first + " needs a second blend factor. For alpha use Blend SrcAlpha OneMinusSrcAlpha");
			auto second = Take(Token::Kind::Word, "a second blend factor");
			struct Choice
			{
				const char *source, *destination;
				BlendMode mode;
			};
			for (auto& choice : {Choice{"SrcAlpha", "OneMinusSrcAlpha", BlendMode::Alpha}, Choice{"One", "OneMinusSrcAlpha", BlendMode::Premultiplied},
					Choice{"One", "One", BlendMode::Additive}, Choice{"SrcAlpha", "One", BlendMode::AlphaAdditive},
					Choice{"DstColor", "Zero", BlendMode::Multiply}, Choice{"One", "Zero", BlendMode::Opaque}})
			{
				if (_stricmp(first.c_str(), choice.source) || _stricmp(second.c_str(), choice.destination)) continue;
				source.state.blend = choice.mode;
				return;
			}
			FailAt(start, "unsupported blend '" + first + " " + second + "'. Use Off, SrcAlpha OneMinusSrcAlpha, One OneMinusSrcAlpha, One One, SrcAlpha One or DstColor Zero");
		}

		void ParseCull()
		{
			Advance();
			if (IsNamed("Off")) source.state.cull = Graphics::CullMode::Off;
			else if (IsNamed("Front")) source.state.cull = Graphics::CullMode::Front;
			else if (IsNamed("Back")) source.state.cull = Graphics::CullMode::Back;
			else Fail("use Cull Back, Cull Front or Cull Off");
			Advance();
		}

		void ParseDepthWrite()
		{
			Advance();
			if (!IsNamed("On") && !IsNamed("Off")) Fail("use ZWrite On or ZWrite Off");
			source.state.depthWrite = IsNamed("On");
			Advance();
		}

		void ParseCode()
		{
			if (hasCode) Fail("a shader has one HLSLPROGRAM block");
			hasCode = true;
			const auto end = text.find("ENDHLSL", position);
			if (end == text.npos) Fail("missing ENDHLSL");
			source.codeLine = line;
			source.code = text.substr(position, end - position);
			line += int(std::count(source.code.begin(), source.code.end(), '\n'));
			position = end + 7;
			ReadPragmas();
			Advance();
		}

		void ReadPragmas()
		{
			std::istringstream lines(source.code);
			std::string current;
			for (int number = source.codeLine; std::getline(lines, current); ++number)
			{
				std::istringstream words(current);
				std::string directive, kind, name;
				words >> directive >> kind;
				if (directive == "#" && kind == "pragma") words >> kind;
				else if (directive != "#pragma") continue;
				if (kind == "lighting")
				{
					source.extended = true;
					continue;
				}
				if (kind == "bounds")
				{
					if (source.boundsPadding) FailAt(number, "duplicate #pragma bounds");
					words >> name;
					float padding = 0;
					if (!ParseFloat(name, padding) || padding < 0)
						FailAt(number, "#pragma bounds needs a nonnegative maximum displacement in local units");
					source.boundsPadding = padding;
					continue;
				}
				std::string* entry = nullptr;
				if (kind == "surface")
				{
					entry = &source.surfaceEntry;
					source.surfaceLine = number;
				}
				else if (kind == "generate")
				{
					entry = &source.generatorEntry;
					source.generatorLine = number;
				}
				else if (kind == "deform")
				{
					entry = &source.deformEntry;
					source.deformLine = number;
				}
				else if (kind == "vertex") entry = &source.vertexEntry;
				else if (kind == "fragment") entry = &source.fragmentEntry;
				else if (kind == "depth") entry = &source.passEntries[ShaderPass::Depth];
				else if (kind == "shadow") entry = &source.passEntries[ShaderPass::Shadow];
				else if (kind == "motion") entry = &source.passEntries[ShaderPass::Motion];
				else if (kind == "selection") entry = &source.passEntries[ShaderPass::Selection];
				else if (kind == "capture") entry = &source.passEntries[ShaderPass::Capture];
				else FailAt(number, "unsupported #pragma '" + kind + "'. Use surface, deform, bounds, vertex, fragment, lighting, generate or a named pass");
				words >> name;
				if (name.empty() || std::isdigit(static_cast<unsigned char>(name.front())) || !std::ranges::all_of(name, IsWord))
				{
					FailAt(number, "#pragma " + kind + " needs a function name");
				}
				if (!entry->empty()) FailAt(number, "duplicate #pragma " + kind);
				*entry = name;
			}
			if (!source.generatorEntry.empty())
			{
				if (!source.surfaceEntry.empty() || !source.vertexEntry.empty() || !source.fragmentEntry.empty() ||
					!source.deformEntry.empty() || !source.passEntries.empty() || source.extended || source.boundsPadding)
				{
					FailAt(source.codeLine, "#pragma generate cannot be combined with graphics stages or lighting");
				}
				return;
			}
			if (!source.surfaceEntry.empty())
			{
				if (!source.vertexEntry.empty() || !source.fragmentEntry.empty())
				{
					FailAt(source.codeLine, "#pragma surface generates both stages. Remove the vertex and fragment pragmas");
				}
				source.extended = true;
				source.vertexEntry = "LS_Vertex";
				source.fragmentEntry = "LS_Fragment";
				return;
			}
			if (!source.deformEntry.empty()) FailAt(source.codeLine, "#pragma deform requires #pragma surface");
			if (source.vertexEntry.empty()) FailAt(source.codeLine, "missing '#pragma vertex' with the vertex function name");
			if (source.fragmentEntry.empty()) FailAt(source.codeLine, "missing '#pragma fragment' with the fragment function name");
		}

		const std::string& text;
		const std::string& path;
		size_t position = 0;
		int line = 1;
		Token token;
		ShaderSource source;
		bool hasCode = false;
		bool hasMaterialSettings = false;
	};
}

ShaderSource ShaderFormat::Parse(const std::string& text, const std::string& path)
{
	return Parser(text, path).Parse();
}

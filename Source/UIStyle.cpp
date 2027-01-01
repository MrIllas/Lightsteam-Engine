#include "UIStyle.h"
#include "Tools/NlohmannUtilities.h"
#include "GameObject.h"
#include "ModuleResources.h"
#include "GameConfig.h"
#include "GameTime.h"
#include "PlayerAPI.h"
#include <charconv>
#include <sstream>
#include <set>
#include <filesystem>

namespace UI
{
	static std::string Trim(std::string s)
	{
		size_t i = s.find_first_not_of(" \t\r\n");
		if (i == s.npos)
			return {};
		return s.substr(i, s.find_last_not_of(" \t\r\n") - i + 1);
	}
	std::string AssetText(const std::string& id)
	{
		Resource* r = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		if (!r || r->GetType() < RESOURCE_TYPE::UI_STYLE)
			return {};
		if (r->GetAssetsFile().empty())
			return GameFiles::Load(r->GetProjectFile());
		return GameFiles::Read(r->GetAssetsFile());
	}
	Sheet Parse(const std::string& source, std::vector<Declaration>* declarations)
	{
		Sheet result;
		std::string s = source;
		auto require = [](bool ok, const std::string& message)
		{
			if (!ok)
				throw std::runtime_error(message);
		};
		for (size_t i = 0; (i = s.find("/*", i)) != s.npos;)
		{
			size_t j = s.find("*/", i + 2);
			require(j != s.npos, "Unclosed comment");
			std::fill(s.begin() + i, s.begin() + j + 2, ' ');
			i = j + 2;
		}
		int min = 0, max = 100000;
		bool media = false;
		size_t pos = 0;
		while ((pos = s.find_first_not_of(" \r\n\t", pos)) != s.npos)
		{
			if (s[pos] == '}' && media)
			{
				media = false;
				min = 0;
				max = 100000;
				++pos;
				continue;
			}
			if (s.compare(pos, 7, "@import") == 0)
			{
				size_t end = s.find(';', pos);
				require(end != s.npos, "Expected ; after import");
				std::string file = Trim(s.substr(pos + 7, end - pos - 7));
				require(file.size() > 2 && file.front() == '"' && file.back() == '"', "Expected quoted import");
				result.imports.push_back(file.substr(1, file.size() - 2));
				pos = end + 1;
				continue;
			}
			size_t start = s.find('{', pos);
			require(start != s.npos, "Expected { after selector");
			std::string selector = Trim(s.substr(pos, start - pos));
			pos = start + 1;
			if (selector.starts_with("@media"))
			{
				size_t colon = selector.find(':');
				require(!media && colon != selector.npos, "Invalid media query");
				int value = std::stoi(selector.substr(colon + 1));
				if (selector.contains("min-width"))
					min = value;
				else if (selector.contains("max-width"))
					max = value;
				else
					throw std::runtime_error("Expected min-width or max-width");
				media = true;
				continue;
			}
			size_t end = s.find('}', pos);
			require(end != s.npos, "Missing closing brace");
			size_t offset = pos;
			std::istringstream decl(s.substr(pos, end - pos));
			pos = end + 1;
			std::string part;
			Rule r;
			r.minWidth = min;
			r.maxWidth = max;
			r.fields = Json::object();
			while (std::getline(decl, part, ';'))
			{
				size_t begin = offset;
				offset += part.size() + 1;
				if (Trim(part).empty())
					continue;
				size_t colon = part.find(':');
				require(colon != part.npos, "Expected property: value");
				std::string k = Trim(part.substr(0, colon)), v = Trim(part.substr(colon + 1));
				require(!v.empty(), "Missing value for " + k);
				if (declarations)
					declarations->push_back({selector, k, begin + part.find(v, colon + 1), v.size()});
				if (k.starts_with("--"))
				{
					result.variables[k] = v;
					continue;
				}
				static const std::map<std::string, std::string> names = {{"sound-click", "soundClick"}, {"sound-hover", "soundHover"},
					{"sound-select", "soundSelect"}, {"sound-change", "soundChange"}, {"sound-submit", "soundSubmit"},
					{"background", "background"}, {"background-color", "background"}, {"color", "color"}, {"font-size", "fontSize"},
					{"border-radius", "radius"}, {"border-color", "borderColor"}, {"border-width", "border"}, {"gap", "spacing"},
					{"padding", "padding"}, {"width", "width"}, {"height", "height"}, {"opacity", "opacity"}, {"scale", "scale"},
					{"rotation", "rotation"}, {"transition", "fade"}, {"fill", "fill"}, {"x", "x"}, {"y", "y"}};
				require(names.contains(k), "Unknown property " + k);
				bool variable = v.starts_with("var(--") && v.ends_with(")");
				if (!variable && !k.starts_with("sound-"))
				{
					if (k == "color" || k == "background-color" || k == "background" || k == "border-color")
					{
						require((v.size() == 7 || v.size() == 9) && v.front() == '#' &&
								v.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos,
							"Expected #RRGGBB or #RRGGBBAA for " + k);
					}
					else
					{
						char* suffix = nullptr;
						float number = strtof(v.c_str(), &suffix);
						require(suffix != v.c_str() && std::isfinite(number) && fabsf(number) <= 100000, "Invalid number for " + k);
						std::string unit = suffix;
						require(unit.empty() || unit == "px" || (k == "transition" && (unit == "s" || unit == "ms")) ||
								(k == "rotation" && unit == "deg"),
							"Unsupported unit for " + k);
						if (unit == "ms")
							v = std::to_string(number * .001f);
					}
				}
				r.fields[names.at(k)] = v;
			}
			std::istringstream selectors(selector);
			while (std::getline(selectors, part, ','))
			{
				r.path.clear();
				r.priority = 0;
				for (size_t i = 0; (i = part.find('>', i)) != part.npos; i += 3)
					part.replace(i, 1, " > ");
				std::istringstream words(part);
				std::string word;
				while (words >> word)
				{
					r.path.push_back(word);
					for (char c : word)
					{
						if (c == '#')
							r.priority += 100;
						if (c == '.' || c == ':')
							r.priority += 10;
					}
					if (isalpha((unsigned char)word[0]))
						++r.priority;
				}
				require(!r.path.empty(), "Empty selector");
				result.rules.push_back(r);
			}
		}
		require(!media, "Missing media closing brace");
		return result;
	}
	static bool Match(GameObject* node, const std::string& selector, std::string_view state)
	{
		ComponentUI* r = Part(node, UI_RECTTRANSFORM);
		if (!r)
			return false;
		for (size_t i = 0; i < selector.size();)
		{
			char c = selector[i];
			size_t j = selector.find_first_of("#.:", i + 1);
			size_t begin = i + (c == '#' || c == '.' || c == ':');
			std::string token = selector.substr(begin, j - begin);
			if (c == '#')
			{
				if (r->properties.value("id", "") != token)
					return false;
			}
			else if (c == '.')
			{
				if (!(" " + r->properties.value("classes", "") + " ").contains(" " + token + " "))
					return false;
			}
			else if (c == ':')
			{
				if (token != state)
					return false;
			}
			else if (token != "*" && !Part(node, Type(token)))
				return false;
			i = j;
		}
		return true;
	}
	static bool Matches(GameObject* n, const Rule& rule, std::string_view state)
	{
		bool direct = true;
		for (std::reverse_iterator<std::vector<std::string>::const_iterator> i = rule.path.rbegin(); i != rule.path.rend(); ++i)
		{
			if (*i == ">")
			{
				direct = true;
				continue;
			}
			while (n && !Match(n, *i, state))
			{
				if (direct)
					return false;
				n = n->parent;
			}
			if (!n)
				return false;
			n = n->parent;
			direct = false;
			state = {};
		}
		return true;
	}
	std::string Styles::Edit(const std::string& id, const std::string& text)
	{
		try
		{
			UI::Sheet next = Parse(text);
			next.id = id;
			sheets[id] = std::move(next);
			return {};
		}
		catch (const std::exception& e)
		{
			return e.what();
		}
	}
	const std::string& Styles::FindImport(const std::string& name)
	{
		if (revision != Resource::Changes())
		{
			revision = Resource::Changes();
			imports.clear();
		}
		std::pair<std::map<std::string, std::string>::iterator, bool> entryPair = imports.try_emplace(name);
		std::map<std::string, std::string>::iterator& entry = entryPair.first;
		bool& added = entryPair.second;
		if (!added)
		{
			return entry->second;
		}
		for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
		{
			const std::string& id = idEntry.first;
			Resource*& resource = idEntry.second;
			if (resource->GetType() != RESOURCE_TYPE::UI_STYLE)
			{
				continue;
			}
			const std::filesystem::path file = std::filesystem::path(resource->GetAssetsFile()).filename();
			if (id == name || file == name || resource->GetName() == name || resource->GetName() + ".lssui" == name)
			{
				entry->second = id;
				break;
			}
		}
		return entry->second;
	}
	void Styles::Collect(const std::string& id, std::vector<const Sheet*>& list, std::vector<std::string>& visited)
	{
		if (id.empty() || visited.size() > 128 || std::find(visited.begin(), visited.end(), id) != visited.end())
			return;
		visited.push_back(id);
		if (!sheets.contains(id))
		{
			try
			{
				std::string issue = Edit(id, AssetText(id));
				if (!issue.empty())
					sheets.try_emplace(id);
			}
			catch (const std::exception&)
			{
				return;
			}
		}
		UI::Sheet& sheet = sheets.at(id);
		for (std::string& name : sheet.imports)
		{
			Collect(FindImport(name), list, visited);
		}
		list.push_back(&sheet);
	}
	Json Styles::Resolve(GameObject* node, const std::vector<std::string>& sources, int width, std::string_view state)
	{
		ComponentUI* rect = Part(node, UI_RECTTRANSFORM);
		rect->inherited.clear();
		Json result = Json::object();
		std::vector<const Sheet*> list;
		std::vector<std::string> visited;
		for (const std::string& id : sources)
			Collect(id, list, visited);
		std::map<std::string, std::string> vars;
		for (const UI::Sheet* sheet : list)
		{
			for (const std::pair<const std::string, std::string>& kEntry : sheet->variables)
			{
				const std::string& k = kEntry.first;
				const std::string& v = kEntry.second;
				vars[k] = v;
			}
			std::map<std::string, int> priorities;
			for (const UI::Rule& r : sheet->rules)
			{
				if (width < r.minWidth || width > r.maxWidth || !Matches(node, r, state))
					continue;
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& kEntry : r.fields.items())
				{
					const std::string& k = kEntry.key();
					const nlohmann::ordered_json& raw = kEntry.value();
					if (priorities[k] > r.priority)
						continue;
					std::string v = raw.get<std::string>();
					if (v.starts_with("var(") && v.ends_with(")"))
						v = vars[v.substr(4, v.size() - 5)];
					if (v.empty())
						continue;
					if (k.starts_with("sound") || k == "color" || k == "background" || k == "borderColor")
						result[k] = v;
					else
					{
						char* tail = nullptr;
						float f = strtof(v.c_str(), &tail);
						if (tail == v.c_str() || !std::isfinite(f) || std::abs(f) > 100000)
							continue;
						result[k] = f;
					}
					priorities[k] = r.priority;
					Part(node, UI_RECTTRANSFORM)->inherited[k] = sheet->id;
				}
			}
		}
		for (CO_TYPE type : {UI_RECTTRANSFORM, UI_TEXT, UI_IMAGE, UI_SHAPE, UI_LAYOUTGROUP, UI_GRIDLAYOUTGROUP})
		{
			if (ComponentUI* c = Part(node, type))
			{
				for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : c->overrides.items())
				{
					const std::string& key = keyEntry.key();
					std::string property = key == "color" && type != UI_TEXT ? "background" : key;
					result[property] = c->properties.at(key);
					rect->inherited.erase(property);
				}
			}
		}
		return result;
	}
} // namespace UI

namespace UI
{
	void Styles::Override(ComponentUI& c, const Json& patch, bool reset)
	{
		nlohmann::ordered_json values = c.properties;
		Assign(values, patch);
		c.properties = std::move(values);
		static const std::set<std::string> keys = {
			"width", "height", "x", "y", "rotation", "fontSize", "color", "radius", "border", "borderColor", "padding", "spacing", "fill"};
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : patch.items())
		{
			const std::string& key = keyEntry.key();
			if (!keys.contains(key) && !key.starts_with("sound"))
				continue;
			if (reset)
				c.overrides.erase(key);
			else
				c.overrides[key] = true;
		}
	}
	static Json Blend(const Json& from, const Json& to, float t)
	{
		if (from.is_number() && to.is_number())
			return std::lerp(from.get<float>(), to.get<float>(), t);
		if (!from.is_string() || !to.is_string())
			return to;
		std::string start = from.get<std::string>(), end = to.get<std::string>();
		if (start.size() == 7)
			start += "ff";
		if (end.size() == 7)
			end += "ff";
		if (start.size() != 9 || end.size() != 9 || start.front() != '#' || end.front() != '#')
			return to;
		constexpr char digits[] = "0123456789abcdef";
		for (int i = 1; i < 9; i += 2)
		{
			int a = 0, b = 0;
			std::from_chars(start.data() + i, start.data() + i + 2, a, 16);
			std::from_chars(end.data() + i, end.data() + i + 2, b, 16);
			int n = int(std::lerp(float(a), float(b), t) + .5f);
			end[i] = digits[n / 16];
			end[i + 1] = digits[n % 16];
		}
		return end;
	}
	void Styles::Invalidate(const std::string& id)
	{
		sheets.erase(id);
		animations.erase(id);
	}
	void Styles::ResetPlayback()
	{
		playing.clear();
	}
	void Styles::Animate(GameObject* node, Json& values, std::string_view state, float fade)
	{
		if (GameTime::IsStopped() || PlayerAPI::GetSettings().reducedMotion)
			return;
		std::string id = Part(node, UI_RECTTRANSFORM)->properties.value("animation", "");
		fade = values.value("fade", fade);
		if (id.empty() && fade <= 0)
			return;
		UI::Styles::Playback& player = playing[node->uuid];
		double now = GameTime::GetElapsed();
		if (player.state != state)
		{
			player.state = state;
			player.transition = now;
			player.previous = player.current;
		}
		if (fade > 0 && now - player.transition < fade)
		{
			float t = float((now - player.transition) / fade);
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : values.items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::ordered_json& v = keyEntry.value();
				if (player.previous.contains(key))
					v = Blend(player.previous[key], v, t);
			}
		}
		player.current = values;
		if (id.empty())
		{
			player.id.clear();
			return;
		}
		if (!animations.contains(id))
		{
			try
			{
				animations[id] = Json::parse(AssetText(id));
			}
			catch (const std::exception&)
			{
				animations[id] = nullptr;
			}
		}
		nlohmann::ordered_json& clip = animations.at(id);
		if (!clip.contains("tracks"))
			return;
		try
		{
			double clock = clip.value("scaled", false) ? WorldTime::Get().elapsed : now;
			if (player.id != id)
			{
				player.id = id;
				player.begin = clock;
			}
			double duration = std::max(.0001, clip.value("duration", .3));
			double time = clock - player.begin;
			if (clip.value("loop", false))
				time = fmod(time, duration);
			static const std::set<std::string> numeric = {
				"shadowX", "shadowY", "x", "y", "width", "height", "rotation", "fontSize", "opacity", "radius", "scale", "fill"};
			std::set<std::string> started;
			for (nlohmann::ordered_json& track : clip.at("tracks"))
			{
				std::string key = track.at("property").get<std::string>();
				nlohmann::ordered_json& from = track.at("from");
				nlohmann::ordered_json& to = track.at("to");
				if (numeric.contains(key))
				{
					if (!from.is_number() || !to.is_number() || std::abs(from.get<double>()) > 100000 || std::abs(to.get<double>()) > 100000)
						continue;
				}
				else if ((key != "background" && key != "color" && key != "shadowColor") || !from.is_string() || !to.is_string())
					continue;
				double delay = track.value("delay", 0.);
				if (time < delay && started.contains(key))
					continue;
				started.insert(key);
				float t = float(std::clamp((time - delay) / std::max(.0001, track.value("duration", duration)), 0., 1.));
				std::string easing = track.value("easing", "");
				if (easing == "ease-in")
					t *= t;
				else if (easing == "ease-out")
					t = 1 - (1 - t) * (1 - t);
				else if (easing == "ease-in-out")
					t = t * t * (3 - 2 * t);
				values[key] = Blend(from, to, t);
			}
		}
		catch (const Json::exception&)
		{
			clip = nullptr;
		}
	}
} // namespace UI

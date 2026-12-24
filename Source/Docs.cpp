#include "Docs.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Docs
{
	namespace fs = std::filesystem;
	using View = std::string_view;

	std::string Fold(View text)
	{
		std::string value(text);
		for (auto& ch : value)
		{
			ch = char(std::tolower(static_cast<unsigned char>(ch)));
		}
		return value;
	}

	static bool Word(unsigned char c)
	{
		return std::isalnum(c) || c >= 128 || c == '_';
	}

	std::vector<std::string> Terms(View query)
	{
		std::vector<std::string> result;
		constexpr View skip = " a an the how what why when where can could would should do does did have has me you your my i it its we is are in on to with of for by from as this that at or and please tell show about use using lightsteam engine ";
		for (size_t i = 0; i < query.size() && result.size() < 12;)
		{
			if (!Word(query[i]))
			{
				++i;
				continue;
			}
			const auto start = i++;
			while (i < query.size() && (Word(query[i]) || query[i] == '#'))
			{
				++i;
			}
			auto term = Fold(query.substr(start, i - start));
			if (!skip.contains(" " + term + " ") && std::ranges::find(result, term) == result.end())
			{
				result.push_back(term);
			}
		}
		return result;
	}

	static std::string Slug(View heading)
	{
		std::string id;
		for (char c : Fold(heading))
		{
			if (Word(c)) id += c;
			else if ((c == ' ' || c == '-') && !id.empty() && id.back() != '-') id += '-';
		}
		return id;
	}

	static Page Parse(std::string text, const std::string& fallback)
	{
		Page page{fallback, std::move(text)};
		View source = page.text;
		bool code = false;
		while (!source.empty())
		{
			auto line = source.substr(0, source.find('\n'));
			auto start = page.text.size() - source.size();
			source.remove_prefix(std::min(source.size(), line.size() + 1));
			if (line.ends_with('\r')) line.remove_suffix(1);
			if (line.starts_with("```")) code = !code;
			const auto hashes = line.find_first_not_of('#');
			if (code || hashes < 1 || hashes > 6 || line[hashes] != ' ') continue;
			const std::string name(line.substr(hashes + 1));
			if (hashes == 1 && page.sections.empty()) page.title = name;
			auto id = Slug(name);
			const auto base = id;
			for (int n = 1; std::ranges::find(page.sections, id, &Section::anchor) != page.sections.end(); ++n)
			{
				id = base + "-" + std::to_string(n);
			}
			page.sections.push_back({name, id, {}, start});
		}
		if (page.sections.empty() || page.sections.front().offset)
		{
			page.sections.insert(page.sections.begin(), Section{page.title, "", {}, 0});
		}
		size_t end = page.text.size();
		for (auto it = page.sections.rbegin(); it != page.sections.rend(); ++it)
		{
			it->folded = Fold(View(page.text).substr(it->offset, end - it->offset));
			end = it->offset;
		}
		return page;
	}

	void Manual::Load(const fs::path& directory)
	{
		++version;
		pages.clear();
		std::error_code ec;
		auto root = fs::canonical(directory, ec);
		if (ec) return;
		for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
			!ec && it != end; it.increment(ec))
		{
			const auto& file = it->path();
			auto suffix = file.extension().u8string();
			auto ext = Fold(std::string(suffix.begin(), suffix.end()));
			if (ext != ".md" && ext != ".markdown") continue;
			std::error_code error;
			if (!it->is_regular_file(error) || fs::canonical(file, error) != file || error) continue;
			std::ifstream input(file, std::ios::binary);
			if (!input) continue;
			std::string text{std::istreambuf_iterator<char>(input), {}};
			if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
			auto key = file.lexically_relative(root).generic_u8string();
			std::string id(key.begin(), key.end());
			pages.emplace(id, Parse(std::move(text), id.substr(id.rfind('/') + 1)));
		}
	}

	std::string Manual::Resolve(View from, View link) const
	{
		const auto hash = link.find('#');
		auto file = link.substr(0, hash);
		std::string id(from);
		if (!file.empty())
		{
			if (file.find_first_of(":\\") != View::npos) return {};
			auto path = (fs::path(std::u8string(from.begin(), from.end())).parent_path() /
				std::u8string(file.begin(), file.end()))
							.lexically_normal()
							.generic_u8string();
			id.assign(path.begin(), path.end());
		}
		auto page = pages.find(id);
		if (page == pages.end()) return {};
		if (hash == View::npos) return id;
		auto anchor = Slug(link.substr(hash + 1));
		if (std::ranges::find(page->second.sections, anchor, &Section::anchor) == page->second.sections.end()) return {};
		return id + "#" + anchor;
	}

	std::string Manual::Help(View panel, View symbol) const
	{
		if (panel == "Code Editor" && !symbol.empty())
		{
			if (symbol.starts_with("Lightsteam.")) symbol.remove_prefix(11);
			const auto term = Fold(symbol.substr(0, symbol.find_first_of("(<")));
			for (auto& [id, page] : pages)
			{
				if (id.starts_with("API/") && Fold(page.title) == term) return id;
			}
			for (auto& [id, page] : pages)
			{
				if (id.starts_with("API/"))
				{
					for (auto& s : page.sections)
					{
						if (Fold(s.heading) == term || Fold(page.title + "." + s.heading) == term)
						{
							return id + "#" + s.anchor;
						}
					}
				}
			}
			if (auto dot = term.find('.'); dot != term.npos)
			{
				return Help(panel, term.substr(0, dot));
			}
		}
		for (auto& [id, page] : pages)
		{
			if (id.starts_with("Editor/") && page.title == panel) return id;
		}
		return "index.md";
	}

	static bool Whole(View value, View needle)
	{
		for (size_t pos = value.find(needle); pos != View::npos; pos = value.find(needle, pos + 1))
		{
			const auto end = pos + needle.size();
			if ((!pos || !Word(value[pos - 1])) && (end == value.size() || !Word(value[end]))) return true;
		}
		return false;
	}

	std::vector<Hit> Manual::Search(View query, bool automatic) const
	{
		auto words = Terms(query);
		std::vector<Hit> hits;
		auto phrase = Fold(query);
		if (words.empty() && !automatic && !phrase.empty()) words.push_back(phrase);
		if (words.empty()) return hits;
		for (auto& [id, page] : pages)
		{
			auto title = Fold(page.title);
			for (auto& s : page.sections)
			{
				auto heading = Fold(s.heading);
				int score = 0, matched = 0;
				bool strong = false, inSection = false;
				size_t first = View::npos;
				for (auto& w : words)
				{
					const bool key = Whole(heading, w) || Whole(title, w);
					auto pos = s.folded.find(w);
					if (pos == View::npos && !title.contains(w)) continue;
					if (automatic && !key && !Whole(s.folded, w)) continue;
					if (pos != View::npos) inSection = true;
					if ((key && w.size() > 2) || (words.size() == 1 && w.size() >= 5 && Whole(s.folded, w))) strong = true;
					++matched;
					first = std::min(first, pos);
					score += heading == w ? 45 : Whole(heading, w) ? 24
						: heading.contains(w)					   ? 16
						: Whole(title, w)						   ? 12
						: Whole(s.folded, w)					   ? 7
																   : 2;
				}
				if (!matched || (s.offset && !inSection) || (automatic && !strong && matched < 2)) continue;
				if (!automatic && matched < int(words.size())) continue;
				if (title == phrase && !s.offset) score += 100;
				if (title + "." + heading == phrase || heading == phrase) score += 80;
				if (s.folded.contains(phrase)) score += 15;
				if (first == View::npos) first = 0;
				auto offset = s.offset + first;
				if (heading == phrase || title + "." + heading == phrase) offset = s.offset;
				auto begin = first > 54 ? first - 54 : 0;
				while (begin && (s.folded[begin] & 0xc0) == 0x80)
				{
					--begin;
				}
				auto snippet = page.text.substr(s.offset + begin, std::min<size_t>(148, s.folded.size() - begin));
				while (begin + snippet.size() < s.folded.size() && (s.folded[begin + snippet.size()] & 0xc0) == 0x80)
				{
					snippet.pop_back();
				}
				for (char& c : snippet)
				{
					if (c == '\n' || c == '\r' || c == '`') c = ' ';
				}
				hits.push_back({s.offset ? id + "#" + s.anchor : id,
					s.offset ? page.title + " / " + s.heading : page.title, std::move(snippet), score + matched * 12, offset});
			}
		}
		std::stable_sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.score > b.score; });
		return hits;
	}

	std::string Manual::Context(View query, std::vector<std::string>& sources, bool automatic) const
	{
		std::string result;
		auto hits = Search(query, automatic);
		// Long queries rarely match every word. Fall back to the best partial matches.
		if (hits.empty() && !automatic) hits = Search(query, true);
		for (auto& hit : hits)
		{
			const auto& page = pages.at(hit.target.substr(0, hit.target.find('#')));
			auto section = std::ranges::upper_bound(page.sections, hit.offset, {}, &Section::offset) - 1;
			const auto start = std::max(section->offset, hit.offset > 350 ? hit.offset - 350 : size_t{});
			auto end = std::min(section->offset + section->folded.size(), start + 960);
			auto begin = start;
			while (begin < end && (page.text[begin] & 0xc0) == 0x80)
			{
				++begin;
			}
			while (end < page.text.size() && (page.text[end] & 0xc0) == 0x80)
			{
				--end;
			}
			auto labelLength = std::min<size_t>(hit.label.size(), 128);
			while (labelLength && labelLength < hit.label.size() && (hit.label[labelLength] & 0xc0) == 0x80)
			{
				--labelLength;
			}
			result += "\n[" + hit.label.substr(0, labelLength) + "]\n" + page.text.substr(begin, end - begin);
			sources.push_back(hit.target);
			if (sources.size() == 3) break;
		}
		return result;
	}
}

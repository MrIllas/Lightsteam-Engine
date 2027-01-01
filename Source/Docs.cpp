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
		for (char& ch : value)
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
		constexpr View skip =
			" a an the how what why when where can could would should do does did have has me you your my i it its we is are in on to with of for by from as this that at or and please tell show about use using lightsteam engine ";
		for (size_t i = 0; i < query.size() && result.size() < 12;)
		{
			if (!Word(query[i]))
			{
				++i;
				continue;
			}
			const size_t start = i++;
			while (i < query.size() && (Word(query[i]) || query[i] == '#'))
			{
				++i;
			}
			std::string term = Fold(query.substr(start, i - start));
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
			if (Word(c))
				id += c;
			else if ((c == ' ' || c == '-') && !id.empty() && id.back() != '-')
				id += '-';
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
			std::string_view line = source.substr(0, source.find('\n'));
			size_t start = page.text.size() - source.size();
			source.remove_prefix(std::min(source.size(), line.size() + 1));
			if (line.ends_with('\r'))
				line.remove_suffix(1);
			if (line.starts_with("```"))
				code = !code;
			const size_t hashes = line.find_first_not_of('#');
			if (code || hashes < 1 || hashes > 6 || line[hashes] != ' ')
				continue;
			const std::string name(line.substr(hashes + 1));
			if (hashes == 1 && page.sections.empty())
				page.title = name;
			std::string id = Slug(name);
			const std::string base = id;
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
		for (std::reverse_iterator<std::vector<Docs::Section>::iterator> it = page.sections.rbegin(); it != page.sections.rend(); ++it)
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
		std::filesystem::path root = fs::canonical(directory, ec);
		if (ec)
			return;
		for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
			it.increment(ec))
		{
			const std::filesystem::path& file = it->path();
			std::u8string suffix = file.extension().u8string();
			std::string ext = Fold(std::string(suffix.begin(), suffix.end()));
			if (ext != ".md" && ext != ".markdown")
				continue;
			std::error_code error;
			if (!it->is_regular_file(error) || fs::canonical(file, error) != file || error)
				continue;
			std::ifstream input(file, std::ios::binary);
			if (!input)
				continue;
			std::string text{std::istreambuf_iterator<char>(input), {}};
			if (text.starts_with("\xef\xbb\xbf"))
				text.erase(0, 3);
			std::u8string key = file.lexically_relative(root).generic_u8string();
			std::string id(key.begin(), key.end());
			pages.emplace(id, Parse(std::move(text), id.substr(id.rfind('/') + 1)));
		}
	}

	std::string Manual::Resolve(View from, View link) const
	{
		const size_t hash = link.find('#');
		std::string_view file = link.substr(0, hash);
		std::string id(from);
		if (!file.empty())
		{
			if (file.find_first_of(":\\") != View::npos)
				return {};
			std::u8string path = (fs::path(std::u8string(from.begin(), from.end())).parent_path() / std::u8string(file.begin(), file.end()))
									 .lexically_normal()
									 .generic_u8string();
			id.assign(path.begin(), path.end());
		}
		std::map<std::string, Docs::Page>::const_iterator page = pages.find(id);
		if (page == pages.end())
			return {};
		if (hash == View::npos)
			return id;
		std::string anchor = Slug(link.substr(hash + 1));
		if (std::ranges::find(page->second.sections, anchor, &Section::anchor) == page->second.sections.end())
			return {};
		return id + "#" + anchor;
	}

	static bool Whole(View value, View needle)
	{
		for (size_t pos = value.find(needle); pos != View::npos; pos = value.find(needle, pos + 1))
		{
			const size_t end = pos + needle.size();
			if ((!pos || !Word(value[pos - 1])) && (end == value.size() || !Word(value[end])))
				return true;
		}
		return false;
	}

	std::vector<Hit> Manual::Search(View query, bool automatic) const
	{
		std::vector<std::string> words = Terms(query);
		std::vector<Hit> hits;
		std::string phrase = Fold(query);
		if (words.empty() && !automatic && !phrase.empty())
			words.push_back(phrase);
		if (words.empty())
			return hits;
		for (const std::pair<const std::string, Docs::Page>& idEntry : pages)
		{
			const std::string& id = idEntry.first;
			const Docs::Page& page = idEntry.second;
			std::string title = Fold(page.title);
			for (const Docs::Section& s : page.sections)
			{
				std::string heading = Fold(s.heading);
				int score = 0, matched = 0;
				bool strong = false, inSection = false;
				size_t first = View::npos;
				for (std::string& w : words)
				{
					const bool key = Whole(heading, w) || Whole(title, w);
					size_t pos = s.folded.find(w);
					if (pos == View::npos && !title.contains(w))
						continue;
					if (automatic && !key && !Whole(s.folded, w))
						continue;
					if (pos != View::npos)
						inSection = true;
					if ((key && w.size() > 2) || (words.size() == 1 && w.size() >= 5 && Whole(s.folded, w)))
						strong = true;
					++matched;
					first = std::min(first, pos);
					score += heading == w	  ? 45
						: Whole(heading, w)	  ? 24
						: heading.contains(w) ? 16
						: Whole(title, w)	  ? 12
						: Whole(s.folded, w)  ? 7
											  : 2;
				}
				if (!matched || (s.offset && !inSection) || (automatic && !strong && matched < 2))
					continue;
				if (!automatic && matched < int(words.size()))
					continue;
				if (title == phrase && !s.offset)
					score += 100;
				if (title + "." + heading == phrase || heading == phrase)
					score += 80;
				if (s.folded.contains(phrase))
					score += 15;
				if (first == View::npos)
					first = 0;
				size_t offset = s.offset + first;
				if (heading == phrase || title + "." + heading == phrase)
					offset = s.offset;
				size_t begin = first > 54 ? first - 54 : 0;
				while (begin && (s.folded[begin] & 0xc0) == 0x80)
				{
					--begin;
				}
				std::string snippet = page.text.substr(s.offset + begin, std::min<size_t>(148, s.folded.size() - begin));
				while (begin + snippet.size() < s.folded.size() && (s.folded[begin + snippet.size()] & 0xc0) == 0x80)
				{
					snippet.pop_back();
				}
				for (char& c : snippet)
				{
					if (c == '\n' || c == '\r' || c == '`')
						c = ' ';
				}
				hits.push_back({s.offset ? id + "#" + s.anchor : id, s.offset ? page.title + " / " + s.heading : page.title, std::move(snippet),
					score + matched * 12, offset});
			}
		}
		std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b)
		{
			return a.score > b.score;
		});
		return hits;
	}

	std::string Manual::Context(View query, std::vector<std::string>& sources, bool automatic) const
	{
		std::string result;
		std::vector<Docs::Hit> hits = Search(query, automatic);
		// Long queries rarely match every word. Fall back to the best partial matches.
		if (hits.empty() && !automatic)
			hits = Search(query, true);
		for (Docs::Hit& hit : hits)
		{
			const Docs::Page& page = pages.at(hit.target.substr(0, hit.target.find('#')));
			std::vector<Docs::Section>::const_iterator section = std::ranges::upper_bound(page.sections, hit.offset, {}, &Section::offset) - 1;
			const uint64_t start = std::max(section->offset, hit.offset > 350 ? hit.offset - 350 : size_t{});
			uint64_t end = std::min(section->offset + section->folded.size(), start + 960);
			uint64_t begin = start;
			while (begin < end && (page.text[begin] & 0xc0) == 0x80)
			{
				++begin;
			}
			while (end < page.text.size() && (page.text[end] & 0xc0) == 0x80)
			{
				--end;
			}
			uint64_t labelLength = std::min<size_t>(hit.label.size(), 128);
			while (labelLength && labelLength < hit.label.size() && (hit.label[labelLength] & 0xc0) == 0x80)
			{
				--labelLength;
			}
			result += "\n[" + hit.label.substr(0, labelLength) + "]\n" + page.text.substr(begin, end - begin);
			sources.push_back(hit.target);
			if (sources.size() == 3)
				break;
		}
		return result;
	}
}

namespace Docs
{
	size_t Manual::Version() const
	{
		return version;
	}
}

#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberTranscript.h"
#include "Docs.h"
#include "GameConfig.h"
#include "EmberChat.h"
#include "EmberMedia.h"
#include "Graphics.h"
#include "ModuleFileSystem.h"
#include <SDL3/SDL.h>
#include <map>
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <string_view>
#include <vector>

namespace
{
	using View = std::string_view;
	enum Style
	{
		Normal,
		Bold,
		Italic,
		Link,
		Checked,
		Unchecked,
		InlineCode,
		Bullet,
		Keyword,
		Quoted,
		Comment,
		Number
	};
	struct Run
	{
		size_t first, last;
		ImVec2 pos;
		float size, width;
		Style style;
		ImFont* font;
		View target{};
	};
	struct Card
	{
		View language;
		float top, bottom;
		size_t first, last;
	};

	struct Picture
	{
		Graphics::Handle texture = 0;
		ImVec2 size{};
		int used = 0;
		std::filesystem::file_time_type modified{};
	};
	std::map<std::filesystem::path, Picture> pictures;

	Picture* LocalImage(const std::string& document, View target, bool manual)
	{
		namespace fs = std::filesystem;
		if (target.empty() || target.find_first_of(":\\") != View::npos)
			return nullptr;
		try
		{
			const std::filesystem::path relative = Ember::Native(std::string(target));
			if (relative.is_absolute() || !Ember::ImageFile(std::string(target)))
				return nullptr;
			const std::filesystem::path root = manual ? GameFiles::Binaries() / "Resources/Docs" : fs::current_path();
			std::filesystem::path base = root / Ember::Native(document).parent_path();
			if (!manual && FileSystemProperties::Instance()->IsProjectPath(Ember::Utf8(relative)))
			{
				base = root;
			}
			const std::filesystem::path path = fs::canonical(base / relative);
			const std::filesystem::path inside = path.lexically_relative(fs::canonical(root));
			if (inside.empty() || *inside.begin() == ".." || !fs::is_regular_file(path))
			{
				return nullptr;
			}
			if (!manual && !FileSystemProperties::Instance()->CanUserRead(Ember::Utf8(inside)))
			{
				return nullptr;
			}
			const int frame = ImGui::GetFrameCount();
			const std::filesystem::file_time_type modified = fs::last_write_time(path);
			if (!pictures.contains(path) && pictures.size() >= 32)
			{
				std::map<std::filesystem::path, Picture>::iterator oldest =
					std::ranges::min_element(pictures, {}, [](const std::pair<const std::filesystem::path, Picture>& item)
				{
					return item.second.used;
				});
				if (oldest->second.used == frame)
					return nullptr;
				Graphics::Destroy(oldest->second.texture);
				pictures.erase(oldest);
			}
			Picture& image = pictures[path];
			if (image.used != frame && image.modified != modified)
			{
				Ember::Picture pixels = Ember::LoadPicture(path, 1024);
				Graphics::Destroy(image.texture);
				image.texture = Graphics::CreateTexture(pixels.width, pixels.height, pixels.rgba.data());
				image.size = {float(pixels.width), float(pixels.height)};
				image.modified = modified;
			}
			image.used = frame;
			return image.texture ? &image : nullptr;
		}
		catch (const std::exception&)
		{
			return nullptr;
		}
	}

	View Trim(View text)
	{
		size_t first = text.find_first_not_of(" \t\r");
		return first == View::npos ? View{} : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
	}

	std::vector<View> Cells(View row)
	{
		row = Trim(row);
		if (row.starts_with('|'))
			row.remove_prefix(1);
		if (row.ends_with('|'))
			row.remove_suffix(1);
		std::vector<View> result;
		while (!row.empty())
		{
			size_t end = row.find('|');
			result.push_back(Trim(row.substr(0, end)));
			if (end == View::npos)
				break;
			row.remove_prefix(end + 1);
		}
		return result;
	}

	// The paint, hit-test and copy paths all index the same unwrapped, visible UTF-8 text.
	struct Layout
	{
		std::string plain;
		std::vector<Run> runs;
		std::vector<Card> cards;
		std::vector<ImRect> borders;
		struct Image
		{
			Graphics::Handle texture;
			ImVec2 size;
			float top;
		};
		std::vector<Image> images;
		float height = 0, widest = 0;
		const float em = ImGui::GetFontSize(), pad = em * .85f;

		void TableRow(const std::vector<View>& row, float width, bool header)
		{
			ImFont* font = ImGui::GetFont();
			const float column = width / row.size();
			float bottom = height + 1.7f * em;
			const size_t start = borders.size();
			for (size_t i = 0; i < row.size(); ++i)
			{
				const float x = column * i;
				borders.emplace_back(x, height, x + column, height);
				std::string_view cell = row[i];
				float y = height + .25f * em;
				while (!cell.empty())
				{
					const char* end = ImFontCalcWordWrapPositionEx(
						font, em, cell.data(), cell.data() + cell.size(), ImMax(1.f, column - em), ImDrawTextFlags_WrapKeepBlanks);
					size_t length = end - cell.data();
					if (!length)
						length = ImTextCountUtf8BytesFromChar(cell.data(), cell.data() + cell.size());
					const size_t first = plain.size();
					plain += cell.substr(0, length);
					const float w = ImGui::CalcTextSize(cell.data(), cell.data() + length).x;
					runs.push_back({first, plain.size(), {x + .4f * em, y}, em, w, header ? Bold : Normal, font});
					cell.remove_prefix(length);
					y += 1.2f * em;
				}
				bottom = ImMax(bottom, y + .25f * em);
				plain += i + 1 == row.size() ? '\n' : '\t';
			}
			for (size_t i = start; i < borders.size(); ++i)
			{
				borders[i].Max.y = bottom;
			}
			height = bottom;
		}

		Layout(View source, float width, bool literal, ImFont* codeFont, const std::string& document, EmberTranscript& view)
		{
			const bool manual = bool(view.openPage);
			const size_t length = source.size();
			bool code = false;
			while (!source.empty())
			{
				const size_t n = source.find('\n');
				std::string_view line = source.substr(0, n);
				if (view.scrollTo != View::npos && view.scrollTo < length - source.size() + line.size() + 1)
				{
					ImGui::SetScrollY(ImGui::GetCursorPosY() + height - em * .5f);
					view.scrollTo = View::npos;
				}
				source.remove_prefix(n == View::npos ? source.size() : n + 1);
				if (line.ends_with('\r'))
					line.remove_suffix(1);
				const size_t start = line.find_first_not_of(" \t");
				std::string_view trimmed = start == View::npos ? View{} : line.substr(start);
				if (!literal && trimmed.starts_with("```"))
				{
					if (!code)
					{
						trimmed.remove_prefix(3);
						if (!trimmed.empty() && trimmed[0] == ' ')
							trimmed.remove_prefix(1);
						cards.push_back({trimmed.empty() ? View("Plain text") : trimmed, height, 0, plain.size(), 0});
						height += 2 * pad + em;
					}
					else
						CloseCard();
					code = !code;
					continue;
				}

				if (!literal && !code && line.contains('|'))
				{
					const size_t next = source.find('\n');
					std::vector<std::string_view> separator = Cells(source.substr(0, next));
					std::vector<std::string_view> header = Cells(line);
					if (header.size() >= 2 && separator.size() == header.size() &&
						std::ranges::all_of(separator, [](View cell)
					{
						if (cell.starts_with(':'))
							cell.remove_prefix(1);
						if (cell.ends_with(':'))
							cell.remove_suffix(1);
						return cell.size() >= 3 && cell.find_first_not_of('-') == View::npos;
					}))
					{
						source.remove_prefix(next == View::npos ? source.size() : next + 1);
						TableRow(header, width, true);
						while (!source.empty())
						{
							const size_t end = source.find('\n');
							std::vector<std::string_view> row = Cells(source.substr(0, end));
							if (row.size() != header.size())
								break;
							if (view.scrollTo != View::npos && view.scrollTo <= length - source.size() + ImMin(end, source.size()))
							{
								ImGui::SetScrollY(ImGui::GetCursorPosY() + height - em * .5f);
								view.scrollTo = View::npos;
							}
							TableRow(row, width, false);
							source.remove_prefix(end == View::npos ? source.size() : end + 1);
						}
						height += .5f * em;
						continue;
					}
				}
				if (view.allowExternalContent && !literal && !code && trimmed.starts_with("![") && trimmed.ends_with(')'))
				{
					size_t at = trimmed.find("](");
					if (at != View::npos)
					{
						std::string_view url = trimmed.substr(at + 2, trimmed.size() - at - 3);
						if (Picture* image = LocalImage(document, url, manual))
						{
							ImVec2 size = image->size * ImMin(1.f, width / image->size.x);
							images.push_back({image->texture, size, height});
							height += size.y + .5f * em;
							plain += trimmed.substr(2, at - 2);
							plain += '\n';
							continue;
						}
					}
				}
				float size = code && codeFont ? em * .88f : em, indent = 0;
				bool heading = false;
				const size_t hashes = line.find_first_not_of('#');
				if (!literal && !code && hashes >= 1 && hashes <= 6 && line[hashes] == ' ')
				{
					size *= hashes == 1 ? 1.4f : hashes == 2 ? 1.25f : 1.1f;
					line.remove_prefix(hashes + 1);
					heading = true;
					if (height)
						height += em * .4f;
				}
				ImFont* font = code && codeFont ? codeFont : ImGui::GetFont();
				const size_t first = plain.size();
				const size_t span = runs.size();
				auto add = [&](View content, Style style)
				{
					if (content.empty())
						return;
					const size_t from = plain.size();
					plain += content;
					runs.push_back({from, plain.size(), {}, size, 0, style, font});
				};
				if (code)
				{
					constexpr View words =
						" using namespace for while class if else return private public static void float int bool double const auto string var def import from let function struct new override true false null this ";
					while (!line.empty())
					{
						size_t n = 1;
						Style style = Normal;
						if (line.starts_with("//") || line.starts_with("#"))
						{
							style = Comment;
							n = line.size();
						}
						else if (line[0] == '"' || line[0] == '\'')
						{
							style = Quoted;
							while (n < line.size())
							{
								char c = line[n++];
								if (c == line[0])
									break;
								if (c == '\\' && n < line.size())
									++n;
							}
						}
						else if (std::isalnum((unsigned char)line[0]) || line[0] == '_')
						{
							while (n < line.size() && (std::isalnum((unsigned char)line[n]) || line[n] == '_'))
							{
								++n;
							}
							if (std::isdigit((unsigned char)line[0]))
								style = Number;
							else if (words.contains(" " + std::string(line.substr(0, n)) + " "))
								style = Keyword;
						}
						else
						{
							while (n < line.size() && (line[n] & 0xc0) == 0x80)
							{
								++n;
							}
						}
						add(line.substr(0, n), style);
						line.remove_prefix(n);
					}
				}
				else if (literal)
					add(line, Normal);
				else
				{
					if (trimmed.starts_with("- ") || trimmed.starts_with("* ") || trimmed.starts_with("+ "))
					{
						const std::string_view body = trimmed.substr(2);
						const bool checked = body.starts_with("[x] ") || body.starts_with("[X] ");
						const bool task = checked || body.starts_with("[ ] ");
						const size_t prefix = start + (task ? 6 : 2);
						add(line.substr(0, prefix), task ? (checked ? Checked : Unchecked) : Bullet);
						line.remove_prefix(prefix);
						indent = ImGui::CalcTextSize(plain.data() + first).x;
					}
					else if (size_t i = trimmed.find_first_not_of("0123456789");
						i > 0 && i < trimmed.size() && trimmed.substr(i).starts_with(". "))
					{
						indent = ImGui::CalcTextSize(line.data(), trimmed.data() + i + 2).x;
					}
					const Style normal = heading ? Bold : Normal;
					while (!line.empty())
					{
						const size_t i = line.find_first_of("`*_[");
						if (i == View::npos)
						{
							add(line, normal);
							break;
						}
						add(line.substr(0, i), normal);
						line.remove_prefix(i);
						if (line.front() == '[')
						{
							size_t middle = line.find("](");
							size_t end = middle == View::npos ? View::npos : line.find(')', middle + 2);
							if (middle > 1 && end != View::npos)
							{
								std::string_view url = line.substr(middle + 2, end - middle - 2);
								if (manual || url.starts_with("https://") || url.starts_with("http://"))
								{
									add(line.substr(1, middle - 1), Link);
									runs.back().target = url;
									line.remove_prefix(end + 1);
									continue;
								}
							}
						}
						else
						{
							const bool bold = line.starts_with("**") || line.starts_with("__");
							const std::string_view marker = line.substr(0, bold ? 2 : 1);
							const size_t end = line.find(marker, marker.size());
							if (end != View::npos && end > marker.size())
							{
								add(line.substr(marker.size(), end - marker.size()), bold ? Bold : marker == "`" ? InlineCode : Italic);
								line.remove_prefix(end + marker.size());
								continue;
							}
						}
						add(line.substr(0, 1), normal);
						line.remove_prefix(1);
					}
				}
				// Split style spans at visual wraps, preserving actual line breaks for copying.
				const float inset = code ? pad : 0;
				const float step = size + em * (code ? .24f : .38f);
				size_t at = first, part = span;
				const size_t count = runs.size();
				while (at < plain.size())
				{
					float x = inset + (at == first ? 0 : ImMin(indent, width / 2));
					const char* base = plain.data();
					size_t end = ImFontCalcWordWrapPositionEx(font, size, base + at, base + plain.size(), ImMax(1.f, width - x - inset),
									 ImDrawTextFlags_WrapKeepBlanks) -
						base;
					if (end <= at)
						end = at + ImMax(1, ImTextCountUtf8BytesFromChar(base + at, base + plain.size()));
					while (at < end && part < count)
					{
						const uint64_t stop = ImMin(end, runs[part].last);
						const float w = font->CalcTextSizeA(size, FLT_MAX, 0, base + at, base + stop).x;
						runs.push_back({at, stop, {x, height}, size, w, runs[part].style, font, runs[part].target});
						x += w;
						at = stop;
						if (at == runs[part].last)
							++part;
					}
					widest = ImMax(widest, x);
					height += step;
				}
				runs.erase(runs.begin() + span, runs.begin() + count);
				if (first == plain.size())
					height += code || literal ? step : em * .65f;
				plain += '\n';
			}
			if (code)
				CloseCard();
		}

		void CloseCard()
		{
			Card& card = cards.back();
			card.bottom = height + pad;
			card.last = plain.size();
			if (card.last > card.first)
				--card.last;
			height = card.bottom + pad;
		}

		size_t HitTest(ImVec2 point) const
		{
			for (size_t i = 0; i < runs.size(); ++i)
			{
				const Run& run = runs[i];
				if (point.y > run.pos.y + run.size * 1.25f)
					continue;
				if (point.y < run.pos.y || point.x <= run.pos.x)
					return run.first;
				if (point.x > run.pos.x + run.width)
				{
					if (i + 1 == runs.size() || runs[i + 1].pos.y != run.pos.y)
						return run.last;
					continue;
				}
				const char* at = nullptr;
				run.font->CalcTextSizeA(run.size, point.x - run.pos.x, 0, plain.data() + run.first, plain.data() + run.last, &at);
				return at - plain.data();
			}
			return plain.empty() ? 0 : plain.size() - 1;
		}
	};

	void DrawSummary(const Ember::Turn& reply, ImVec2 at, float width)
	{
		const std::string label = reply.Summary();
		const ImVec2 room(width, ImGui::GetFrameHeight());
		ImGui::SetCursorScreenPos(at);
		ImGui::Dummy(room);
		ImGui::PushFont(nullptr, ImGui::GetFontSize() * .9f);
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		const ImVec2 start = at + ImVec2(0, (room.y - ImGui::GetFontSize()) / 2);
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), start, at + room, at.x + width, label.c_str(), nullptr, nullptr);
		ImGui::PopStyleColor();
		ImGui::PopFont();
	}

	void CopyButton(int id, ImVec2 pos, View value)
	{
		const float s = ImGui::GetFrameHeight();
		ImGui::PushID(id);
		ImGui::SetCursorScreenPos(pos);
		if (ImGui::InvisibleButton("##copy", {s, s}))
		{
			ImGui::SetClipboardText(std::string(value).c_str());
			ImGui::GetStateStorage()->SetFloat(ImGui::GetItemID(), float(ImGui::GetTime()) + 1.f);
		}
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const bool copied = ImGui::GetStateStorage()->GetFloat(ImGui::GetItemID()) > ImGui::GetTime();
		const bool hover = ImGui::IsItemHovered();
		const ImU32 color = ImGui::GetColorU32(hover ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		if (hover)
			draw->AddRectFilled(pos, pos + ImVec2(s, s), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 4);
		ImGui::SetItemTooltip("%s", copied ? "Copied" : "Copy");
		if (copied)
			ImGui::RenderCheckMark(draw, pos + ImVec2(s, s) * .2f, color, s * .6f);
		else
		{
			draw->AddRect(pos + ImVec2(.36f, .20f) * s, pos + ImVec2(.77f, .64f) * s, color, 2);
			draw->AddRect(pos + ImVec2(.22f, .36f) * s, pos + ImVec2(.63f, .80f) * s, color, 2);
		}
		ImGui::PopID();
	}
}

void EmberTranscript::ClearImages()
{
	for (std::pair<const std::filesystem::path, Picture>& pathEntry : pictures)
	{
		Picture& image = pathEntry.second;
		Graphics::Destroy(image.texture);
	}
	pictures.clear();
}

void EmberTranscript::Reset()
{
	selected = -1;
	anchor = caret = 0;
	showActions = false;
	selection.clear();
}

void EmberTranscript::Begin()
{
	matches = 0;
	if (!ImGui::IsPopupOpen("##quote") && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		Reset();
}

void EmberTranscript::Message(int index, bool user, const std::string& text, const Ember::Turn* reply, const std::string& document)
{
	const bool showSummary = reply && reply->elapsedMs >= 0;
	const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
	if (text.empty())
	{
		if (showSummary)
			DrawSummary(*reply, ImGui::GetCursorScreenPos(), width);
		return;
	}
	const float em = ImGui::GetFontSize(), button = ImGui::GetFrameHeight();
	const float pad = user ? em * .86f : copyOnHover ? em * .25f : 0;
	const float copySpace = copyOnHover ? button + em * .25f : 0;
	const float contentWidth = ImMax(1.f, (user ? width * .86f : width) - 2 * pad - copySpace);
	const bool literal = user || (!document.empty() && Ember::Extension(document) == ".txt");
	Layout layout(text, contentWidth, literal, codeFont, document, *this);
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const float height = ImMax(copyOnHover ? button : 1.f, layout.height + 2 * pad);
	const ImVec2 area(user ? ImMin(width, layout.widest + 2 * pad + copySpace) : width, height);
	const ImVec2 origin = start + ImVec2(width - area.x, 0);
	const ImVec2 base = origin + ImVec2(pad, pad);
	const float footer = copyOnHover ? (showSummary ? button : 0.f) : button + .4f * em;
	const ImVec2 bounds(width, area.y + footer);
	const bool visible = ImGui::IsRectVisible(bounds) || selected == index;
	// Match the visible text before clipping. Inline styles and wraps can split one occurrence across runs.
	std::vector<size_t> offsets;
	const size_t firstMatch = matches;
	if (!find.term.empty())
	{
		const std::string folded = Docs::Fold(layout.plain);
		for (size_t at = folded.find(find.term); at != View::npos; at = folded.find(find.term, at + find.term.size()))
		{
			if (matches == find.current && find.reveal)
			{
				const std::vector<Run>::iterator line = std::ranges::find_if(layout.runs, [&](const Run& run)
				{
					return run.last > at;
				});
				if (line != layout.runs.end())
				{
					const float y = base.y + line->pos.y + line->size * .5f;
					ImGui::SetScrollFromPosY(y - ImGui::GetWindowPos().y, .5f);
					find.reveal = false;
				}
			}
			if (visible)
				offsets.push_back(at);
			++matches;
		}
	}
	if (!visible)
	{
		ImGui::Dummy(bounds);
		return;
	}

	ImGui::PushID(index);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImU32 foreground = ImGui::GetColorU32(ImGuiCol_Text);
	const ImU32 surface =
		ImGui::GetColorU32(ImLerp(ImGui::GetStyleColorVec4(ImGuiCol_WindowBg), ImGui::GetStyleColorVec4(ImGuiCol_Text), .065f));
	if (user)
		draw->AddRectFilled(origin, origin + area, ImGui::GetColorU32(ImGuiCol_Button), em * 1.2f);
	const bool hovered = copyOnHover && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
		ImGui::IsMouseHoveringRect(origin, origin + area);
	if (hovered)
	{
		draw->AddRectFilled(origin, origin + area, ImGui::GetColorU32(ImGuiCol_Text, .055f), user ? em * 1.2f : em * .4f);
	}
	for (const ImRect& cell : layout.borders)
	{
		draw->AddRect(base + cell.Min, base + cell.Max, ImGui::GetColorU32(ImGuiCol_Border));
	}
	for (const Layout::Image& image : layout.images)
	{
		const ImVec2 pos = base + ImVec2(0, image.top);
		draw->AddImage(Graphics::UiTexture(image.texture), pos, pos + image.size);
	}
	int id = 0;
	for (const Card& card : layout.cards)
	{
		const ImVec2 a = base + ImVec2(0, card.top);
		const ImVec2 b = base + ImVec2(contentWidth, card.bottom);
		if (!ImGui::IsRectVisible(a, b))
			continue;
		draw->AddRectFilled(a, b, surface, em);
		draw->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_Border), em);
		const bool showSave = save && contentWidth > 10 * em;
		if (contentWidth > button + 4 * em)
		{
			draw->PushClipRect(a, {b.x - button - (showSave ? 4.25f : .5f) * em, b.y}, true);
			draw->AddText(a + ImVec2(.8f, .68f) * em, ImGui::GetColorU32(ImGuiCol_TextDisabled), "</>");
			draw->AddText(a + ImVec2(3, .68f) * em, foreground, card.language.data(), card.language.data() + card.language.size());
			draw->PopClipRect();
		}
		CopyButton(++id, {b.x - button - .4f * em, a.y + .35f * em}, View(layout.plain).substr(card.first, card.last - card.first));
		if (showSave)
		{
			ImGui::PushID(id);
			ImGui::SetCursorScreenPos({b.x - button - 4 * em, a.y + .36f * em});
			if (ImGui::SmallButton("Save"))
				save(card.language, View(layout.plain).substr(card.first, card.last - card.first));
			ImGui::SetItemTooltip("Save to Vault");
			ImGui::PopID();
		}
	}
	if (hovered)
	{
		const float inset = ImMin(em * .25f, (height - button) * .5f);
		CopyButton(0, {origin.x + area.x - button - inset, origin.y + inset}, text);
	}
	else if (!copyOnHover)
	{
		CopyButton(0, {user ? start.x + width - button : start.x, start.y + area.y}, text);
	}
	const float summaryOffset = copyOnHover ? 0.f : button + em * .35f;
	if (showSummary && width > summaryOffset + em)
	{
		DrawSummary(*reply, start + ImVec2(summaryOffset, area.y), width - summaryOffset);
	}
	ImGui::SetCursorScreenPos(origin);
	ImGui::InvisibleButton("##message", area);
	if (ImGui::IsItemHovered())
		ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
	if (ImGui::IsItemActive())
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		caret = layout.HitTest(mouse - base);
		if (ImGui::IsItemActivated())
		{
			selected = index;
			anchor = caret;
		}
		if (mouse.y < draw->GetClipRectMin().y || mouse.y > draw->GetClipRectMax().y)
		{
			ImGui::SetScrollY(ImGui::GetScrollY() + (mouse.y < draw->GetClipRectMin().y ? -em : em));
		}
	}
	const size_t first = ImMin(anchor, caret), last = ImMax(anchor, caret);
	if (selected == index && ImGui::IsItemDeactivated() && first < last && last <= layout.plain.size())
	{
		selection = layout.plain.substr(first, last - first);
		showActions = true;
	}
	const char* data = layout.plain.data();
	const std::string folded = highlight.empty() ? std::string{} : Docs::Fold(layout.plain);
	for (const Run& run : layout.runs)
	{
		const ImVec2 p = base + run.pos;
		const ImVec2 q = p + ImVec2(run.width, run.size);
		if (!ImGui::IsRectVisible(p, q))
			continue;
		if (run.style == InlineCode)
			draw->AddRectFilled(p - ImVec2(2, 1), q + ImVec2(2, 1), surface, 3);
		if (!offsets.empty() || !highlight.empty() || (selected == index && first < last && first < run.last && last > run.first))
		{
			auto x = [&](size_t i)
			{
				const uint64_t to = std::clamp(i, run.first, run.last);
				return p.x + run.font->CalcTextSizeA(run.size, FLT_MAX, 0, data + run.first, data + to).x;
			};
			if (!offsets.empty())
			{
				const size_t from = run.first < find.term.size() ? 0 : run.first - find.term.size() + 1;
				for (std::vector<uint64_t>::iterator it = std::ranges::lower_bound(offsets, from); it != offsets.end() && *it < run.last; ++it)
				{
					const bool active = firstMatch + size_t(it - offsets.begin()) == find.current;
					const ImVec2 a(x(*it), p.y), b(x(*it + find.term.size()), q.y);
					draw->AddRectFilled(a, b, IM_COL32(232, 166, 45, active ? 145 : 65));
					if (active)
						draw->AddLine({a.x, b.y}, b, ImGui::GetColorU32(ImGuiCol_Text), 2.f);
				}
			}
			for (std::string& term : highlight)
			{
				if (term.empty())
					continue;
				const size_t start = run.first > term.size() ? run.first - term.size() : 0;
				std::string_view span = View(folded).substr(start, run.last - start + term.size());
				for (size_t at = span.find(term); at != View::npos; at = span.find(term, at + term.size()))
				{
					draw->AddRectFilled({x(start + at), p.y}, {x(start + at + term.size()), q.y}, IM_COL32(232, 166, 45, 95));
				}
			}
			if (selected == index && first < last && first < run.last && last > run.first)
			{
				draw->AddRectFilled({x(first), p.y}, {x(last), q.y}, ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
			}
		}
		if (run.style == Checked || run.style == Unchecked)
		{
			const ImVec2 box(q.x - em * 1.25f, p.y);
			draw->AddRect(box, box + ImVec2(em, em), foreground, 2);
			if (run.style == Checked)
				ImGui::RenderCheckMark(draw, box, foreground, em);
		}
		else if (run.style == Bullet)
		{
			draw->AddCircleFilled({q.x - ImMin(run.width * .55f, em * .45f), p.y + em * .5f}, em * .115f, foreground);
		}
		else
		{
			const ImU32 ink = run.style == Link || run.style == Keyword || run.style == InlineCode ? ImGui::GetColorU32(ImGuiCol_TextLink)
				: run.style == Quoted															   ? IM_COL32(202, 144, 82, 255)
				: run.style == Number															   ? IM_COL32(125, 154, 214, 255)
				: run.style == Comment															   ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
																								   : foreground;
			if (run.style == Link)
			{
				draw->AddLine({p.x, q.y}, q, ink);
				if (allowExternalContent && ImGui::IsItemHovered() && ImGui::IsMouseHoveringRect(p, q))
				{
					ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
					const std::string url(run.target);
					ImGui::SetTooltip("%s", url.c_str());
					if (ImGui::IsItemDeactivated() && !ImGui::IsMouseDragPastThreshold(0))
					{
						if (openPage && !url.starts_with("https://") && !url.starts_with("http://"))
							openPage(url);
						else
							SDL_OpenURL(url.c_str());
					}
				}
			}
			const int startVertex = draw->VtxBuffer.Size;
			draw->AddText(run.font, run.size, p, ink, data + run.first, data + run.last);
			if (run.style == Italic)
			{
				for (int i = startVertex; i < draw->VtxBuffer.Size; ++i)
				{
					ImVec2& pos = draw->VtxBuffer[i].pos;
					pos.x += (q.y - pos.y) * .2f;
				}
			}
			if (run.style == Bold)
			{
				draw->AddText(run.font, run.size, p + ImVec2(1, 0), ink, data + run.first, data + run.last);
			}
		}
	}
	ImGui::SetCursorScreenPos(start);
	ImGui::Dummy(bounds);
	ImGui::PopID();
}

EmberTranscript::Selection EmberTranscript::End(bool chatActions)
{
	find.count = matches;
	if (find.current >= matches)
	{
		find.current = 0;
		find.reveal = !find.term.empty();
	}
	Selection result;
	if (showActions)
	{
		ImGui::OpenPopup("##quote");
		showActions = false;
	}
	if (ImGui::BeginPopup("##quote"))
	{
		bool copy = ImGui::SmallButton("Copy") || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C);
		if (chatActions)
		{
			const bool wide = ImGui::GetWindowViewport()->WorkSize.x > 20 * ImGui::GetFontSize();
			if (wide)
				ImGui::SameLine();
			if (ImGui::SmallButton(openPage ? "Ask Ember" : "Add to Chat"))
				result.action = Action::Add;
		}
		if (copy || result.action != Action::None || selection.empty())
		{
			if (copy)
				ImGui::SetClipboardText(selection.c_str());
			if (result.action != Action::None)
				result.text = selection;
			ImGui::CloseCurrentPopup();
			Reset();
		}
		ImGui::EndPopup();
	}
	else if (!selection.empty() && ImGui::IsWindowFocused() && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
	{
		ImGui::SetClipboardText(selection.c_str());
	}
	return result;
}

#include "EmberChat.h"
#include "EmberMedia.h"
#include "GameConfig.h"
#include <algorithm>
#include <cstring>
#include <sstream>
#include <format>
#include <ranges>

namespace Ember
{
	bool SensitiveText(std::string_view text)
	{
		std::string lower = LowerCase(std::string(text));
		for (const char* marker : {"authorization", "api_key", "apikey", "api-key", "api key", "bearer ", "sk-", "password",
				 "token=", "access_token", "private key", "client_secret"})
		{
			if (lower.contains(marker))
				return true;
		}
		return false;
	}

	bool RequiresVision(std::string_view prompt)
	{
		std::string text = LowerCase(std::string(prompt));
		if (text.starts_with("how ") || text.starts_with("explain "))
			return false;
		return text.contains("visually ") || text.contains("visual inspection") || text.contains("look at the scene") ||
			text.contains("look at the game") || text.contains("look at the screenshot") || text.contains("what do you see") ||
			text.contains("what does it look like") ||
			(text.contains("screenshot") &&
				(text.contains("analy") || text.contains("inspect") || text.contains("check") || text.contains("describe") ||
					text.contains("verify") || text.contains("review")));
	}

	namespace
	{
		std::vector<std::string> Words(std::string_view prompt)
		{
			std::string text;
			for (char ch : LowerCase(std::string(prompt)))
			{
				if (ch == ',' || ch == '&' || ch == '/')
					text += " and ";
				else
					text += std::string_view(".?!").contains(ch) ? ' ' : ch;
			}
			std::istringstream input(text);
			std::vector<std::string> tokens;
			for (std::string word; input >> word;)
			{
				if (word == "takea")
					word = "take";
				if (word == "takeascreenshot" || word == "screenshoot" || word == "screeshot")
					word = "screenshot";
				if (word == "shot" && !tokens.empty() && tokens.back() == "screen")
				{
					tokens.back() = "screenshot";
					continue;
				}
				tokens.push_back(word);
			}
			return tokens;
		}

		bool ScreenshotWord(const std::string& word)
		{
			return word == "screenshot" || word == "screenshots" || word == "capture";
		}

		const Screenshot* Recent(const Conversation& chat, const std::string& window)
		{
			for (const Ember::Screenshot& shot : std::views::reverse(chat.recentCaptures))
			{
				if (window.empty() || shot.window == window)
					return &shot;
			}
			return nullptr;
		}
	}

	bool RequestsScreenshot(std::string_view prompt)
	{
		std::vector<std::string> tokens = Words(prompt);
		bool requested = false;
		for (size_t i = 0; i < tokens.size(); ++i)
		{
			std::string& word = tokens[i];
			if (ScreenshotWord(word) && (requested || i == 0 || tokens[i - 1] == "and" || tokens[i - 1] == "please"))
				return true;
			if (word == "take" || word == "show" || word == "save" || word == "give" || word == "return" || word == "display" ||
				word == "send" || word == "make" || word == "include")
				requested = true;
		}
		return false;
	}

	// Recognize standalone commands only. Compound tasks still need a plan.
	bool ScreenshotPrompt(std::string_view prompt, Plan& plan, bool playing)
	{
		std::vector<std::string> tokens = Words(prompt);
		auto has = [&](std::string_view word)
		{
			return std::ranges::contains(tokens, word);
		};
		bool show = has("show") || has("display") || has("save") || has("get") || has("give") || has("retrieve");
		const bool explicitShot = std::ranges::any_of(tokens, ScreenshotWord);
		if (!explicitShot && !(show && has("me") && (has("scene") || has("game"))))
			return false;
		bool clean = false;
		Permissions selected = 0;
		std::vector<Step> steps;
		for (size_t i = 0; i < tokens.size(); ++i)
		{
			std::string word = tokens[i];
			if (word == "game" && i + 1 < tokens.size() && tokens[i + 1] == "scene")
			{
				word = playing ? "game" : "scene editor";
				clean = true;
				++i;
				if (i + 1 < tokens.size() && tokens[i + 1] == "editor")
					++i;
			}
			if (word == "scene")
			{
				if (i + 1 < tokens.size() && tokens[i + 1] == "editor")
					++i;
				word = "scene editor";
			}
			if (word == "viewport" || word == "clean" || word == "viewports")
			{
				clean = true;
				continue;
			}
			if (ScreenshotWord(word) || word == "take" || word == "of" || word == "make" || word == "display" || word == "a" || word == "the" ||
				word == "window" || word == "windows" || word == "and" || word == "please" || word == "me" || word == "give" ||
				word == "show" || word == "save" || word == "get" || word == "panel" || word == "panels" || word == "can" || word == "you" ||
				word == "last" || word == "latest" || word == "previous" || word == "retrieve" || word == "again" || word == "that" ||
				word == "this" || word == "current" || word == "my" || word == "view")
				continue;
			if ((word == "code" || word == "project") && i + 1 < tokens.size())
				word += " " + tokens[++i];
			if (word == "ember")
			{
				if (i + 1 < tokens.size() && tokens[i + 1] == "chat")
					++i;
				word = "ember chat";
			}
			const Ember::Panel* panel = std::ranges::find_if(panels, [&](const Ember::Panel& p)
			{
				return LowerCase(p.title) == word;
			});
			if (panel == std::end(panels))
				return false;
			if (!(selected & panel->bit))
				steps.push_back({"screenshot", {{"window", panel->title}, {"save", true}}, panel->bit});
			selected |= panel->bit;
		}
		const bool prior = has("last") || has("latest") || has("previous") || has("again") || has("that");
		if (show && explicitShot && (!selected || prior) && !has("take"))
		{
			if (steps.empty())
				steps.push_back({"show_screenshot", {{"window", ""}}});
			for (Ember::Step& step : steps)
			{
				step.action = "show_screenshot";
			}
		}
		else
		{
			if (!selected || (clean && (selected & ~(Access::Game | Access::Scene))))
				return false;
			for (Ember::Step& step : steps)
			{
				if (has("my"))
					step.args["view"] = "user";
				step.args["mode"] = clean || (!explicitShot && !has("window")) ? "viewport" : "window";
			}
		}
		plan.steps = std::move(steps);
		plan.required = selected;
		return true;
	}

	bool ChatSession::PlanCapture(const Conversation& chat, std::string_view prompt, Plan& plan) const
	{
		if (!ScreenshotPrompt(prompt, plan, editor.playing && editor.playing()))
			return false;
		for (Ember::Step& step : plan.steps)
		{
			if (step.action != "show_screenshot")
				continue;
			const Ember::Screenshot* shot = Recent(chat, step.args.at("window").get<std::string>());
			if (!shot)
				continue;
			step.args["window"] = shot->window;
			step.needs |= shot->source;
			std::map<std::string, Ember::File>::const_iterator file = vault.files.find(shot->file);
			if (file != vault.files.end())
				step.needs |= file->second.Needs();
			plan.required |= step.needs;
		}
		return true;
	}

	bool ChatSession::Capture(Conversation& chat, Step& step)
	{
		Ember::Turn& turn = chat.turns.back();
		Ember::Plan& plan = turn.plan;
		if (step.action == "show_screenshot")
		{
			const Ember::Screenshot* shot = Recent(chat, step.args.at("window").get<std::string>());
			if (!shot)
				throw std::runtime_error("No screenshot is available in this chat. Ask for a new screenshot of a window.");
			plan.required |= shot->source;
			if (!shot->file.empty())
				plan.required |= vault.ById(shot->file).Needs();
			if (!CheckAccess(chat))
				return false;
			if (!shot->file.empty() && !fs::is_regular_file(vault.Path(vault.ById(shot->file))))
			{
				throw std::runtime_error("The saved screenshot is missing. Ask for a new capture.");
			}
			turn.screenshots.push_back(*shot);
			turn.screenshots.back().save = true;
			step.result = "Reused the " + shot->window + " screenshot.";
			return true;
		}
		if (!editor.capture)
			throw std::runtime_error("Window capture is unavailable.");
		if (plan.followUp && !(ProfileFor(chat)->Inputs() & Vision))
		{
			throw std::runtime_error("Visual inspection requires a model with image input. Choose a vision model.");
		}
		Picture image;
		if (!editor.capture(chat.id, step, ai.GetPermissions() | plan.once, image))
			return false;
		plan.required |= step.needs;
		if (!CheckAccess(chat))
			return false;
		if (image.width <= 0 || image.height <= 0 || image.rgba.size() != size_t(image.width) * image.height * 4)
		{
			throw std::runtime_error("The window did not produce an image.");
		}
		const std::string name = step.args.at("window").get<std::string>();
		const std::string mode = step.args.value("mode", "window");
		if (step.args.contains("crop"))
		{
			std::array<int, 4> crop = step.args.at("crop").get<std::array<int, 4>>();
			const int x = crop[0];
			const int y = crop[1];
			const int w = crop[2];
			const int h = crop[3];
			if (x < 0 || y < 0 || w <= 0 || h <= 0 || w > image.width - x || h > image.height - y)
			{
				throw std::runtime_error("Screenshot region is outside the window.");
			}
			for (int i = 0; i < h; ++i)
			{
				std::memmove(image.rgba.data() + size_t(i) * w * 4, image.rgba.data() + (size_t(y + i) * image.width + x) * 4, size_t(w) * 4);
			}
			image.width = w;
			image.height = h;
			image.rgba.resize(size_t(w) * h * 4);
		}
		std::string bytes = image.Png();
		std::string key = name + " " + mode;
		const auto same = [&](const Screenshot& shot)
		{
			if (shot.window != name || shot.source != step.needs)
				return false;
			if (!shot.image.bytes.empty())
				return shot.image.name == key + ".png" && shot.image.bytes == bytes;
			std::map<std::string, Ember::File>::iterator file = vault.files.find(shot.file);
			if (file == vault.files.end() || file->second.Needs() != step.needs || !file->second.asset.empty() ||
				file->second.name != key + ".png")
				return false;
			try
			{
				std::filesystem::path path = vault.Path(file->second);
				return fs::is_regular_file(path) && fs::file_size(path) == bytes.size() && GameFiles::Read(path) == bytes;
			}
			catch (const std::exception&)
			{
				return false;
			}
		};
		std::vector<Ember::Screenshot>::iterator pending = std::ranges::find_if(turn.screenshots, same);
		const Ember::Screenshot* previous = Recent(chat, name);
		bool unchanged = pending != turn.screenshots.end() || (previous && same(*previous));
		int64_t now = std::time(nullptr);
		std::tm local{};
		localtime_s(&local, &now);
		char stamp[32]{};
		std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
		std::string source = std::move(step.result);
		step.result = std::format("Captured {} | {} | {} x {} | {}", name, mode, image.width, image.height, stamp);
		if (!source.empty())
			step.result += " | " + source;
		if (unchanged)
			step.result += " | Unchanged, reused the image.";
		if (!unchanged)
			turn.repeatedCapturesOnly = false;
		const bool save = step.args.value("save", false);
		if (pending != turn.screenshots.end())
			pending->save |= save;
		else
		{
			Screenshot shot{{key + ".png", "image/png", std::move(bytes)}, step.needs, save, name};
			if (unchanged && previous)
				shot.file = previous->file;
			if (!save && shot.file.empty())
				step.captureId = shot.captureId = nextCapture++;
			turn.screenshots.push_back(std::move(shot));
		}
		return true;
	}

	void ChatSession::FinishCaptures(Conversation& chat)
	{
		Ember::Turn& turn = chat.turns.back();
		FileIds created;
		const size_t original = turn.generated.size();
		try
		{
			for (Ember::Screenshot& shot : turn.screenshots)
			{
				if (!shot.save)
					continue;
				if (shot.file.empty())
				{
					Ember::File& file = vault.Store(shot.image.name, shot.image.bytes);
					file.sourceWindows = shot.source;
					shot.file = file.id;
					created.push_back(file.id);
				}
				if (!std::ranges::contains(turn.generated, shot.file))
					turn.generated.push_back(shot.file);
			}
			if (turn.generated.size() != original && !SaveVault())
				throw std::runtime_error("Vault save failed.");
		}
		catch (...)
		{
			turn.generated.resize(original);
			for (std::string& id : created)
			{
				try
				{
					vault.Erase(id);
				}
				catch (...)
				{
				}
			}
			throw std::runtime_error("Cannot save the screenshots in Ember's Vault.");
		}
		for (Ember::Screenshot& shot : turn.screenshots)
		{
			std::erase_if(chat.recentCaptures, [&](const Screenshot& old)
			{
				return old.window == shot.window;
			});
			// Saved screenshots use their stable ID. Only internal shots need a memory copy.
			if (shot.file.empty())
				chat.recentCaptures.push_back(shot);
			else
				chat.recentCaptures.push_back({{}, shot.source, true, shot.window, shot.file});
		}
		if (turn.repeatedCapturesOnly)
		{
			turn.plan.followUp = false;
			turn.messages.assistant = turn.screenshots.size() == 1 ? "The screenshot is unchanged." : "The screenshots are unchanged.";
		}
		if (!turn.plan.followUp)
			turn.screenshots.clear();
	}
}

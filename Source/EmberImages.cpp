#include "EmberMedia.h"
#include "EmberHttp.h"
#include "LSUUID.h"
#include <algorithm>
#include <thread>

namespace Ember
{
	bool WantsImage(const std::string& text)
	{
		auto prompt = LowerCase(text);
		if (prompt.starts_with("/image ")) return true;
		if (prompt.contains("how ") || prompt.contains("explain ") || prompt.contains("don't ") ||
			prompt.contains("do not ") || prompt.contains("script") || prompt.contains("shader") ||
			prompt.contains("rotate") || prompt.contains("in the scene") || prompt.contains("import ")) return false;
		for (auto verb : {"generate ", "draw ", "paint ", "create ", "make ", "edit "})
		{
			auto pos = prompt.find(verb);
			if (pos == prompt.npos || pos > 32) continue;
			for (auto noun : {"image", "picture", "illustration", "portrait", "texture", "sprite", "concept art", "logo", "icon", "artwork", "wallpaper"})
			{
				if (prompt.find(noun, pos) != prompt.npos) return true;
			}
			if (std::string_view(verb) == "draw " || std::string_view(verb) == "paint ") return true;
		}
		return false;
	}

	namespace
	{
		std::string Escape(const std::string& value)
		{
			constexpr char hex[] = "0123456789ABCDEF";
			std::string result;
			for (unsigned char c : value)
			{
				if (std::isalnum(c) || c == '_' || c == '-' || c == '.') result += c;
				else
				{
					result += '%';
					result += hex[c >> 4];
					result += hex[c & 15];
				}
			}
			return result;
		}

		struct Form
		{
			std::string boundary = "Ember-" + LS_UUID::Generate(), body;
			void Part(std::string name, const std::string& value, const std::string& mime = {})
			{
				body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"";
				if (!mime.empty()) body += "; filename=\"reference.png\"\r\nContent-Type: " + mime;
				body += "\r\n\r\n" + value + "\r\n";
			}
			std::string Finish() { return body + "--" + boundary + "--\r\n"; }
			std::string GetType() { return "multipart/form-data; boundary=" + boundary; }
		};

		void SaveImage(Result& result, std::string bytes)
		{
			std::string ext;
			if (bytes.starts_with("\x89PNG\r\n\x1a\n")) ext = ".png";
			else if (bytes.starts_with("\xff\xd8\xff")) ext = ".jpg";
			else if (bytes.size() >= 12 && bytes.starts_with("RIFF") && bytes.substr(8, 4) == "WEBP") ext = ".webp";
			else throw std::runtime_error("The image provider did not return a supported image.");
			if (ext != ".webp") Decode(bytes, 32);
			result.files.push_back({"Image " + std::to_string(result.files.size() + 1) + ext, {}, std::move(bytes)});
		}
	}

	void GenerateImages(const Profile& profile, const std::string& key, const Request& request,
		std::stop_token stop, unsigned& status, Result& result, const std::function<void(RequestPhase)>& progress)
	{
		using namespace std::chrono_literals;
		const auto& opt = *request.image;
		if (opt.count < 1 || opt.count > 4 || opt.model.empty() || (profile.provider != Provider::OpenAI && !Local(profile.provider)))
		{
			throw std::runtime_error("Choose an image provider and between one and four images.");
		}
		auto call = [&](std::string path, std::string body = {}, std::string type = "application/json")
		{
			std::string data;
			const bool polling = path.starts_with("/history/");
			const bool image = !opt.comfy || path.starts_with("/view?");
			if (!polling) progress(RequestPhase::Sending);
			Http(profile, key, path, body, stop, status, [&](std::string_view bytes)
			{
				if (image) progress(RequestPhase::ReceivingImage);
				data.append(bytes);
			}, type, {}, [&]
			{
				if (!polling) progress(image ? RequestPhase::WaitingForImage : RequestPhase::Waiting);
			});
			if (!polling) progress(RequestPhase::Processing);
			return data;
		};
		if (!opt.comfy)
		{
			Json fields = {{"prompt", request.input}, {"model", opt.model}, {"n", opt.count}, {"size", opt.size}};
			if (opt.quality != "auto") fields["quality"] = opt.quality;
			if (opt.transparent) fields["background"] = "transparent";
			if (!opt.model.starts_with("gpt-image") && opt.model != "chatgpt-image-latest") fields["response_format"] = "b64_json";
			std::string response;
			if (request.attachments.empty()) response = call("/v1/images/generations", fields.dump());
			else
			{
				Form form;
				for (auto& [k, v] : fields.items())
				{
					form.Part(k, v.is_string() ? v.get<std::string>() : v.dump());
				}
				for (auto& a : request.attachments)
				{
					form.Part("image[]", a.bytes, a.mime);
				}
				response = call("/v1/images/edits", form.Finish(), form.GetType());
			}
			auto data = Json::parse(response);
			for (auto& item : data.at("data"))
			{
				if (!item.contains("b64_json")) throw std::runtime_error("Image generation requires a provider that returns image bytes.");
				SaveImage(result, Unbase64(item.at("b64_json").get<std::string>()));
			}
			if (data.contains("usage"))
			{
				auto& usage = data.at("usage");
				if (usage.contains("input_tokens")) result.usage.input = usage.at("input_tokens").get<uint64_t>();
				if (usage.contains("output_tokens")) result.usage.output = usage.at("output_tokens").get<uint64_t>();
			}
		}
		else
		{
			if (!Local(profile.provider) || request.attachments.size() > 1 || opt.transparent)
			{
				throw std::runtime_error("ComfyUI needs a local profile, at most one reference and an opaque background.");
			}
			int w = 0, h = 0;
			if (sscanf_s(opt.size.c_str(), "%dx%d", &w, &h) != 2 || w < 64 || h < 64 || w > 4096 || h > 4096)
			{
				throw std::runtime_error("Select a valid image size.");
			}
			Json graph;
			auto node = [&](const char* id, const char* type, Json inputs) { graph[id] = {{"class_type", type}, {"inputs", inputs}}; };
			node("1", "CheckpointLoaderSimple", {{"ckpt_name", opt.model}});
			node("2", "CLIPTextEncode", {{"clip", {"1", 1}}, {"text", request.input}});
			node("3", "CLIPTextEncode", {{"clip", {"1", 1}}, {"text", ""}});
			if (request.attachments.empty()) node("4", "EmptyLatentImage", {{"width", w}, {"height", h}, {"batch_size", opt.count}});
			else
			{
				Form form;
				form.Part("image", request.attachments.front().bytes, "image/png");
				auto upload = Json::parse(call("/upload/image", form.Finish(), form.GetType()));
				node("8", "LoadImage", {{"image", upload.at("name")}});
				node("9", "ImageScale", {{"image", {"8", 0}}, {"upscale_method", "bilinear"}, {"width", w}, {"height", h}, {"crop", "center"}});
				node("10", "VAEEncode", {{"pixels", {"9", 0}}, {"vae", {"1", 2}}});
				node("4", "RepeatLatentBatch", {{"samples", {"10", 0}}, {"amount", opt.count}});
			}
			node("5", "KSampler", {{"model", {"1", 0}}, {"positive", {"2", 0}}, {"negative", {"3", 0}}, {"latent_image", {"4", 0}}, {"seed", uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()) % 9007199254740991ULL}, {"cfg", 7}, {"steps", opt.quality == "low" ? 12 : opt.quality == "high" ? 36
																																																																												   : 24},
									  {"sampler_name", "euler"}, {"scheduler", "normal"}, {"denoise", request.attachments.empty() ? 1. : .65}});
			node("6", "VAEDecode", {{"samples", {"5", 0}}, {"vae", {"1", 2}}});
			node("7", "SaveImage", {{"images", {"6", 0}}, {"filename_prefix", "Ember"}});
			auto submitted = Json::parse(call("/prompt", Json{{"prompt", graph}}.dump()));
			auto id = submitted.at("prompt_id").get<std::string>();
			if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != id.npos) throw std::runtime_error("Invalid ComfyUI job ID.");
			const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(profile.timeout);
			progress(RequestPhase::WaitingForImage);
			while (!stop.stop_requested())
			{
				if (profile.timeout > 0 && std::chrono::steady_clock::now() > limit)
				{
					throw std::runtime_error("ComfyUI image generation timed out.");
				}
				std::this_thread::sleep_for(350ms);
				auto history = Json::parse(call("/history/" + id));
				progress(RequestPhase::WaitingForImage);
				if (!history.contains(id)) continue;
				auto& entry = history.at(id);
				if (!entry.contains("outputs") || !entry.at("outputs").contains("7"))
				{
					throw std::runtime_error("ComfyUI failed. Check the checkpoint and workflow.");
				}
				for (auto& file : entry.at("outputs").at("7").at("images"))
				{
					auto name = file.at("filename").get<std::string>();
					if (!ValidFileName(name) || !name.starts_with("Ember") || !file.value("subfolder", "").empty())
					{
						throw std::runtime_error("Invalid ComfyUI output.");
					}
					SaveImage(result, call("/view?type=output&filename=" + Escape(name)));
				}
				break;
			}
		}
		if (result.files.empty()) throw std::runtime_error("No images were returned.");
		result.text = result.files.size() == 1 ? "Generated an image." : "Generated " + std::to_string(result.files.size()) + " images.";
	}
}

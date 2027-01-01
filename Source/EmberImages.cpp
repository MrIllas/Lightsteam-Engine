#include "EmberMedia.h"
#include "Tools/NlohmannUtilities.h"
#include "EmberHttp.h"
#include "EmberProtocol.h"
#include "LSUUID.h"
#include <algorithm>
#include <thread>

namespace Ember
{
	bool WantsImage(const std::string& text)
	{
		std::string prompt = LowerCase(text);
		if (prompt.starts_with("/image "))
			return true;
		if (prompt.contains("how ") || prompt.contains("explain ") || prompt.contains("don't ") || prompt.contains("do not ") ||
			prompt.contains("script") || prompt.contains("shader") || prompt.contains("rotate") || prompt.contains("in the scene") ||
			prompt.contains("import "))
			return false;
		for (const char* verb : {"generate ", "draw ", "paint ", "create ", "make ", "edit "})
		{
			size_t pos = prompt.find(verb);
			if (pos == prompt.npos || pos > 32)
				continue;
			for (const char* noun :
				{"image", "picture", "illustration", "portrait", "texture", "sprite", "concept art", "logo", "icon", "artwork", "wallpaper"})
			{
				if (prompt.find(noun, pos) != prompt.npos)
					return true;
			}
			if (std::string_view(verb) == "draw " || std::string_view(verb) == "paint ")
				return true;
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
				if (std::isalnum(c) || c == '_' || c == '-' || c == '.')
					result += c;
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
				if (!mime.empty())
					body += "; filename=\"reference.png\"\r\nContent-Type: " + mime;
				body += "\r\n\r\n" + value + "\r\n";
			}
			std::string Finish()
			{
				return body + "--" + boundary + "--\r\n";
			}
			std::string GetType()
			{
				return "multipart/form-data; boundary=" + boundary;
			}
		};

		void SaveImage(Result& result, std::string bytes)
		{
			std::string ext;
			if (bytes.starts_with("\x89PNG\r\n\x1a\n"))
				ext = ".png";
			else if (bytes.starts_with("\xff\xd8\xff"))
				ext = ".jpg";
			else if (bytes.size() >= 12 && bytes.starts_with("RIFF") && bytes.substr(8, 4) == "WEBP")
				ext = ".webp";
			else
				throw std::runtime_error("The image provider did not return a supported image.");
			if (ext != ".webp")
				Decode(bytes, 32);
			result.files.push_back({"Image " + std::to_string(result.files.size() + 1) + ext, {}, std::move(bytes)});
		}

		void ReadImageUsage(const Json& data, Result& result)
		{
			nlohmann::json::const_iterator usage = data.find("usage");
			if (usage == data.end() || !usage->is_object())
				return;
			Ember::ResponseUsage& totals = result.usage;
			totals.input = Count(*usage, "input_tokens");
			if (!totals.input)
				totals.input = Count(*usage, "prompt_tokens");
			totals.output = Count(*usage, "output_tokens");
			if (!totals.output)
				totals.output = Count(*usage, "completion_tokens");
			totals.reportedTotal = Count(*usage, "total_tokens");
		}

		void ReadImageParts(const Json& parts, Result& result)
		{
			if (!parts.is_array())
				return;
			for (const nlohmann::json& part : parts)
			{
				if (!part.is_object())
					continue;
				if (part.contains("source") && part.value("type", "") == "image")
				{
					const nlohmann::json& source = part.at("source");
					if (source.value("type", "") == "base64")
					{
						SaveImage(result, Unbase64(source.at("data").get_ref<const std::string&>()));
					}
					continue;
				}
				nlohmann::json::const_iterator image = part.find("image_url");
				if (image == part.end())
					continue;
				const Json* value = &*image;
				if (value->is_object() && value->contains("url"))
					value = &value->at("url");
				if (!value->is_string())
					continue;
				std::string_view url = value->get_ref<const std::string&>();
				const size_t separator = url.find(";base64,");
				if (url.starts_with("data:image/") && separator != url.npos)
				{
					SaveImage(result, Unbase64(url.substr(separator + 8)));
				}
			}
		}
	}

	bool ImageOptions::Automatic() const
	{
		return native != ImageRoute::Unknown || (profile.empty() && model.empty() && !comfy);
	}

	std::string ResolveImageOptions(ImageOptions& options, const Profile* active)
	{
		if (!options.Automatic())
			return {};
		if (!active || active->model.empty())
			return "Select an active Ember model first.";
		if (UsesPlan(active->provider))
			return "This plan connection does not support image generation in Ember.";
		if (!Local(active->provider) && !active->hasKey)
			return "Ember's active profile needs an API key.";
		const Ember::ImageRoute route = active->ImageGeneration();
		if (route == ImageRoute::Unsupported)
			return "Ember cannot generate images with the active model and connection.";
		options.profile = active->id;
		options.model = active->model;
		options.native = route;
		return {};
	}

	const char* ImageWorkflow(const ImageOptions& options)
	{
		switch (options.native)
		{
			case ImageRoute::Responses:
				return "Ember (Responses API)";
			case ImageRoute::Images:
				return "Ember (Images API)";
			case ImageRoute::Chat:
				return "Ember (Chat Completions)";
			case ImageRoute::Messages:
				return "Ember (Messages API)";
			default:
				return options.comfy ? "ComfyUI" : "Images API";
		}
	}

	Json NativeImageRequest(const Request& request)
	{
		const Ember::ImageOptions& opt = request.image.value();
		if (opt.native == ImageRoute::Chat || opt.native == ImageRoute::Messages)
		{
			const bool messages = opt.native == ImageRoute::Messages;
			std::string prompt = "Generate one image";
			if (opt.count > 1)
				prompt = "Generate " + std::to_string(opt.count) + " separate images";
			prompt += " at " + opt.size;
			if (opt.quality != "auto")
				prompt += " with " + opt.quality + " quality";
			if (opt.transparent)
				prompt += " with a transparent background";
			prompt += ".\n" + request.input;
			Json content = Json::array({{{"type", "text"}, {"text", prompt}}});
			for (const Ember::Attachment& reference : request.attachments)
			{
				std::string data = Base64(reference.bytes);
				if (messages)
				{
					content.push_back({{"type", "image"}, {"source", {{"type", "base64"}, {"media_type", "image/png"}, {"data", data}}}});
				}
				else
					content.push_back({{"type", "image_url"}, {"image_url", {{"url", "data:image/png;base64," + data}}}});
			}
			Json body = {
				{"model", opt.model}, {"stream", false}, {"messages", Json::array({{{"role", "user"}, {"content", std::move(content)}}})}};
			if (messages)
				body["max_tokens"] = 4096;
			else
				body["modalities"] = {"image"};
			return body;
		}

		Json tool = {{"type", "image_generation"}, {"size", opt.size}, {"quality", opt.quality}, {"output_format", "png"}};
		if (opt.transparent)
			tool["background"] = "transparent";
		Json content = Json::array({{{"type", "input_text"}, {"text", request.input}}});
		for (const Ember::Attachment& reference : request.attachments)
		{
			content.push_back({{"type", "input_image"}, {"image_url", "data:image/png;base64," + Base64(reference.bytes)}});
		}
		std::string instructions = "Return one image using the image generation tool.";
		if (opt.count > 1)
		{
			instructions = "Return exactly " + std::to_string(opt.count) + " separate images. Call the image generation tool once per image.";
		}
		return {{"model", opt.model}, {"store", false}, {"stream", false}, {"instructions", instructions},
			{"input", Json::array({{{"role", "user"}, {"content", std::move(content)}}})}, {"tools", Json::array({tool})},
			{"tool_choice", {{"type", "image_generation"}}}, {"max_tool_calls", opt.count}};
	}

	void ReadNativeImages(const Json& response, Result& result)
	{
		ReadImageUsage(response, result);
		if (response.contains("choices"))
		{
			for (const nlohmann::json& choice : response.at("choices"))
			{
				const nlohmann::json& message = choice.at("message");
				if (message.contains("images"))
					ReadImageParts(message.at("images"), result);
				if (message.contains("content"))
					ReadImageParts(message.at("content"), result);
			}
		}
		else if (response.contains("content"))
			ReadImageParts(response.at("content"), result);
		else if (response.contains("output"))
		{
			for (const nlohmann::json& item : response.at("output"))
			{
				if (item.value("type", "") != "image_generation_call" || item.value("status", "") != "completed")
					continue;
				nlohmann::json::const_iterator data = item.find("result");
				if (data == item.end() || !data->is_string())
					continue;
				SaveImage(result, Unbase64(data->get_ref<const std::string&>()));
			}
		}
		if (result.files.empty())
			throw std::runtime_error("Ember's image tool returned no completed images.");
	}

	void GenerateImages(const Profile& profile, const std::string& key, const Request& request, std::stop_token stop, unsigned& status,
		Result& result, const std::function<void(RequestPhase)>& progress)
	{
		using namespace std::chrono_literals;
		const Ember::ImageOptions& opt = *request.image;
		if (opt.count < 1 || opt.count > 4 || opt.model.empty() || UsesPlan(profile.provider))
		{
			throw std::runtime_error("Choose an image provider and between one and four images.");
		}
		auto call = [&](std::string path, std::string body = {}, std::string type = "application/json")
		{
			std::string data;
			const bool polling = path.starts_with("/history/");
			const bool image = !opt.comfy || path.starts_with("/view?");
			if (!polling)
				progress(RequestPhase::Sending);
			Http(profile, key, path, body, stop, status,
				[&](std::string_view bytes)
			{
				if (image)
					progress(RequestPhase::ReceivingImage);
				data.append(bytes);
			}, type, request.sessionId, [&]
			{
				if (!polling)
					progress(image ? RequestPhase::WaitingForImage : RequestPhase::Waiting);
			});
			if (!polling)
				progress(RequestPhase::Processing);
			return data;
		};
		if (opt.Automatic() && (opt.native != profile.ImageGeneration() || opt.native == ImageRoute::Unsupported))
		{
			throw std::runtime_error("Ember's image capabilities changed. Review the image request again.");
		}
		if (opt.Automatic() && opt.native != ImageRoute::Images)
		{
			const std::string path = GenerationPath(profile.provider, result.openCodeRoute, opt.native);
			nlohmann::json response = Json::parse(call(path, NativeImageRequest(request).dump()));
			ReadNativeImages(response, result);
		}
		else if (!opt.comfy)
		{
			Json fields = {{"prompt", request.input}, {"model", opt.model}, {"n", opt.count}, {"size", opt.size}};
			if (opt.quality != "auto")
				fields["quality"] = opt.quality;
			if (opt.transparent)
				fields["background"] = "transparent";
			if (!UsesResponses(profile.provider))
				fields["response_format"] = "b64_json";
			const std::string path = GenerationPath(profile.provider, result.openCodeRoute, ImageRoute::Images, !request.attachments.empty());
			std::string response;
			if (request.attachments.empty())
				response = call(path, fields.dump());
			else
			{
				Form form;
				for (const NlohmannUtilities::Item<nlohmann::json>& kEntry : fields.items())
				{
					const std::string& k = kEntry.key();
					nlohmann::json& v = kEntry.value();
					form.Part(k, v.is_string() ? v.get<std::string>() : v.dump());
				}
				for (const Ember::Attachment& a : request.attachments)
				{
					form.Part("image[]", a.bytes, a.mime);
				}
				response = call(path, form.Finish(), form.GetType());
			}
			nlohmann::json data = Json::parse(response);
			for (nlohmann::json& item : data.at("data"))
			{
				if (!item.contains("b64_json"))
					throw std::runtime_error("Image generation requires a provider that returns image bytes.");
				SaveImage(result, Unbase64(item.at("b64_json").get<std::string>()));
			}
			ReadImageUsage(data, result);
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
			auto node = [&](const char* id, const char* type, Json inputs)
			{
				graph[id] = {{"class_type", type}, {"inputs", inputs}};
			};
			node("1", "CheckpointLoaderSimple", {{"ckpt_name", opt.model}});
			node("2", "CLIPTextEncode", {{"clip", {"1", 1}}, {"text", request.input}});
			node("3", "CLIPTextEncode", {{"clip", {"1", 1}}, {"text", ""}});
			if (request.attachments.empty())
				node("4", "EmptyLatentImage", {{"width", w}, {"height", h}, {"batch_size", opt.count}});
			else
			{
				Form form;
				form.Part("image", request.attachments.front().bytes, "image/png");
				nlohmann::json upload = Json::parse(call("/upload/image", form.Finish(), form.GetType()));
				node("8", "LoadImage", {{"image", upload.at("name")}});
				node("9", "ImageScale", {{"image", {"8", 0}}, {"upscale_method", "bilinear"}, {"width", w}, {"height", h}, {"crop", "center"}});
				node("10", "VAEEncode", {{"pixels", {"9", 0}}, {"vae", {"1", 2}}});
				node("4", "RepeatLatentBatch", {{"samples", {"10", 0}}, {"amount", opt.count}});
			}
			node("5", "KSampler",
				{{"model", {"1", 0}}, {"positive", {"2", 0}}, {"negative", {"3", 0}}, {"latent_image", {"4", 0}},
					{"seed", uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()) % 9007199254740991ULL}, {"cfg", 7},
					{"steps",
						opt.quality == "low"		? 12
							: opt.quality == "high" ? 36
													: 24},
					{"sampler_name", "euler"}, {"scheduler", "normal"}, {"denoise", request.attachments.empty() ? 1. : .65}});
			node("6", "VAEDecode", {{"samples", {"5", 0}}, {"vae", {"1", 2}}});
			node("7", "SaveImage", {{"images", {"6", 0}}, {"filename_prefix", "Ember"}});
			nlohmann::json submitted = Json::parse(call("/prompt", Json{{"prompt", graph}}.dump()));
			std::string id = submitted.at("prompt_id").get<std::string>();
			if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != id.npos)
				throw std::runtime_error("Invalid ComfyUI job ID.");
			const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + std::chrono::seconds(profile.timeout);
			progress(RequestPhase::WaitingForImage);
			while (!stop.stop_requested())
			{
				if (profile.timeout > 0 && std::chrono::steady_clock::now() > limit)
				{
					throw std::runtime_error("ComfyUI image generation timed out.");
				}
				std::this_thread::sleep_for(350ms);
				nlohmann::json history = Json::parse(call("/history/" + id));
				progress(RequestPhase::WaitingForImage);
				if (!history.contains(id))
					continue;
				nlohmann::json& entry = history.at(id);
				if (!entry.contains("outputs") || !entry.at("outputs").contains("7"))
				{
					throw std::runtime_error("ComfyUI failed. Check the checkpoint and workflow.");
				}
				for (nlohmann::json& file : entry.at("outputs").at("7").at("images"))
				{
					std::string name = file.at("filename").get<std::string>();
					if (!ValidFileName(name) || !name.starts_with("Ember") || !file.value("subfolder", "").empty())
					{
						throw std::runtime_error("Invalid ComfyUI output.");
					}
					SaveImage(result, call("/view?type=output&filename=" + Escape(name)));
				}
				break;
			}
		}
		if (result.files.empty())
			throw std::runtime_error("No images were returned.");
		result.text = result.files.size() == 1 ? "Generated an image." : "Generated " + std::to_string(result.files.size()) + " images.";
		if (opt.Automatic() && result.files.size() < size_t(opt.count))
		{
			result.text = "Generated " + std::to_string(result.files.size()) + " of " + std::to_string(opt.count) + " requested images.";
		}
	}
}

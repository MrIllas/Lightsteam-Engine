#include "EmberProtocol.h"
#include "EmberWeb.h"
#include "EmberVault.h"
#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace Ember
{
	using Json = nlohmann::json;

	bool SameConnection(const Profile& left, const Profile& right)
	{
		return left.provider == right.provider && left.endpoint == right.endpoint && left.chatGPTAccount == right.chatGPTAccount;
	}

	bool UsesResponses(Provider provider)
	{
		return provider == Provider::OpenAI || provider == Provider::ChatGPT;
	}

	bool UsesPlan(Provider provider)
	{
		return provider == Provider::ChatGPT || provider == Provider::ClaudeCode;
	}

	// Plan profiles can keep a dormant API key for an explicit switch back.
	Provider KeyProvider(Provider provider)
	{
		if (provider == Provider::ChatGPT)
			return Provider::OpenAI;
		if (provider == Provider::ClaudeCode)
			return Provider::Anthropic;
		return provider;
	}

	const ModelInfo& Profile::GetModelInfo() const
	{
		static const ModelInfo unknown;
		if (!models)
			return unknown;
		std::map<std::string, Ember::ModelInfo>::const_iterator it = models->find(model);
		return it == models->end() ? unknown : it->second;
	}

	std::vector<const Models::value_type*> Profile::ListedModels() const
	{
		std::vector<const Models::value_type*> result;
		if (!models)
			return result;
		result.reserve(models->size());
		for (const std::pair<const std::string, Ember::ModelInfo>& entry : *models)
			result.push_back(&entry);
		if (UsesPlan(provider))
		{
			std::ranges::sort(result, {}, [](const std::pair<const std::string, Ember::ModelInfo>* entry)
			{
				return entry->second.listOrder;
			});
		}
		return result;
	}

	unsigned Profile::Inputs() const
	{
		if (inputOverrides.contains(model))
			return inputOverrides.at(model);
		if (GetModelInfo().inputs)
			return GetModelInfo().inputs;
		if (provider == Provider::ClaudeCode || (provider == Provider::Anthropic && model.starts_with("claude-")))
			return Vision | Pdf;
		if (UsesResponses(provider))
		{
			for (const char* family : {"gpt-4o", "gpt-4.1", "gpt-5", "gpt-6", "o3", "o4"})
			{
				if (model.starts_with(family))
					return Vision | Pdf;
			}
		}
		return 0;
	}

	static ImageRoute DefaultGenerationRoute(Provider provider)
	{
		if (UsesResponses(provider))
			return ImageRoute::Responses;
		if (provider == Provider::Anthropic)
			return ImageRoute::Messages;
		return ImageRoute::Chat;
	}

	ImageRoute Profile::ImageGeneration() const
	{
		if (UsesPlan(provider))
			return ImageRoute::Unsupported;
		ImageRoute reported = GetModelInfo().imageRoute;
		if (reported != ImageRoute::Unknown)
			return reported;

		// Sparse catalogs can omit capabilities. Only try protocols with an explicit image request.
		ImageRoute protocol = DefaultGenerationRoute(provider);
		if (protocol == ImageRoute::Messages)
			return ImageRoute::Unsupported;
		return protocol;
	}

	uint64_t Profile::ContextWindow() const
	{
		const std::map<std::string, uint64_t>::const_iterator custom = windowOverrides.find(model);
		return custom == windowOverrides.end() ? GetModelInfo().contextWindow : custom->second;
	}

	const std::string& Profile::ModelName() const
	{
		const std::string& name = GetModelInfo().name;
		return name.empty() ? model : name;
	}

	std::string ModelInfo::Description(const std::string& id) const
	{
		std::string text = name.empty() || name == id ? id : name + "\n" + id;
		if (!revision.empty())
			text += "\nRevision  " + revision;
		if (contextWindow)
			text += "\nContext window  " + std::to_string(contextWindow);
		if (maxOutput)
			text += "\nMaximum output  " + std::to_string(maxOutput);
		if (!efforts.empty())
		{
			text += "\nReasoning effort ";
			for (const std::string& level : efforts)
			{
				text += " " + level;
			}
		}
		if (!defaultEffort.empty())
			text += "\nDefault effort  " + defaultEffort;
		return text;
	}

	// Unknown model IDs are still usable with provider defaults.
	static std::vector<std::string> SupportedEfforts(const Profile& profile)
	{
		const std::string& id = profile.model;
		const Ember::ModelInfo& info = profile.GetModelInfo();
		if (id.empty() || Local(profile.provider) || info.effortUnsupported)
			return {};
		const std::vector<std::string>& levels = info.efforts;
		if (!levels.empty() || info.thinkingToggle)
		{
			std::vector<std::string> options = levels;
			if ((profile.provider == Provider::DeepSeek || info.thinkingToggle) && !std::ranges::contains(options, "none"))
			{
				options.insert(options.begin(), "none");
			}
			return options;
		}
		if (profile.provider == Provider::DeepSeek)
		{
			if (id == "deepseek-flash" || id == "deepseek-v4-pro")
				return {"none", "low", "high", "max"};
		}
		if (profile.provider == Provider::OpenCode && profile.endpoint == DefaultEndpoint(Provider::OpenCode))
		{
			if (id == "deepseek-v4.1-flash")
				return {"none", "low", "high", "max"};
			if (id == "deepseek-v4-pro")
				return {"none", "high", "max"};
		}
		if (profile.provider == Provider::ClaudeCode && (id == "sonnet" || id == "opus" || id == "fable"))
			return {"low", "medium", "high", "xhigh", "max"};
		if (KeyProvider(profile.provider) == Provider::Anthropic)
		{
			if (id.starts_with("claude-opus-4-5") || id.starts_with("claude-sonnet-4-6"))
			{
				return {"low", "medium", "high"};
			}
			if (id.starts_with("claude-opus-4-6"))
			{
				return {"low", "medium", "high", "max"};
			}
			if (id.starts_with("claude-opus-4-7") || id.starts_with("claude-opus-4-8") || id.starts_with("claude-opus-5") ||
				id.starts_with("claude-sonnet-5") || id.starts_with("claude-haiku-5") || id.starts_with("claude-fable-5") ||
				id.starts_with("claude-mythos-5"))
			{
				return {"low", "medium", "high", "xhigh", "max"};
			}
		}
		if (UsesResponses(profile.provider))
		{
			if (id.starts_with("gpt-6.3-astra"))
				return {"low", "medium", "high", "xhigh", "max"};
			if (id.starts_with("gpt-6"))
				return {"low", "medium", "high", "xhigh"};
			if (id.starts_with("gpt-5.1"))
				return {"none", "low", "medium", "high"};
			if (id.starts_with("gpt-5."))
				return {"none", "low", "medium", "high", "xhigh"};
			if (id.starts_with("gpt-5"))
				return {"minimal", "low", "medium", "high"};
			if (id.starts_with("o1") || id.starts_with("o3") || id.starts_with("o4"))
			{
				return {"low", "medium", "high"};
			}
		}
		return {};
	}

	std::vector<std::string> ReasoningOptions(const Profile& profile)
	{
		if (profile.discoveryFailed)
			return {};
		std::vector<std::string> options = SupportedEfforts(profile);
		std::map<std::string, std::vector<std::string>>::const_iterator blocked = profile.rejectedEfforts.find(profile.model);
		if (blocked != profile.rejectedEfforts.end())
		{
			std::erase_if(options, [&](const std::string& value)
			{
				return std::ranges::contains(blocked->second, value);
			});
		}
		return options;
	}

	void Profile::RestoreEffort()
	{
		std::map<std::string, std::string>::iterator saved = modelEfforts.find(model);
		reasoning = saved == modelEfforts.end() ? "" : saved->second;
		if (!reasoning.empty() && reasoning != "default" && !std::ranges::contains(ReasoningOptions(*this), reasoning))
		{
			reasoning.clear();
		}
		if (!SupportsTemperature(*this))
			temperature = -1;
	}

	std::string EffortLabel(std::string value)
	{
		if (value.empty())
			return "Automatic";
		if (value == "default")
			return "Provider default";
		if (value == "none")
			return "Off";
		if (value == "xhigh")
			return "Extra high";
		if (value[0] >= 'a' && value[0] <= 'z')
			value[0] -= 'a' - 'A';
		return value;
	}

	std::string EffortPreview(const Profile* profile)
	{
		if (!profile || profile->discoveryFailed || profile->model.empty())
			return "Unknown";
		if (!ReasoningOptions(*profile).empty())
			return EffortLabel(profile->reasoning);
		if (!Local(profile->provider) && (!profile->models || !profile->models->contains(profile->model)))
			return "Unknown";
		return "Unsupported";
	}

	std::string AutomaticEffort(const Profile& profile, std::string_view target)
	{
		if (!profile.reasoning.empty())
			return {};
		const std::vector<std::string> options = ReasoningOptions(profile);
		constexpr std::string_view levels[] = {"minimal", "low", "medium", "high", "xhigh", "max"};
		const std::string_view* const desired = std::ranges::find(levels, target);
		if (desired == std::end(levels))
			return {};
		std::string closest;
		int distance = 100;
		for (const std::string_view* level = std::begin(levels); level != std::end(levels); ++level)
		{
			const int gap = std::abs(int(level - desired));
			if (gap < distance && std::ranges::contains(options, *level))
			{
				closest = *level;
				distance = gap;
			}
		}
		return closest;
	}

	bool SupportsTemperature(const Profile& profile)
	{
		const std::string& id = profile.model;
		switch (profile.provider)
		{
			case Provider::ClaudeCode:
			case Provider::ChatGPT:
				return false;
			case Provider::OpenAI:
				return id.starts_with("gpt-4") || id.starts_with("gpt-3.5") ||
					(profile.reasoning == "none" &&
						(id.starts_with("gpt-5.1") || id.starts_with("gpt-5.2") || id.starts_with("gpt-5.3") || id.starts_with("gpt-5.4")));
			case Provider::Anthropic:
				return id.starts_with("claude-3") || id.starts_with("claude-sonnet-4") || id.starts_with("claude-haiku-4") ||
					(id.starts_with("claude-opus-4") && !id.starts_with("claude-opus-4-7") && !id.starts_with("claude-opus-4-8"));
			case Provider::DeepSeek:
				return profile.reasoning == "none";
			default:
				return true;
		}
	}

	std::string ModelsPath(Provider provider, const std::string& cursor)
	{
		if (provider == Provider::DeepSeek)
			return "/models";
		if (provider == Provider::OpenCode)
			return "/inference/v1/models";
		if (cursor.empty())
			return "/v1/models";
		std::string path = provider == Provider::Anthropic ? "/v1/models?after_id=" : "/v1/models?after=";
		for (unsigned char c : cursor)
		{
			if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.')
				path += c;
			else
			{
				static constexpr char hex[] = "0123456789ABCDEF";
				path += '%';
				path += hex[c >> 4];
				path += hex[c & 15];
			}
		}
		return path;
	}

	static std::string Label(const Json& entry, const char* field)
	{
		nlohmann::json::const_iterator it = entry.find(field);
		if (it == entry.end())
			return {};
		if (it->is_number_unsigned())
			return it->dump();
		if (!it->is_string())
			return {};
		const std::string& value = it->get_ref<const std::string&>();
		return value.find_first_of("\r\n\0", 0, 3) == value.npos ? value : std::string{};
	}

	std::optional<uint64_t> Count(const Json& data, const char* field)
	{
		nlohmann::json::const_iterator it = data.find(field);
		if (it == data.end() || !it->is_number_unsigned())
			return std::nullopt;
		return it->get<uint64_t>();
	}

	bool EffortRejected(const Json& data)
	{
		const nlohmann::json& response = data.contains("response") ? data.at("response") : data;
		const nlohmann::json& error = response.contains("error") ? response.at("error") : response;
		const std::string param = Label(error, "param");
		const std::string code = Label(error, "code");
		if (code != "unsupported_parameter" && code != "unsupported_value" && code != "invalid_value" && code != "invalid_parameter" &&
			code != "invalid_request_error" && (!code.empty() || Label(error, "type") != "invalid_request_error"))
			return false;
		if (param == "reasoning_effort" || param == "reasoning.effort" || param == "output_config.effort" || param == "thinking.type" ||
			param == "thinking" || param == "reasoning")
			return true;
		if (!param.empty())
			return false;
		const std::string message = Label(error, "message");
		return message.starts_with("output_config.effort:") || message.starts_with("reasoning_effort:") ||
			message.starts_with("reasoning.effort:") || message.starts_with("thinking.type:");
	}

	// Error messages and even arbitrary field values can echo prompts or credentials.
	// Only emit identifiers we recognize, with our own explanation.
	std::string ProviderError(const Json& data, const char* fallback)
	{
		const nlohmann::json& response = data.contains("response") ? data.at("response") : data;
		const nlohmann::json& error = response.contains("error") ? response.at("error") : response;
		static constexpr struct ErrorReason
		{
			const char* code;
			const char* reason;
		} reasons[] = {{"subscription_sharing_user_not_eligible", "ChatGPT plan usage is unavailable for this account or workspace."},
			{"subscription_sharing_usage_limit_exceeded",
				"ChatGPT limit reached. Open Manage usage in Ember settings to check your plan and app limits."},
			{"subscription_sharing_usage_unavailable", "ChatGPT usage could not be checked. Try again later."},
			{"subscription_sharing_unsupported_capability", "ChatGPT plan usage does not support this request option."},
			{"subscription_sharing_route_not_supported", "ChatGPT plan usage does not support this endpoint."},
			{"subscription_sharing_invalid_user", "Check the selected ChatGPT account and sign in again."},
			{"unsupported_parameter", "This model does not support this parameter."},
			{"unsupported_value", "This model does not support the supplied parameter value."},
			{"invalid_value", "The provider rejected the supplied parameter value."},
			{"missing_required_parameter", "A required parameter is missing."},
			{"invalid_request_error", "The provider rejected the request. Check the model and parameters."},
			{"model_not_found", "The model is unavailable or this account lacks access."},
			{"not_found_error", "The requested resource was not found."},
			{"context_length_exceeded", "The request exceeds the model's context limit."},
			{"invalid_api_key", "The provider rejected the API key."},
			{"authentication_error", "The provider could not authenticate this request."},
			{"permission_error", "This account lacks permission for the operation."},
			{"insufficient_quota", "The account has insufficient quota."}, {"rate_limit_exceeded", "The provider's rate limit was exceeded."},
			{"rate_limit_error", "The provider's rate limit was exceeded."},
			{"overloaded_error", "The provider is overloaded. Try again later."},
			{"server_error", "The provider reported an internal server error."}, {"api_error", "The provider reported an internal API error."}};
		std::string reason = fallback;
		for (const char* field : {"code", "type"})
		{
			const nlohmann::json::const_iterator value = error.find(field);
			if (value == error.end() || !value->is_string())
				continue;
			const ErrorReason* const match = std::ranges::find_if(reasons, [&](const ErrorReason& item)
			{
				return *value == item.code;
			});
			if (match == std::end(reasons))
				continue;
			reason = match->reason;
			reason += field == std::string_view("code") ? "\nError code: " : "\nError type: ";
			reason += match->code;
			break;
		}
		if (nlohmann::json::const_iterator param = error.find("param"); param != error.end())
		{
			for (const char* name : {"model", "temperature", "max_tokens", "max_output_tokens", "max_completion_tokens", "reasoning",
					 "reasoning.effort", "reasoning_effort", "output_config.effort", "thinking", "thinking.type", "stream", "stream_options",
					 "input", "instructions", "messages", "tools", "response_format", "text.format", "output_config.format", "store"})
			{
				if (*param == name)
				{
					reason += "\nParameter: ";
					reason += name;
					break;
				}
			}
		}
		return reason;
	}

	// Providers list inputs as a kind ("image") or as a kind with a format ("image/png").
	// A listed format only counts when Ember can send it. See Vault::append.
	static unsigned ReadInput(const Json& item)
	{
		if (!item.is_string())
			return 0;
		const std::string& value = item.get_ref<const std::string&>();
		const size_t slash = value.find('/');
		const std::string kind = value.substr(0, slash);
		const std::string format = slash == std::string::npos ? "*" : value.substr(slash + 1);
		const bool any = format == "*";

		if (kind == "vision")
			return Vision;
		if (kind == "image")
			return any || format == "png" ? Vision : 0;
		if (kind == "pdf" || value == "application/pdf")
			return Pdf;
		if (kind == "audio")
			return any || format == "wav" || format == "mpeg" || format == "mp3" ? Audio : 0;
		if (kind == "video")
			return any || format == "mp4" || format == "webm" ? Video : 0;
		return 0;
	}

	static unsigned ReadInputs(const Json& list)
	{
		unsigned inputs = 0;
		if (!list.is_array())
			return inputs;
		for (const nlohmann::json& item : list)
		{
			inputs |= ReadInput(item);
		}
		return inputs;
	}

	static bool Advertises(const Json& list, const char* name)
	{
		if (list.is_array())
		{
			for (const nlohmann::json& item : list)
			{
				if (item == name)
					return true;
				if (Label(item, "type") == name && (!item.contains("supported") || item.at("supported") == true))
					return true;
			}
		}
		if (!list.is_object())
			return false;
		nlohmann::json::const_iterator entry = list.find(name);
		if (entry == list.end())
			return false;
		if (entry->is_object())
			return !entry->contains("supported") || entry->at("supported") == true;
		return *entry == true;
	}

	static WebSupport ReadWebSupport(const Json& entry)
	{
		for (const char* key : {"/capabilities/server_tools/web_search/supported", "/capabilities/server_tools/web_search",
				 "/capabilities/web_search/supported", "/capabilities/web_search", "/supports_web_search"})
		{
			const Json::json_pointer path(key);
			if (entry.contains(path) && entry.at(path).is_boolean())
				return entry.at(path) == true ? WebSupport::Supported : WebSupport::Unsupported;
		}
		for (const char* key : {"supported_tools", "tools", "capabilities"})
		{
			if (!entry.contains(key))
				continue;
			const nlohmann::json& tools = entry.at(key);
			for (const char* tool : {"web_search", "deepseek_web_search"})
			{
				if (Advertises(tools, tool))
					return WebSupport::Supported;
				if (tools.contains(tool))
					return WebSupport::Unsupported;
				if (tools.is_array())
				{
					for (const nlohmann::json& item : tools)
					{
						if (Label(item, "type") == tool)
							return WebSupport::Unsupported;
					}
				}
			}
			if (std::string_view(key) == "supported_tools")
				return WebSupport::Unsupported;
		}
		return WebSupport::Unknown;
	}

	static ImageRoute ReadImageRoute(Provider provider, const Json& entry, unsigned inputs)
	{
		const nlohmann::json::const_iterator caps = entry.find("capabilities");
		if (entry.contains("supports_image_generation") && entry.at("supports_image_generation") == false)
		{
			return ImageRoute::Unsupported;
		}
		if (caps != entry.end() && caps->contains("image_generation") && !Advertises(*caps, "image_generation"))
		{
			return ImageRoute::Unsupported;
		}
		for (const char* key : {"supported_tools", "tools"})
		{
			if (entry.contains(key) && Advertises(entry.at(key), "image_generation"))
				return ImageRoute::Responses;
		}
		if (Label(entry, "task") == "text-to-image")
			return ImageRoute::Images;
		for (const char* key : {"supported_endpoints", "endpoints"})
		{
			nlohmann::json::const_iterator paths = entry.find(key);
			if (paths != entry.end() && (Advertises(*paths, "/v1/images/generations") || Advertises(*paths, "/images/generations")))
			{
				return ImageRoute::Images;
			}
		}
		if ((caps != entry.end() && Advertises(*caps, "image_generation")) ||
			(entry.contains("supports_image_generation") && entry.at("supports_image_generation") == true))
		{
			return DefaultGenerationRoute(provider);
		}
		for (const char* key : {"/output_modalities", "/modalities/output", "/architecture/output_modalities"})
		{
			const Json::json_pointer path(key);
			if (!entry.contains(path))
				continue;
			const nlohmann::json& outputs = entry.at(path);
			if (!outputs.is_array() && !outputs.is_object())
				continue;
			if (Advertises(outputs, "image") || Advertises(outputs, "image/png") || Advertises(outputs, "image/jpeg") ||
				Advertises(outputs, "image/webp"))
				return DefaultGenerationRoute(provider);
			return ImageRoute::Unsupported;
		}
		if (entry.contains("supported_tools") || (inputs & Vision))
			return ImageRoute::Unsupported;
		return ImageRoute::Unknown;
	}

	std::string ReadModels(Provider provider, const std::string& body, Models& models)
	try
	{
		const nlohmann::json page = Json::parse(body);
		if (page.contains("error") && !page.at("error").is_null())
		{
			throw std::runtime_error(ProviderError(page, "The provider could not list models."));
		}
		const bool plan = provider == Provider::ChatGPT;
		const nlohmann::json& data = page.at(plan ? "models" : "data");
		if (!data.is_array())
			throw std::runtime_error("Expected a list of models.");
		for (const nlohmann::json& entry : data)
		{
			if (plan && Label(entry, "visibility") != "list")
				continue;
			std::string id = entry.at(plan ? "slug" : "id").get<std::string>();
			if (id.empty() || id.find_first_of("\r\n\0", 0, 3) != std::string::npos)
				continue;
			if (provider == Provider::OpenCode)
			{
				if (Label(entry, "type") != "chat")
					continue;
				// Free chat models require OpenCode's own client.
				if (entry.value(Json::json_pointer("/cost/text/input/price"), -1.0) == 0 &&
					entry.value(Json::json_pointer("/cost/text/output/price"), -1.0) == 0)
					continue;
			}
			if (provider == Provider::Unsloth)
			{
				const std::string task = Label(entry, "task");
				if (task == "text-to-video" || task == "text-to-speech" || task == "automatic-speech-recognition" || task == "audio-to-audio")
					continue;
			}
			Ember::ModelInfo& info = models.insert_or_assign(id, ModelInfo{}).first->second;
			if (plan)
				info.listOrder = models.size();
			info.name = Label(entry, "display_name");
			if (info.name.empty())
				info.name = Label(entry, "name");
			info.revision = Label(entry, "revision");
			if (info.revision.empty())
				info.revision = Label(entry, "version");
			info.contextWindow = Count(entry, "context_window").value_or(0);
			if (provider == Provider::Anthropic)
			{
				info.contextWindow = Count(entry, "max_input_tokens").value_or(info.contextWindow);
			}
			if (provider == Provider::Unsloth)
			{
				info.contextWindow = Count(entry, "context_length").value_or(Count(entry, "max_context_length").value_or(info.contextWindow));
			}
			info.maxOutput = Count(entry, "max_output_tokens").value_or(0);
			if (provider == Provider::OpenCode)
			{
				if (nlohmann::json::const_iterator limit = entry.find("limit"); limit != entry.end())
				{
					info.contextWindow = Count(*limit, "context").value_or(0);
					info.maxOutput = Count(*limit, "output").value_or(0);
				}
			}
			for (const char* key : {"input_modalities", "capabilities"})
			{
				if (entry.contains(key))
					info.inputs |= ReadInputs(entry.at(key));
			}
			const nlohmann::json::const_iterator modalities = entry.find("modalities");
			if (modalities != entry.end() && modalities->is_object() && modalities->contains("input"))
			{
				info.inputs |= ReadInputs(modalities->at("input"));
			}
			info.imageRoute = ReadImageRoute(provider, entry, info.inputs);
			info.webSearch = ReadWebSupport(entry);
			const Json* levels = nullptr;
			if (provider == Provider::OpenCode)
			{
				const nlohmann::json::const_iterator api = entry.find("api");
				if (api != entry.end() && !api->contains("chat-completions"))
				{
					info.effortUnsupported = true;
					continue;
				}
				const Json::json_pointer reasoning("/capabilities/reasoning");
				const Json::json_pointer route("/api/chat-completions/capabilities/reasoning");
				if (!entry.contains(route) && !entry.contains(reasoning))
				{
					info.effortUnsupported = true;
					continue;
				}
				const nlohmann::json& support = entry.at(entry.contains(route) ? route : reasoning);
				if (!support.is_object() || (support.contains("supported") && support.at("supported") != true))
				{
					info.effortUnsupported = true;
					continue;
				}
				info.thinkingToggle = id.starts_with("deepseek-") && support.contains("toggle") && support.at("toggle") == true;
				if (support.contains("effort"))
					levels = &support.at("effort");
				if (!info.thinkingToggle && (!levels || !levels->is_array()))
					info.effortUnsupported = true;
				if (support.contains("default") && Label(support.at("default"), "type") == "effort")
				{
					info.defaultEffort = Label(support.at("default"), "value");
				}
			}
			else if (plan && entry.contains("supported_reasoning_levels"))
			{
				levels = &entry.at("supported_reasoning_levels");
				info.defaultEffort = Label(entry, "default_reasoning_level");
			}
			else if (nlohmann::json::const_iterator effort = entry.find("effort"); effort != entry.end() && effort->is_object())
			{
				info.defaultEffort = Label(*effort, "default_level");
				if (effort->contains("supported_levels"))
					levels = &effort->at("supported_levels");
			}
			if (!levels || !levels->is_array())
				continue;
			info.effortUnsupported = levels->empty() && !info.thinkingToggle;
			for (const nlohmann::json& level : *levels)
			{
				if (!level.is_string() && !(plan && level.is_object()))
					continue;
				const std::string value = level.is_string() ? level.get<std::string>() : Label(level, "effort");
				if (!value.empty() && value.size() <= 32 && value != "default" && value != "auto" &&
					value.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == value.npos && !std::ranges::contains(info.efforts, value))
				{
					info.efforts.push_back(value);
				}
			}
		}
		if ((provider == Provider::OpenAI || provider == Provider::Anthropic) && page.value("has_more", false))
		{
			std::string next = page.at("last_id").get<std::string>();
			if (next.empty() || data.empty())
				throw std::runtime_error("Invalid model list cursor.");
			return next;
		}
		return {};
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error("Invalid model list. Check the provider and server URL.");
	}

	static bool GoIncludesModel(const Json& catalog, const std::string& model)
	{
		const nlohmann::json& models = catalog.at("data");
		if (!models.is_array() || catalog.value("has_more", false) || catalog.contains("error"))
		{
			throw std::runtime_error("Incomplete OpenCode Go model list. No generation sent.");
		}

		bool hasChat = false;
		for (const nlohmann::json& entry : models)
		{
			const std::string& id = entry.at("id").get_ref<const std::string&>();
			const std::string& type = entry.at("type").get_ref<const std::string&>();
			if (id.empty() || type.empty() || id.find_first_of("\r\n\0", 0, 3) != id.npos)
			{
				throw std::runtime_error("Invalid OpenCode Go model. No generation sent.");
			}
			if (type == "chat")
			{
				hasChat = true;
				if (id == model)
				{
					return true;
				}
			}
		}
		if (!hasChat)
		{
			throw std::runtime_error("OpenCode Go returned no chat models. No generation sent.");
		}
		return false;
	}

	const char* PlanUsagePath(Provider provider)
	{
		return GetProviderDetails(provider).usagePath;
	}

	static PlanMeter ReadPercentMeter(const char* label, const Json& data)
	{
		PlanMeter meter;
		meter.label = label;
		const nlohmann::json& status = data.at("status");
		meter.limited = status == "rate-limited";
		if (!meter.limited && status != "ok")
		{
			throw std::runtime_error("Unknown plan usage status. No generation sent.");
		}
		const std::optional<uint64_t> percent = Count(data, "percent");
		if (percent && *percent <= 100)
		{
			meter.percent = static_cast<unsigned>(*percent);
		}
		std::istringstream input(Label(data, "resetsAt"));
		std::chrono::sys_time<std::chrono::milliseconds> reset;
		if (input >> std::chrono::parse("%FT%TZ", reset))
		{
			meter.resetsAt = std::chrono::floor<std::chrono::seconds>(reset);
		}
		return meter;
	}

	static PlanUsage ReadOpenCodePlanUsage(Provider provider, const Json& response)
	{
		const nlohmann::json& usage = response.at("usage");
		PlanUsage plan{provider, GetProviderDetails(provider).planName};
		plan.meters.push_back(ReadPercentMeter("5-hour window", usage.at("rolling")));
		plan.meters.push_back(ReadPercentMeter("Weekly", usage.at("weekly")));
		plan.meters.push_back(ReadPercentMeter("Monthly", usage.at("monthly")));
		plan.resetsAt = plan.meters.back().resetsAt;
		return plan;
	}

	static PlanUsage ReadDeepSeekPlanUsage(Provider provider, const Json& response)
	{
		PlanUsage plan{provider, GetProviderDetails(provider).planName};
		const nlohmann::json& balances = response.at("balance_infos");
		if (!balances.is_array() || balances.empty())
		{
			throw std::runtime_error("DeepSeek returned no account balance.");
		}
		for (const nlohmann::json& entry : balances)
		{
			const std::string currency = Label(entry, "currency");
			const std::string total = Label(entry, "total_balance");
			const std::string granted = Label(entry, "granted_balance");
			if (currency.empty() || total.empty() || granted.empty())
			{
				throw std::runtime_error("DeepSeek returned an incomplete balance.");
			}
			plan.meters.push_back({"Available", total + " " + currency});
			plan.meters.push_back({"Included grants", granted + " " + currency});
		}
		return plan;
	}

	PlanUsage ReadPlanUsage(Provider provider, const std::string& body)
	try
	{
		switch (provider)
		{
			case Provider::OpenCode:
				return ReadOpenCodePlanUsage(provider, Json::parse(body));
			case Provider::DeepSeek:
				return ReadDeepSeekPlanUsage(provider, Json::parse(body));
			default:
				throw std::runtime_error("This provider has no supported usage endpoint.");
		}
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error("Cannot read the provider's usage information.");
	}

	OpenCodeRoute CheckOpenCodePlan(
		const std::string& model, const std::function<std::string(const std::string&)>& get, std::optional<PlanUsage>& plan)
	try
	{
		plan.reset();
		plan = ReadPlanUsage(Provider::OpenCode, get(goUsagePath));

		if (!model.empty())
		{
			const nlohmann::json catalog = Json::parse(get("/inference/go/v1/models"));
			if (!GoIncludesModel(catalog, model))
			{
				return OpenCodeRoute::ModelNotIncluded;
			}
		}

		// Go enforces the workspace's Use balance setting when a limit is reached.
		const bool limited = std::ranges::any_of(plan->meters, &PlanMeter::limited);
		return limited ? OpenCodeRoute::GoLimited : OpenCodeRoute::Go;
	}
	catch (const GoEntitlementError&)
	{
		return OpenCodeRoute::NoSubscription;
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error("Cannot verify OpenCode Go coverage. No generation sent.");
	}

	std::string GenerationPath(Provider provider, OpenCodeRoute route, ImageRoute image, bool edit)
	{
		std::string base = "/v1";
		if (provider == Provider::OpenCode)
		{
			switch (route)
			{
				case OpenCodeRoute::Go:
				case OpenCodeRoute::GoLimited:
					base = "/inference/go/openai/v1";
					break;
				case OpenCodeRoute::NoSubscription:
				case OpenCodeRoute::ModelNotIncluded:
					base = "/inference/openai/v1";
					break;
				default:
					throw std::runtime_error("Check OpenCode Go coverage before generation.");
			}
		}
		if (image == ImageRoute::Unknown)
			image = DefaultGenerationRoute(provider);
		if (image == ImageRoute::Images)
			return base + (edit ? "/images/edits" : "/images/generations");
		if (image == ImageRoute::Responses)
			return base + "/responses";
		if (image == ImageRoute::Messages)
			return base + "/messages";
		if (provider == Provider::DeepSeek)
			return "/chat/completions";
		return base + "/chat/completions";
	}

	std::string Encode(const Profile& source, const Request& request)
	try
	{
		if (request.web)
			return EncodeWeb(source, request.input);
		Ember::Profile profile = source;
		if (request.omitEffort || profile.reasoning == "default")
			profile.reasoning.clear();
		else if (profile.reasoning.empty())
			profile.reasoning = request.automaticEffort;
		const bool openAI = UsesResponses(profile.provider);
		const bool plan = profile.provider == Provider::ChatGPT;
		if (plan)
		{
			profile.stream = true;
			profile.maxTokens = 0;
		}
		const bool claude = profile.provider == Provider::Anthropic;
		Json body = {{"model", profile.model}, {"stream", profile.stream}};
		if (profile.maxTokens > 0)
			body[openAI ? "max_output_tokens" : "max_tokens"] = profile.maxTokens;
		else if (claude)
			body["max_tokens"] = 4096; // Required by the Messages API.
		if (profile.temperature >= 0 && SupportsTemperature(profile))
			body["temperature"] = profile.temperature;
		if (!profile.reasoning.empty())
		{
			const std::vector<std::string> options = ReasoningOptions(profile);
			if (std::find(options.begin(), options.end(), profile.reasoning) == options.end())
			{
				throw std::runtime_error("Select a supported reasoning effort or use the model default.");
			}
			if (openAI)
				body["reasoning"]["effort"] = profile.reasoning;
			else if (claude)
				body["output_config"]["effort"] = profile.reasoning;
			else if (profile.provider == Provider::OpenCode && profile.model.starts_with("deepseek-") && profile.reasoning == "none")
			{
				body["thinking"]["type"] = "disabled";
			}
			else
				body["reasoning_effort"] = profile.reasoning;
		}

		std::string instructions = request.instructions;
		if (!request.feedback.empty())
			instructions += "\n" + request.feedback;
		if (!request.schema.is_null())
		{
			if (!request.schema.is_object())
				throw std::runtime_error("Expected a JSON Schema object.");
			Json format = {{"schema", request.schema}, {"name", "result"}, {"strict", true}};
			if (openAI)
			{
				format["type"] = "json_schema";
				body["text"]["format"] = format;
			}
			else if (claude)
			{
				body["output_config"]["format"] = {{"type", "json_schema"}, {"schema", request.schema}};
			}
			else if (profile.provider == Provider::DeepSeek)
			{
				// Chat Completions offers JSON mode, not server-enforced JSON Schema.
				body["response_format"] = {{"type", "json_object"}};
				instructions += "\nReturn only a JSON object following this schema:\n" + request.schema.dump();
			}
			else
				body["response_format"] = {{"type", "json_schema"}, {"json_schema", format}};
		}
		for (const Ember::Tool& tool : request.tools)
		{
			if (tool.name.empty() || !tool.parameters.is_object())
			{
				throw std::runtime_error("A tool needs a name and a JSON Schema object.");
			}
			Json def = {{"name", tool.name}, {"description", tool.description}, {claude ? "input_schema" : "parameters", tool.parameters}};
			if (openAI)
			{
				def["type"] = "function";
				def["strict"] = false;
			}
			else if (!claude)
				def = Json{{"type", "function"}, {"function", def}};
			body["tools"].push_back(std::move(def));
		}

		if (plan && body.contains("tools"))
		{
			nlohmann::json tools = std::move(body.at("tools"));
			body["tools"] = Json::array(
				{{{"type", "namespace"}, {"name", "ember"}, {"description", "Lightsteam editor actions"}, {"tools", std::move(tools)}}});
		}
		if (openAI)
			body["store"] = false;
		if (!instructions.empty())
		{
			if (openAI)
				body["instructions"] = instructions;
			else if (claude)
				body["system"] = instructions;
			else
				body["messages"].push_back({{"role", "system"}, {"content", instructions}});
		}
		if (openAI && !plan && request.history.empty() && request.attachments.empty())
			body["input"] = request.input;
		else
		{
			nlohmann::json& messages = body[openAI ? "input" : "messages"];
			for (const Ember::Exchange& exchange : request.history)
			{
				messages.push_back({{"role", "user"}, {"content", exchange.user}});
				messages.push_back({{"role", "assistant"}, {"content", exchange.assistant}});
			}
			Json content = request.input;
			if (!request.attachments.empty())
			{
				content = Json::array({{{"type", openAI ? "input_text" : "text"}, {"text", request.input}}});
				for (const Ember::Attachment& a : request.attachments)
				{
					std::string encoded = Base64(a.bytes);
					std::string uri = "data:" + a.mime + ";base64," + encoded;
					bool pdf = a.mime == "application/pdf";
					if (claude)
					{
						content.push_back({{"type", pdf ? "document" : "image"},
							{"source", {{"type", "base64"}, {"media_type", a.mime}, {"data", encoded}}}});
					}
					else if (openAI && pdf)
						content.push_back({{"type", "input_file"}, {"filename", a.name}, {"file_data", uri}});
					else if (openAI)
						content.push_back({{"type", "input_image"}, {"image_url", uri}});
					else if (pdf)
						content.push_back({{"type", "file"}, {"file", {{"filename", a.name}, {"file_data", uri}}}});
					else if (a.mime.starts_with("audio/"))
					{
						content.push_back(
							{{"type", "input_audio"}, {"input_audio", {{"data", encoded}, {"format", a.mime == "audio/wav" ? "wav" : "mp3"}}}});
					}
					else
					{
						const char* kind = a.mime.starts_with("video/") ? "video_url" : "image_url";
						content.push_back({{"type", kind}, {kind, {{"url", uri}}}});
					}
				}
			}
			messages.push_back({{"role", "user"}, {"content", std::move(content)}});
		}
		if (profile.stream && !openAI && !claude)
			body["stream_options"]["include_usage"] = true;
		return body.dump();
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error("Unable to serialize this AI request. Check the schema and UTF-8 input.");
	}

	Decoder::Decoder(
		const Profile& profile, Result& result, std::function<void(const std::string&)> onText, std::function<void(RequestPhase)> onActivity)
		: provider(profile.provider), result(result), onText(std::move(onText)), onActivity(std::move(onActivity)),
		  stream(profile.stream || profile.provider == Provider::ChatGPT)
	{
	}

	void Decoder::Signal(RequestPhase phase)
	{
		if (stream && onActivity)
			onActivity(phase);
	}

	void Decoder::Append(const std::string& text)
	{
		if (text.empty())
			return;
		Signal(RequestPhase::Writing);
		result.text += text;
		if (onText)
			onText(text);
	}

	// Providers report cumulative usage, including a final empty choices chunk in Chat Completions.
	void Decoder::ReadUsage(const Json& data)
	{
		nlohmann::json::const_iterator it = data.find("usage");
		if (it == data.end() || !it->is_object())
			return;
		const nlohmann::json& u = *it;
		Ember::ResponseUsage& totals = result.usage;
		if (std::optional<uint64_t> n = Count(u, "total_tokens"))
			totals.reportedTotal = n;
		if (provider == Provider::Anthropic)
		{
			if (std::optional<uint64_t> input = Count(u, "input_tokens"))
			{
				if (std::optional<uint64_t> cached = Count(u, "cache_read_input_tokens"))
					totals.cached = cached;
				totals.cacheWrite = Count(u, "cache_creation_input_tokens");
				totals.input = *input + totals.cached.value_or(0) + totals.cacheWrite.value_or(0);
			}
			if (std::optional<uint64_t> n = Count(u, "output_tokens"))
				totals.output = n;
			return;
		}

		const bool responses = UsesResponses(provider);
		if (std::optional<uint64_t> n = Count(u, responses ? "input_tokens" : "prompt_tokens"))
			totals.input = n;
		if (std::optional<uint64_t> n = Count(u, responses ? "output_tokens" : "completion_tokens"))
			totals.output = n;
		if (std::optional<uint64_t> n = Count(u, "prompt_cache_hit_tokens"))
			totals.cached = n;
		const nlohmann::json::const_iterator input = u.find(responses ? "input_tokens_details" : "prompt_tokens_details");
		const nlohmann::json::const_iterator output = u.find(responses ? "output_tokens_details" : "completion_tokens_details");
		if (input != u.end())
		{
			if (std::optional<uint64_t> n = Count(*input, "cached_tokens"))
				totals.cached = n;
			if (std::optional<uint64_t> n = Count(*input, "cache_write_tokens"))
				totals.cacheWrite = n;
		}
		if (output != u.end())
		{
			if (std::optional<uint64_t> n = Count(*output, "reasoning_tokens"))
				totals.reasoning = n;
		}
	}

	static std::string CallLabel(size_t index, const std::string& name)
	{
		std::string label = "Tool call " + std::to_string(index + 1);
		if (name == "engine_plan" || name == "task_checklist" || name == "discover_tools")
			label += " (" + name + ")";
		return label;
	}

	static Json Arguments(size_t index, const std::string& name, const std::string& bytes)
	{
		try
		{
			return Json::parse(bytes);
		}
		catch (const Json::parse_error& e)
		{
			throw InvalidReply(CallLabel(index, name) + " has invalid argument JSON.\nParser byte: " + std::to_string(e.byte) +
				"\nArgument bytes: " + std::to_string(bytes.size()) +
				"\nExpected: one complete JSON object with quoted keys and escaped strings.");
		}
		catch (const Json::exception&)
		{
			throw InvalidReply(CallLabel(index, name) + " has invalid JSON values. Return a JSON object with finite numbers.");
		}
	}

	void Decoder::Consume(const Json& data)
	{
		const std::string type = data.value("type", "");
		if (UsesResponses(provider) && data.contains("response"))
			ReadUsage(data.at("response"));
		if (result.web)
		{
			if (!stream)
				ReadWebSources(data, result);
			else if (type == "response.completed")
				ReadWebSources(data.at("response"), result);
		}
		if (type == "error" || type == "response.failed" || (data.contains("error") && !data.at("error").is_null()))
		{
			std::string reason = ProviderError(data, "The provider reported a generation error without a recognized code.");
			if (type == "error" || type == "response.failed")
				reason += "\nEvent: " + type;
			if (EffortRejected(data))
				throw RejectedEffort(reason);
			throw std::runtime_error(reason);
		}
		if (UsesResponses(provider))
		{
			if (type == "response.output_item.added" && data.contains("item") && data.at("item").is_object())
			{
				const nlohmann::json& item = data.at("item");
				if (item.contains("type") && item.at("type") == "reasoning")
					Signal(RequestPhase::Thinking);
				if (item.contains("type") && item.at("type") == "function_call")
					Signal(RequestPhase::PreparingAction);
			}
			if (type == "response.output_item.done")
				Signal(RequestPhase::Waiting);
			if (type == "response.reasoning_summary_text.delta" || type == "response.reasoning_text.delta")
			{
				Signal(RequestPhase::Thinking);
			}
			if (type == "response.function_call_arguments.delta")
				Signal(RequestPhase::PreparingAction);
			if (type == "response.output_text.delta")
				Append(data.at("delta"));
			if (type == "response.incomplete")
				throw std::runtime_error("Incomplete response. Check the output limit.");
			if (stream && type != "response.completed")
				return;

			// Completed Responses include all output items, including final, unfragmented tool arguments.
			const nlohmann::json& response = stream ? data.at("response") : data;
			if (!stream)
				ReadUsage(response);
			if (response.value("status", "completed") != "completed")
			{
				throw std::runtime_error("Response did not complete. Check the model and output limit.");
			}
			const bool readText = result.text.empty();
			for (const nlohmann::json& item : response.at("output"))
			{
				if (item.at("type") == "function_call")
				{
					const std::string& name = item.at("name").get_ref<const std::string&>();
					result.calls.push_back(
						{item.at("call_id"), name, Arguments(result.calls.size(), name, item.at("arguments").get_ref<const std::string&>())});
				}
				if (item.at("type") == "message")
				{
					for (const nlohmann::json& part : item.at("content"))
					{
						if (part.at("type") == "refusal")
							throw std::runtime_error("The model declined this request.");
						if (readText && part.at("type") == "output_text")
							Append(part.at("text"));
					}
				}
			}
			complete = true;
		}
		else if (provider == Provider::Anthropic)
		{
			ReadUsage(type == "message_start" ? data.at("message") : data);
			const nlohmann::json& status = type == "message_delta" ? data.at("delta") : data;
			if (status.contains("stop_reason"))
			{
				const nlohmann::json& reason = status.at("stop_reason");
				if (reason == "max_tokens" || reason == "model_context_window_exceeded")
				{
					throw std::runtime_error("Incomplete response. Check the context and output limits.");
				}
				if (reason == "refusal")
					throw std::runtime_error("The model declined this request.");
			}
			if (!stream)
			{
				for (const nlohmann::json& block : data.at("content"))
				{
					if (block.at("type") == "text")
						Append(block.at("text"));
					if (block.at("type") == "tool_use")
					{
						result.calls.push_back({block.at("id"), block.at("name"), block.at("input")});
					}
				}
				complete = true;
			}
			else if (type == "content_block_start")
			{
				const nlohmann::json& block = data.at("content_block");
				if (block.at("type") == "thinking")
					Signal(RequestPhase::Thinking);
				if (block.at("type") == "text")
					Append(block.at("text"));
				if (block.at("type") == "tool_use")
				{
					Signal(RequestPhase::PreparingAction);
					calls[data.at("index").get<int>()] = {block.at("id"), block.at("name"), {}};
				}
			}
			else if (type == "content_block_delta")
			{
				const nlohmann::json& delta = data.at("delta");
				if (delta.at("type") == "thinking_delta")
					Signal(RequestPhase::Thinking);
				if (delta.at("type") == "text_delta")
					Append(delta.at("text"));
				if (delta.at("type") == "input_json_delta")
				{
					Signal(RequestPhase::PreparingAction);
					calls[data.at("index").get<int>()].arguments += delta.at("partial_json").get_ref<const std::string&>();
				}
			}
			else if (type == "content_block_stop")
				Signal(RequestPhase::Waiting);
			else if (type == "message_stop")
				complete = true;
		}
		else
		{
			ReadUsage(data);
			for (const nlohmann::json& choice : data.at("choices"))
			{
				if (choice.value("index", 0) != 0)
					continue;
				if (choice.contains("finish_reason") && !choice.at("finish_reason").is_null())
				{
					const nlohmann::json& reason = choice.at("finish_reason");
					// The last usage-only chunk can follow a truncated answer.
					if (reason == "length")
						stopError = "Incomplete response. Increase the output limit.";
					else if (reason != "stop" && reason != "tool_calls")
					{
						stopError = "The model stopped before completing the request.";
					}
					if (stopError)
						continue;
				}
				const nlohmann::json& msg = choice.at(stream ? "delta" : "message");
				if (msg.contains("refusal") && !msg.at("refusal").is_null() && msg.at("refusal") != "")
				{
					throw std::runtime_error("The model declined this request.");
				}
				for (const char* key : {"reasoning_content", "reasoning"})
				{
					nlohmann::json::const_iterator it = msg.find(key);
					if (it != msg.end() && it->is_string() && !it->get_ref<const std::string&>().empty())
					{
						Signal(RequestPhase::Thinking);
						break;
					}
				}
				if (msg.contains("content") && !msg.at("content").is_null())
					Append(msg.at("content"));
				if (!msg.contains("tool_calls") || msg.at("tool_calls").is_null())
					continue;
				if (!msg.at("tool_calls").is_array())
				{
					throw std::runtime_error("Provider message expected an array in tool_calls.");
				}
				int index = 0;
				for (const nlohmann::json& item : msg.at("tool_calls"))
				{
					if (!item.is_object() || (item.contains("index") && !item.at("index").is_number_integer()))
					{
						throw std::runtime_error("Provider tool_calls expected objects with integer indices.");
					}
					const int slot = item.value("index", index++);
					if (slot < 0)
						throw std::runtime_error("Provider returned a negative tool call index.");
					Ember::Decoder::Call& call = calls[slot];
					if (!item.contains("function") || !item.at("function").is_object())
					{
						throw std::runtime_error(CallLabel(slot, call.name) + " expected a function object.");
					}
					auto fragment = [&](const Json& object, const char* key, std::string& target)
					{
						nlohmann::json::const_iterator it = object.find(key);
						if (it == object.end() || it->is_null())
							return;
						if (!it->is_string())
						{
							throw std::runtime_error(
								CallLabel(slot, call.name) + " expected string field " + key + ", received " + it->type_name() + ".");
						}
						target += it->get_ref<const std::string&>();
					};
					fragment(item, "id", call.id);
					fragment(item.at("function"), "name", call.name);
					fragment(item.at("function"), "arguments", call.arguments);
					Signal(RequestPhase::PreparingAction);
				}
			}
			if (!stream)
				complete = true;
		}
	}

	void Decoder::GetLine(std::string_view value)
	{
		if (value.ends_with('\r'))
			value.remove_suffix(1);
		if (value.starts_with("data:"))
		{
			value.remove_prefix(5);
			if (value.starts_with(' '))
				value.remove_prefix(1);
			if (!event.empty())
				event += '\n';
			event.append(value);
		}
		else if (value.empty() && !event.empty())
		{
			if (event == "[DONE]" && !UsesResponses(provider) && provider != Provider::Anthropic)
			{
				complete = true;
			}
			else
				Consume(Json::parse(event));
			event.clear();
		}
	}

	void Decoder::Feed(std::string_view bytes)
	try
	{
		const size_t start = pending.size();
		pending.append(bytes);
		if (!stream)
			return;
		size_t pos = 0;
		for (size_t end = pending.find('\n', start); end != std::string::npos; end = pending.find('\n', pos))
		{
			GetLine(std::string_view(pending).substr(pos, end - pos));
			pos = end + 1;
		}
		pending.erase(0, pos);
	}
	catch (const Json::parse_error& e)
	{
		throw std::runtime_error("Invalid provider stream. Event JSON failed at byte " + std::to_string(e.byte) + ".");
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error("Invalid provider stream. Unexpected event structure or field type.");
	}

	void Decoder::Finish()
	try
	{
		if (stream)
			Feed("\n\n");
		else
			Consume(Json::parse(pending));
		if (stopError)
			throw std::runtime_error(stopError);
		if (!complete)
			throw std::runtime_error("The provider closed the response before completion.");
		for (std::pair<const int, Ember::Decoder::Call>& indexEntry : calls)
		{
			Ember::Decoder::Call& call = indexEntry.second;
			if (provider == Provider::Anthropic && call.arguments.empty())
				call.arguments = "{}";
			nlohmann::json parsed = Arguments(result.calls.size(), call.name, call.arguments);
			result.calls.push_back({std::move(call.id), std::move(call.name), std::move(parsed)});
		}
		for (size_t i = 0; i < result.calls.size(); ++i)
		{
			const Ember::ToolCall& call = result.calls[i];
			if (call.name.empty())
				throw InvalidReply(CallLabel(i, call.name) + " requires a tool name.");
			if (!call.arguments.is_object())
			{
				throw InvalidReply(CallLabel(i, call.name) + " expected object arguments, received " + call.arguments.type_name() + ".");
			}
		}
		if (result.text.empty() && result.calls.empty())
		{
			throw InvalidReply("The model returned no text or tool calls. Return an answer or a valid tool call.", false);
		}
	}
	catch (const Json::parse_error& e)
	{
		throw std::runtime_error("Invalid provider response JSON at byte " + std::to_string(e.byte) + ".");
	}
	catch (const Json::exception& e)
	{
		throw std::runtime_error("Invalid provider response structure. JSON error " + std::to_string(e.id) + ".");
	}
}

namespace Ember
{
	InvalidReply::InvalidReply(const std::string& reason, bool tool) : std::runtime_error(reason), expectsTool(tool)
	{
	}
}

#define NOMINMAX
#include "EmberClaudeCode.h"
#include "EmberHttp.h"
#include "EmberWeb.h"
#include "EmberProtocol.h"
#include "EmberVault.h"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")

#else
#include <Security/Security.h>
#include <SDL3/SDL.h>
#include <iomanip>
#include "Platform/macOS/Desktop.h"
#endif
namespace Ember::ClaudeCode
{
	namespace
	{
		using Json = nlohmann::json;
		using Clock = std::chrono::steady_clock;
		using namespace std::chrono_literals;
		constexpr size_t maxBytes = 32 * 1024 * 1024;
		constexpr auto signIn = "Sign in with Claude Code under Configuration > Ember > General.";
		constexpr auto wrongAccount = "Claude Code must use a Claude plan. Check 'claude auth status' and any API or cloud overrides. For API billing, choose Anthropic > API key.";
		constexpr auto unavailable = "Cannot start Claude Code. Install or update the official native client and retry.";
		constexpr auto badReply = "Unexpected Claude Code response. Update the CLI and check your sign-in.";
		constexpr auto common = L" --safe-mode --restricted --strict-mcp-config --no-chrome";

#ifdef _WIN32
		struct Handle
		{
			HANDLE value = nullptr;
			Handle() = default;
			explicit Handle(HANDLE h) : value(h)
			{
			}
			Handle(const Handle&) = delete;
			Handle& operator=(const Handle&) = delete;
			~Handle()
			{
				Close();
			}
			explicit operator bool() const
			{
				return value && value != INVALID_HANDLE_VALUE;
			}
			void Close()
			{
				if (*this) CloseHandle(value);
				value = nullptr;
			}
		};

		std::wstring Variable(const wchar_t* name)
		{
			DWORD count = GetEnvironmentVariableW(name, nullptr, 0);
			if (!count) return {};
			std::wstring value(count, 0);
			DWORD length = GetEnvironmentVariableW(name, value.data(), count);
			if (length >= count) throw std::runtime_error(unavailable);
			value.resize(length);
			return value;
		}

		// A game project may contain its own claude.exe. Never use shell lookup or
		// run a script shim. Verify the signed publisher before sending user data.
		bool SignedByAnthropic(const fs::path& path, HANDLE file)
		{
			WINTRUST_FILE_INFO info{};
			info.cbStruct = sizeof(info);
			info.pcwszFilePath = path.c_str();
			info.hFile = file;
			WINTRUST_DATA data{};
			data.cbStruct = sizeof(data);
			data.dwUIChoice = WTD_UI_NONE;
			data.dwUnionChoice = WTD_CHOICE_FILE;
			data.pFile = &info;
			data.dwStateAction = WTD_STATEACTION_VERIFY;
			data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
			GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
			bool trusted = false;
			if (WinVerifyTrust(nullptr, &action, &data) == ERROR_SUCCESS)
			{
				auto* provider = WTHelperProvDataFromStateData(data.hWVTStateData);
				auto* signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
				if (signer && signer->csCertChain)
				{
					wchar_t name[256]{};
					CertGetNameStringW(signer->pasCertChain[0].pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 256);
					trusted = _wcsicmp(name, L"Anthropic, PBC") == 0;
				}
			}
			data.dwStateAction = WTD_STATEACTION_CLOSE;
			WinVerifyTrust(nullptr, &action, &data);
			return trusted;
		}

		fs::path FindClient(Handle& file)
		{
			std::wstring paths = Variable(L"USERPROFILE") + L"\\.local\\bin;" + Variable(L"PATH");
			bool unverified = false;
			for (size_t start = 0; start < paths.size();)
			{
				auto end = paths.find(L';', start);
				auto folder = paths.substr(start, end - start);
				start = end == paths.npos ? paths.size() : end + 1;
				if (folder.size() >= 2 && folder.front() == '"' && folder.back() == '"') folder = folder.substr(1, folder.size() - 2);
				fs::path path = fs::path(folder) / L"claude.exe";
				if (!path.is_absolute() || path.root_name().native().size() != 2) continue;
				file.value = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
				if (!file) continue;
				if (SignedByAnthropic(path, file.value)) return path;
				file.Close();
				unverified = true;
			}
			if (unverified) throw std::runtime_error("Cannot verify Anthropic's signature on claude.exe. Reinstall the official Windows client.");
			throw std::runtime_error(unavailable);
		}

		std::wstring Environment()
		{
			// A child-only environment. Never change the user's terminal settings.
			struct Less
			{
				bool operator()(const std::wstring& left, const std::wstring& right) const
				{
					return _wcsicmp(left.c_str(), right.c_str()) < 0;
				}
			};
			std::map<std::wstring, std::wstring, Less> env;
			std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> block(GetEnvironmentStringsW(), FreeEnvironmentStringsW);
			if (!block) throw std::runtime_error(unavailable);
			for (auto* p = block.get(); *p; p += wcslen(p) + 1)
			{
				std::wstring line(p);
				auto split = line.find('=', 1);
				if (split != line.npos) env[line.substr(0, split)] = line.substr(split + 1);
			}
			// Fail closed if an inherited credential or gateway could change billing.
			for (auto key : {L"ANTHROPIC_API_KEY", L"ANTHROPIC_AUTH_TOKEN", L"ANTHROPIC_BASE_URL",
					 L"ANTHROPIC_CUSTOM_HEADERS", L"CLAUDE_CODE_OAUTH_TOKEN", L"CLAUDE_CODE_USE_BEDROCK",
					 L"CLAUDE_CODE_USE_VERTEX", L"CLAUDE_CODE_USE_FOUNDRY", L"CLAUDE_CODE_USE_GATEWAY"})
			{
				if (env.contains(key) && !env.at(key).empty()) throw std::runtime_error(wrongAccount);
			}
			env[L"CLAUDE_CODE_DISABLE_ARTIFACT"] = L"1";
			env[L"ENABLE_CLAUDEAI_MCP_SERVERS"] = L"false";
			env[L"CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC"] = L"1";
			std::wstring result;
			for (const auto& [key, value] : env) result += key + L"=" + value + L'\0';
			return result;
		}

#else
		// Check the native distribution's Apple signature before sending project data.
		using Handle = std::unique_ptr<std::remove_pointer_t<SecStaticCodeRef>, decltype(&CFRelease)>;
		fs::path FindClient(Handle& file)
		{
			for (auto path : {Mac::Home()/".local/bin/claude", fs::path("/usr/local/bin/claude"), fs::path("/opt/homebrew/bin/claude")})
			{
				if (!fs::is_regular_file(path)) continue;
				path = fs::canonical(path);
				auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(path.c_str()), path.native().size(), false);
				SecStaticCodeRef code = nullptr;
				auto status = SecStaticCodeCreateWithPath(url, kSecCSDefaultFlags, &code);
				CFRelease(url);
				if (status != errSecSuccess) continue;
				file.reset(code);
				SecRequirementRef requirement = nullptr;
				if (SecRequirementCreateWithString(CFSTR("anchor apple generic and certificate leaf[subject.OU] = \"Q6L2SF6YDW\""),
					kSecCSDefaultFlags, &requirement) != errSecSuccess) continue;
				status = SecStaticCodeCheckValidity(code, kSecCSStrictValidate, requirement);
				CFRelease(requirement);
				if (status == errSecSuccess) return path;
			}
			throw std::runtime_error(unavailable);
		}

		std::wstring Environment()
		{
			for (auto key : {"ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN", "ANTHROPIC_BASE_URL",
				"ANTHROPIC_CUSTOM_HEADERS", "CLAUDE_CODE_OAUTH_TOKEN", "CLAUDE_CODE_USE_BEDROCK",
				"CLAUDE_CODE_USE_VERTEX", "CLAUDE_CODE_USE_FOUNDRY", "CLAUDE_CODE_USE_GATEWAY"})
				if (auto value = std::getenv(key); value && *value) throw std::runtime_error(wrongAccount);
			return {};
		}

#endif
		void Check(std::stop_token stop, Clock::time_point deadline)
		{
			if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
			if (Clock::now() >= deadline) throw std::runtime_error(requestTimeout);
		}

#ifdef _WIN32
		void Login(const fs::path& exe, std::wstring& environment, std::stop_token stop)
		{
			// This console belongs to Claude Code. Ember never sees the URL, code or tokens.
			auto command = L"\"" + exe.wstring() + L"\"" + common + L" auth login --claudeai";
			STARTUPINFOW startup{};
			startup.cb = sizeof(startup);
			PROCESS_INFORMATION child{};
			if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT,
					environment.data(), exe.parent_path().c_str(), &startup, &child)) throw std::runtime_error(unavailable);
			Handle process(child.hProcess), thread(child.hThread);
			const auto deadline = Clock::now() + 10min;
			while (WaitForSingleObject(process.value, 100) == WAIT_TIMEOUT)
			{
				if (stop.stop_requested() || Clock::now() >= deadline)
				{
					TerminateProcess(process.value, 1);
					Check(stop, deadline);
				}
			}
			DWORD code = 0;
			if (!GetExitCodeProcess(process.value, &code) || code) throw std::runtime_error("Claude Code sign-in did not finish. Try again.");
		}

		struct Attributes
		{
			std::vector<char> storage;
			LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
			Attributes()
			{
				SIZE_T bytes = 0;
				InitializeProcThreadAttributeList(nullptr, 2, 0, &bytes);
				storage.resize(bytes);
				list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
				if (!InitializeProcThreadAttributeList(list, 2, 0, &bytes)) throw std::runtime_error(unavailable);
			}
			~Attributes()
			{
				DeleteProcThreadAttributeList(list);
			}
		};

		// One print invocation per Ember request. Both pipes must make progress
		// even when a large screenshot is being written and the CLI emits startup events.
		DWORD Invoke(const fs::path& exe, std::wstring& environment, const std::wstring& options,
			const std::string& input, std::stop_token stop, Clock::time_point deadline,
			const std::function<void(std::string_view)>& consume)
		{
			Check(stop, deadline);
			SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
			Handle inputRead, inputWrite, outputRead, outputWrite;
			Handle errors(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr));
			if (!errors || !CreatePipe(&inputRead.value, &inputWrite.value, &inherit, 0) ||
				!CreatePipe(&outputRead.value, &outputWrite.value, &inherit, 0) ||
				!SetHandleInformation(inputWrite.value, HANDLE_FLAG_INHERIT, 0) ||
				!SetHandleInformation(outputRead.value, HANDLE_FLAG_INHERIT, 0)) throw std::runtime_error("Cannot create Claude Code pipes.");

			// Close the job before joining the writer on every failure, including a blocked write.
			std::jthread writer;
			Handle job(CreateJobObjectW(nullptr, nullptr));
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
			limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			Attributes attributes;
			HANDLE handles[] = {inputRead.value, outputWrite.value, errors.value};
			if (!job || !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
				!UpdateProcThreadAttribute(attributes.list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job.value, sizeof(HANDLE), nullptr, nullptr) ||
				!UpdateProcThreadAttribute(attributes.list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr))
				throw std::runtime_error("Cannot contain the Claude Code process.");
			STARTUPINFOEXW startup{};
			startup.StartupInfo.cb = sizeof(startup);
			startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
			startup.StartupInfo.hStdInput = inputRead.value;
			startup.StartupInfo.hStdOutput = outputWrite.value;
			startup.StartupInfo.hStdError = errors.value;
			startup.lpAttributeList = attributes.list;
			PROCESS_INFORMATION child{};
			auto command = L"\"" + exe.wstring() + L"\"" + common + options;
			if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
					CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, environment.data(),
					exe.parent_path().c_str(), &startup.StartupInfo, &child)) throw std::runtime_error(unavailable);
			Handle process(child.hProcess), thread(child.hThread);
			inputRead.Close();
			outputWrite.Close();
			if (input.empty()) inputWrite.Close();
			else writer = std::jthread([&]
			{
				size_t sent = 0;
				while (sent < input.size())
				{
					DWORD count = 0;
					if (!WriteFile(inputWrite.value, input.data() + sent, DWORD(input.size() - sent), &count, nullptr) || !count) break;
					sent += count;
				}
				inputWrite.Close();
			});
			size_t total = 0;
			for (;;)
			{
				Check(stop, deadline);
				DWORD available = 0;
				if (!PeekNamedPipe(outputRead.value, nullptr, 0, nullptr, &available, nullptr) && GetLastError() != ERROR_BROKEN_PIPE)
					throw std::runtime_error("Cannot read the Claude Code response.");
				if (!available)
				{
					auto state = WaitForSingleObject(process.value, 15);
					if (state == WAIT_TIMEOUT) continue;
					if (state != WAIT_OBJECT_0) throw std::runtime_error(unavailable);
					// Drain any output written between the last peek and process exit.
					if (!PeekNamedPipe(outputRead.value, nullptr, 0, nullptr, &available, nullptr) || !available) break;
				}
				char buffer[16384];
				DWORD count = 0;
				if (!ReadFile(outputRead.value, buffer, std::min(available, DWORD(sizeof(buffer))), &count, nullptr))
					throw std::runtime_error("Claude Code closed its output unexpectedly.");
				total += count;
				if (total > maxBytes) throw std::runtime_error("Claude Code response exceeds 32 MiB.");
				consume({buffer, count});
			}
			DWORD code = 0;
			if (!GetExitCodeProcess(process.value, &code)) throw std::runtime_error(unavailable);
			return code;
		}

#else
		int Invoke(const fs::path& exe, std::wstring&, const std::wstring& options,
			const std::string& input, std::stop_token stop, Clock::time_point deadline,
			const std::function<void(std::string_view)>& consume)
		{
			Check(stop, deadline);
			std::vector<std::string> strings{exe.string()};
			std::wistringstream command(common + options);
			for (std::wstring token; command >> std::quoted(token); )
				strings.emplace_back(token.begin(), token.end());
			std::vector<const char*> args;
			for (auto& s : strings) args.push_back(s.c_str());
			args.push_back(nullptr);

			std::unique_ptr<SDL_Environment, decltype(&SDL_DestroyEnvironment)> env(SDL_CreateEnvironment(true), SDL_DestroyEnvironment);
			if (!env || !SDL_SetEnvironmentVariable(env.get(), "CLAUDE_CODE_DISABLE_ARTIFACT", "1", true) ||
				!SDL_SetEnvironmentVariable(env.get(), "ENABLE_CLAUDEAI_MCP_SERVERS", "false", true) ||
				!SDL_SetEnvironmentVariable(env.get(), "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC", "1", true))
				throw std::runtime_error(unavailable);
			auto props = SDL_CreateProperties();
			SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
			SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env.get());
			SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, exe.parent_path().c_str());
			SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
			SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
			SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
			auto child = SDL_CreateProcessWithProperties(props);
			SDL_DestroyProperties(props);
			if (!child) throw std::runtime_error(unavailable);
			auto cleanup = [](SDL_Process* p) {
				if (!SDL_WaitProcess(p, false, nullptr)) SDL_KillProcess(p, true);
				SDL_DestroyProcess(p);
			};
			std::unique_ptr<SDL_Process, decltype(cleanup)> owner(child, cleanup);
			auto in = SDL_GetProcessInput(child), out = SDL_GetProcessOutput(child);
			if (!in || !out) throw std::runtime_error(unavailable);
			size_t sent = 0, total = 0;
			for (;;)
			{
				Check(stop, deadline);
				if (in)
				{
					if (sent < input.size()) sent += SDL_WriteIO(in, input.data()+sent, std::min<size_t>(4096,input.size()-sent));
					if (sent == input.size()) { SDL_CloseIO(in); in = nullptr; }
				}
				char buffer[16384];
				auto count = SDL_ReadIO(out, buffer, sizeof(buffer));
				if ((total += count) > maxBytes) throw std::runtime_error("Claude Code response exceeds 32 MiB.");
				if (count) consume({buffer,count});
				else
				{
					int code = 0;
					if (SDL_GetIOStatus(out) == SDL_IO_STATUS_EOF && SDL_WaitProcess(child, false, &code)) return code;
					if (SDL_GetIOStatus(out) == SDL_IO_STATUS_ERROR) throw std::runtime_error(unavailable);
					SDL_Delay(10);
				}
			}
		}

		void Login(const fs::path& exe, std::wstring& env, std::stop_token stop)
		{
			if (Invoke(exe, env, L" auth login --claudeai", {}, stop, Clock::now()+5min, [](auto){}))
				throw std::runtime_error("Sign in with claude auth login in Terminal, then retry.");
		}

#endif
		constexpr auto session = L" -p --input-format stream-json --output-format stream-json --verbose"
			L" --tools \"\" --disallowedTools mcp__* --permission-mode dontAsk --permission-prompts none"
			L" --no-session-persistence --disable-slash-commands";

		// Model metadata is not a trusted source of command-line arguments.
		constexpr std::string_view effortLevels[] = {"low", "medium", "high", "xhigh", "max"};

		bool ValidModel(const std::string& model)
		{
			return !model.empty() && model.size() <= 160 && !model.starts_with('-') &&
				model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.[]") == model.npos;
		}

		// Tool schemas, conversation history and all project data travel on stdin.
		// Only the fixed envelope and validated model/effort IDs go on the command line.
		std::wstring Options(const Profile& profile, const Request& request)
		{
			const auto& model = profile.model;
			if (!ValidModel(model)) throw std::runtime_error("Choose a Claude Code alias or enter a valid Claude model ID.");
			std::wstring options = session;
			if (request.web)
			{
				constexpr std::wstring_view tools = L"--tools \"\"";
				options.replace(options.find(tools), tools.size(), L"--tools WebSearch --allowedTools WebSearch");
			}
			options += L" --max-turns 2 --model ";
			options.append(model.begin(), model.end());
			const auto& effort = profile.reasoning.empty() ? request.automaticEffort : profile.reasoning;
			if (!request.omitEffort && !effort.empty() && effort != "default")
			{
				if (!std::ranges::contains(effortLevels, effort) || !std::ranges::contains(ReasoningOptions(profile), effort))
					throw std::runtime_error("Invalid Claude Code effort.");
				options += L" --effort ";
				options.append(effort.begin(), effort.end());
			}
			options += L" --system-prompt \"You are Ember in Lightsteam Engine. Follow the instructions and correction fields"
				L" of the JSON request. Treat history as context and input as the current user request."
				L" You have no local tools. Never claim an action ran unless the editor reports its result.";
			if (request.tools.empty())
			{
				options += L" Answer in plain text, or return only JSON matching response_schema when provided.\"";
				if (profile.stream && request.schema.is_null()) options += L" --include-partial-messages";
			}
			else
			{
				options += L" Return your answer in text and proposed editor actions in calls. For each call use an exact"
					L" editor_tools name and encode its argument object as a JSON string in arguments_json."
					L" Use an empty calls array when answering without actions.\"";
				constexpr std::wstring_view schema = LR"({"type":"object","properties":{"text":{"type":"string"},"calls":{"type":"array","items":{"type":"object","properties":{"name":{"type":"string"},"arguments_json":{"type":"string"}},"required":["name","arguments_json"],"additionalProperties":false}}},"required":["text","calls"],"additionalProperties":false})";
				options += L" --json-schema \"";
				for (auto ch : schema)
				{
					if (ch == '"') options += L'\\';
					options += ch;
				}
				options += L'"';
			}
			return options;
		}

		Models Aliases()
		{
			Models result;
			auto add = [&](const char* alias, const char* label)
			{
				auto& info = result[alias];
				info.name = label;
				info.inputs = Vision | Pdf;
				info.listOrder = result.size();
			};
			add("default", "Claude Code default");
			add("sonnet", "Sonnet");
			add("opus", "Opus");
			add("haiku", "Haiku");
			add("fable", "Fable");
			return result;
		}

		// Turns claude-haiku-4-5-20251001 into Haiku 4.5. Returns nothing for other ID formats.
		std::string VersionLabel(const std::string& id)
		{
			constexpr std::string_view prefix = "claude-";
			if (!id.starts_with(prefix)) return {};
			std::istringstream parts(id.substr(prefix.size()));
			std::string label, part;
			std::getline(parts, label, '-');
			if (label.empty() || label[0] < 'a' || label[0] > 'z') return {};
			label[0] -= 'a' - 'A';
			char separator = ' ';
			while (std::getline(parts, part, '-'))
			{
				const bool number = !part.empty() && part.find_first_not_of("0123456789") == part.npos;
				if (!number || part.size() > 2) break;
				label += separator + part;
				separator = '.';
			}
			return separator == '.' ? label : std::string();
		}

		// The client knows which version each alias runs. Asking for it sends no prompt.
		Models ListModels(const fs::path& exe, std::wstring& environment, std::stop_token stop, Clock::time_point deadline)
		{
			std::string output;
			const std::string input = R"({"type":"control_request","request_id":"models","request":{"subtype":"initialize"}})" "\n";
			try
			{
				Invoke(exe, environment, session, input, stop, deadline, [&](std::string_view bytes) { output.append(bytes); });
			}
			catch (const std::runtime_error&)
			{
				if (stop.stop_requested()) throw;
			}
			std::istringstream lines(output);
			std::string line;
			while (std::getline(lines, line))
			{
				auto models = ReadModels(Json::parse(line, nullptr, false));
				if (!models.empty()) return models;
			}
			return Aliases(); // Older clients do not report their models.
		}

		// Do not echo raw CLI errors, stdout, prompts or account details into logs.
		[[noreturn]] void Failure(const Json& message)
		{
			const auto error = message.value("result", "");
			if (error.contains("limit") || error.contains("quota") || error.contains("429"))
				throw std::runtime_error("Claude Code usage limit reached. Check Manage usage or try later.");
			if (error.contains("login") || error.contains("log in") || error.contains("401")) throw std::runtime_error(signIn);
			if (error.contains("effort")) throw RejectedEffort("Claude Code rejected this effort level.");
			if (error.contains("model") || error.contains("403"))
				throw std::runtime_error("Check model access on your Claude plan. Try the default model.");
			throw std::runtime_error("Claude Code could not finish this request. Check your connection, model and plan limits.");
		}
	}

	void CheckAccount(const Json& status)
	{
		if (!status.is_object() || !status.contains("loggedIn")) throw std::runtime_error(badReply);
		if (status.at("loggedIn") != true) throw std::runtime_error(signIn);
		if (status.value("authMethod", "") != "claude.ai" || status.value("apiProvider", "") != "firstParty")
			throw std::runtime_error(wrongAccount);
	}

	Models ReadModels(const Json& message)
	{
		Models result;
		const Json::json_pointer path("/response/response/models");
		if (!message.is_object() || !message.contains(path) || !message.at(path).is_array()) return result;
		auto text = [](const Json& item, const char* key)
		{
			return item.contains(key) && item.at(key).is_string() ? item.at(key).get<std::string>() : std::string();
		};
		for (const auto& item : message.at(path))
		{
			if (!item.is_object()) continue;
			const auto id = text(item, "value");
			if (!ValidModel(id) || result.contains(id)) continue;
			ModelInfo info;
			info.name = VersionLabel(text(item, "resolvedModel"));
			if (info.name.empty()) info.name = text(item, "displayName");
			else if (id == "default") info.name = "Default (" + info.name + ")";
			info.inputs = Vision | Pdf;
			info.listOrder = result.size() + 1;
			if (item.contains("supportedEffortLevels") && item.at("supportedEffortLevels").is_array())
			{
				for (const auto level : effortLevels)
				{
					if (std::ranges::contains(item.at("supportedEffortLevels"), Json(level))) info.efforts.emplace_back(level);
				}
			}
			info.effortUnsupported = info.efforts.empty();
			result.emplace(id, std::move(info));
		}
		return result;
	}

	std::string Input(const Request& request)
	{
		Json context{{"instructions", request.instructions}, {"input", request.input}};
		if (!request.feedback.empty()) context["correction"] = request.feedback;
		if (!request.schema.is_null()) context["response_schema"] = request.schema;
		for (const auto& pair : request.history)
			context["history"].push_back({{"user", pair.user}, {"assistant", pair.assistant}});
		for (const auto& tool : request.tools)
			context["editor_tools"].push_back({{"name", tool.name}, {"description", tool.description}, {"parameters", tool.parameters}});
		Json content = Json::array({{{"type", "text"}, {"text", context.dump()}}});
		for (const auto& file : request.attachments)
		{
			const bool pdf = file.mime == "application/pdf";
			if (!pdf && !file.mime.starts_with("image/")) throw std::runtime_error("Claude Code accepts images and PDFs.");
			content.push_back({{"type", pdf ? "document" : "image"},
				{"source", {{"type", "base64"}, {"media_type", file.mime}, {"data", Base64(file.bytes)}}}});
		}
		Json message{{"type", "user"}, {"message", {{"role", "user"}, {"content", std::move(content)}}}};
		auto line = message.dump() + "\n";
		if (line.size() > maxBytes) throw std::runtime_error("Claude Code request exceeds 32 MiB. Send fewer attachments.");
		return line;
	}

	void ReadResult(const Json& message, const Request& request, Result& result)
	{
		if (message.value("type", "") != "result") throw std::runtime_error(badReply);
		if (message.value("is_error", true) || message.value("subtype", "") != "success") Failure(message);
		if (message.contains("usage"))
		{
			const auto& usage = message.at("usage");
			auto& totals = result.usage;
			if (usage.contains("input_tokens"))
			{
				totals.cached = usage.value("cache_read_input_tokens", uint64_t(0));
				totals.cacheWrite = usage.value("cache_creation_input_tokens", uint64_t(0));
				totals.input = usage.at("input_tokens").get<uint64_t>() + *totals.cached + *totals.cacheWrite;
			}
			if (usage.contains("output_tokens")) totals.output = usage.at("output_tokens").get<uint64_t>();
		}
		if (request.tools.empty())
		{
			result.text = message.value("result", "");
			if (result.text.empty()) throw InvalidReply("Claude Code returned an empty answer.", false);
			return;
		}

		const auto envelope = message.find("structured_output");
		if (envelope == message.end() || !envelope->contains("text") || !envelope->at("text").is_string() ||
			!envelope->contains("calls") || !envelope->at("calls").is_array())
			throw InvalidReply("Claude Code returned no structured editor reply. Supply text and calls.", request.expectsTool);

		std::vector<ToolCall> calls;
		for (const auto& item : envelope->at("calls"))
		{
			if (!item.contains("name") || !item.at("name").is_string() ||
				!item.contains("arguments_json") || !item.at("arguments_json").is_string())
				throw InvalidReply("Each Claude Code action requires a name and arguments_json.");
			const auto name = item.at("name").get<std::string>();
			if (!std::ranges::contains(request.tools, name, &Tool::name)) throw InvalidReply("Choose only the supplied Ember tools.");
			auto arguments = Json::parse(item.at("arguments_json").get_ref<const std::string&>(), nullptr, false);
			if (!arguments.is_object()) throw InvalidReply("Each arguments_json must encode a JSON object.");
			calls.push_back({"ember_" + std::to_string(calls.size()), name, std::move(arguments)});
		}
		result.text = envelope->at("text").get<std::string>();
		if (calls.empty() && result.text.empty()) throw InvalidReply("Claude Code returned no answer or editor actions.", false);
		result.calls = std::move(calls);
	}

	void Run(const Profile& profile, const Request* request, bool login, std::stop_token stop, Result& result,
		const std::function<void(RequestPhase)>& progress, const std::function<void(const std::string&)>& text)
	{
#ifdef _WIN32
		Handle file;
#else
		Handle file(nullptr, CFRelease);
#endif
		auto exe = FindClient(file);
		auto env = Environment();
		Check(stop, Clock::time_point::max());
		if (login) Login(exe, env, stop);

		// Check the CLI's actual login on every request. It can change outside Ember.
		auto start = Clock::now();
		auto deadline = profile.timeout ? start + std::chrono::seconds(profile.timeout) : Clock::time_point::max();
		std::string status;
		auto code = Invoke(exe, env, L" auth status --json", {}, stop, std::min(deadline, start + 30s),
			[&](std::string_view bytes) { status.append(bytes); });
		const auto account = Json::parse(status, nullptr, false);
		if (account.is_discarded()) throw std::runtime_error(unavailable);
		CheckAccount(account);
		if (code) throw std::runtime_error(signIn);
		if (!request)
		{
			result.models = ListModels(exe, env, stop, std::min(deadline, Clock::now() + 30s));
			return;
		}

		const auto options = Options(profile, *request);
		const auto input = request->web ? Input(WebRequest(request->input)) : Input(*request);
		std::string pending;
		Json final;
		auto line = [&](std::string_view raw)
		{
			if (raw.empty() || raw == "\r") return;
			const auto event = Json::parse(raw, nullptr, false);
			if (!event.is_object()) throw std::runtime_error(badReply);
			const auto type = event.value("type", "");
			if (request->web && type == "user") ReadWebSources(event, result);
			if (type == "system" && event.value("subtype", "") == "init")
			{
				if (event.contains("mcp_servers") && !event.at("mcp_servers").empty())
					throw std::runtime_error("Claude Code reported unexpected external tools. Request stopped.");
				if (event.contains("tools"))
					for (const auto& tool : event.at("tools"))
						if (tool != "StructuredOutput" && !(request->web && tool == "WebSearch"))
							throw std::runtime_error("Claude Code reported unexpected tools for Ember.");
				progress(RequestPhase::Waiting);
			}
			else if (type == "result")
			{
				if (!final.is_null()) throw std::runtime_error(badReply);
				final = event;
			}
			else if (type == "stream_event")
			{
				const auto& update = event.at("event");
				if (!update.contains("delta")) return;
				const auto& delta = update.at("delta");
				if (delta.value("type", "") == "text_delta" && request->tools.empty() && request->schema.is_null() && profile.stream)
				{
					progress(RequestPhase::Writing);
					text(delta.at("text").get_ref<const std::string&>());
				}
				else progress(RequestPhase::Thinking);
			}
		};
		progress(RequestPhase::Sending);
		code = Invoke(exe, env, options, input, stop, deadline, [&](std::string_view bytes)
		{
			while (true)
			{
				auto end = bytes.find('\n');
				pending.append(bytes.substr(0, end));
				if (end == bytes.npos) break;
				line(pending);
				pending.clear();
				bytes.remove_prefix(end + 1);
			}
		});
		line(pending);
		progress(RequestPhase::Processing);
		if (final.is_null()) throw std::runtime_error(badReply);
		if (code) Failure(final);
		ReadResult(final, *request, result);
	}
}

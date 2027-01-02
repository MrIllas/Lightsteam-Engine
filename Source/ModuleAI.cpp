#include "ModuleAI.h"
#include "EmberChatGPT.h"
#include "EmberClaudeCode.h"
#include "EmberVault.h"
#include "EmberHttp.h"
#include "EmberProtocol.h"
#include "EmberWeb.h"
#include "EmberCredentials.h"
#include "LSUUID.h"
#include "Loggs.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>

using namespace Ember;

namespace Ember
{
	void ReportFailure(const char* action, const std::string& reason, const char* provider, std::string_view model, LOG_TYPE level)
	{
		if (reason.empty() || reason == cancelled)
			return;
		std::string message = level == LOG_TYPE::ATTENTION ? "[WARNING] " : level == LOG_TYPE::SUCCESS ? "[SUCCESS] " : "[ERROR] ";
		message += Loggs::EmberTag;
		message += action;
		if (level == LOG_TYPE::ERRO)
			message += " failed";
		if (provider)
			message.append("\nProvider: ").append(provider);
		if (!model.empty() && model.size() <= 160 && !SensitiveText(model) &&
			model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.:/@+") == model.npos)
		{
			message.append("\nModel: ").append(model);
		}
		message.append(level == LOG_TYPE::SUCCESS ? "\n" : "\nReason: ").append(reason);
		LOG(level, "%s", message.c_str());
	}

	const ProviderDetails& GetProviderDetails(Provider provider)
	{
		// Same order as the Provider enum.
		static constexpr std::array<ProviderDetails, 10> providers = {{
			{"OpenAI", "https://api.openai.com", "https://platform.openai.com/usage", nullptr, nullptr, false},
			{"Anthropic", "https://api.anthropic.com", "https://platform.claude.com/spending/billing", nullptr, nullptr, false},
			{"DeepSeek", "https://api.deepseek.com", "https://platform.deepseek.com/usage", "/user/balance", "DeepSeek balance", false},
			{"Ollama", "http://localhost:11434", "https://ollama.com/settings", nullptr, nullptr, true},
			{"LM Studio", "http://localhost:1234", nullptr, nullptr, nullptr, true},
			{"llama.cpp", "http://localhost:8080", nullptr, nullptr, nullptr, true},
			{"OpenCode", "https://opencode.ai", "https://opencode.ai/console", goUsagePath, "Go", false},
			{"Unsloth Studio", "http://127.0.0.1:8888", nullptr, nullptr, nullptr, true},
			{"ChatGPT", "https://api.openai.com", "https://chatgpt.com/settings/usage", nullptr, nullptr, false},
			{"Claude Code", "https://api.anthropic.com", "https://claude.ai/settings/usage", nullptr, nullptr, false},
		}};
		const size_t index = static_cast<size_t>(provider);
		if (index >= providers.size())
		{
			throw std::runtime_error("Unknown AI provider.");
		}
		return providers[index];
	}

	const char* ProviderName(Provider provider)
	{
		return GetProviderDetails(provider).name;
	}

	bool Local(Provider provider)
	{
		return GetProviderDetails(provider).local;
	}

	std::string DefaultEndpoint(Provider provider)
	{
		return GetProviderDetails(provider).endpoint;
	}

	std::string RequestCount(int used, int limit)
	{
		std::string count = std::to_string(used);
		if (limit)
			count += "/" + std::to_string(limit);
		return count;
	}

	bool RequestActivity::Quiet(Clock::time_point now) const
	{
		if (phase == RequestPhase::Preparing || phase == RequestPhase::Processing)
			return false;
		return now - lastUpdate >= std::chrono::seconds(15);
	}

	std::string RequestActivity::Label(Clock::time_point now) const
	{
		if (Quiet(now))
		{
			const int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(now - lastUpdate).count();
			return "No update for " + std::to_string(seconds) + "s";
		}
		const char* label = "Waiting for response";
		switch (phase)
		{
			case RequestPhase::Preparing:
				label = "Preparing request";
				break;
			case RequestPhase::CheckingPlan:
				label = "Checking OpenCode plan";
				break;
			case RequestPhase::Sending:
				label = "Sending request";
				break;
			case RequestPhase::Waiting:
				break;
			case RequestPhase::Thinking:
				label = "Thinking";
				break;
			case RequestPhase::Writing:
				label = "Writing response";
				break;
			case RequestPhase::PreparingAction:
				label = "Preparing tool call";
				break;
			case RequestPhase::Receiving:
				label = "Receiving response";
				break;
			case RequestPhase::Processing:
				label = "Processing response";
				break;
			case RequestPhase::WaitingForImage:
				label = "Waiting for image";
				break;
			case RequestPhase::ReceivingImage:
				label = "Receiving image";
				break;
			case RequestPhase::WebResearch:
				label = "Researching the web";
				break;
		}
		if (retry)
			return std::string("Retrying  ·  ") + label;
		return label;
	}

	void Operation::SetPhase(RequestPhase phase)
	{
		std::lock_guard lock(mutex);
		activity.lastUpdate = RequestActivity::Clock::now();
		if (phase != activity.phase)
		{
			timer.Start(PhaseActivity(phase, Activity::Wait));
			activity.phase = phase;
			activity.started = activity.lastUpdate;
		}
	}

	RequestActivity Operation::GetActivity() const
	{
		std::lock_guard lock(mutex);
		return activity;
	}

	ActivityTimes Operation::Times() const
	{
		std::lock_guard lock(mutex);
		return timer.Read();
	}

	std::string Operation::TakeText()
	{
		std::lock_guard lock(mutex);
		return std::exchange(pending, {});
	}

	const Result& Operation::GetResult() const
	{
		if (!Done())
			throw std::logic_error("The request is still in progress.");
		return response;
	}
}

namespace
{
	std::optional<double> EstimateCost(const PriceCatalog& catalog, const Profile& profile, const ResponseUsage& usage)
	{
		const std::shared_ptr<const Ember::PriceList> prices = catalog.Find(profile.provider);
		if (!prices)
			return std::nullopt;
		const Ember::PriceList::const_iterator price = prices->find(profile.model);
		return price == prices->end() ? std::nullopt : RequestCost(price->second, usage);
	}
}

ModuleAI::ModuleAI(Application* app, std::filesystem::path preferences) : Module(app), directory(std::move(preferences))
{
	name = "Ember";
}

ModuleAI::~ModuleAI()
{
	CleanUp();
}

bool ModuleAI::Available(Pool pool) const
{
	const std::ptrdiff_t active = std::ranges::count_if(workers, [pool](const Worker& worker)
	{
		return worker.pool == pool && !worker.job->Done() && !worker.job->stop.stop_requested();
	});
	return active < (pool == Pool::Leader ? 1 : 16);
}

std::shared_ptr<void> ModuleAI::TryWorkerSlot()
{
	if (!IsEnabled() || skills.textOnly || !Available(Pool::Subagents))
		return {};
	return workerCapacity.TryAcquire(skills.concurrency);
}

Profile ModuleAI::WorkerProfile(std::string_view role) const
{
	const Ember::WorkerRoleSettings* options = skills.Role(role);
	if (!options || !skills.RoleEnabled(role))
		throw std::runtime_error("This sub-agent role is disabled.");
	const Ember::Profile* selected = Active();
	// Practice always measures the selected target, including its effort.
	if (!workerCapacity.Practicing())
	{
		if (!options->profile.empty())
			selected = Find(options->profile);
		if (!selected || !options->Matches(*selected))
		{
			throw std::runtime_error(
				"The sub-agent profile, model or connection changed. Choose it again under Configuration > Ember > Sub-agents.");
		}
	}
	if (!selected || selected->model.empty())
		throw std::runtime_error("Choose a model for the sub-agent profile.");
	if (!UsesPlan(selected->provider) && !Local(selected->provider) && !selected->hasKey)
	{
		throw std::runtime_error("The sub-agent profile needs an API key.");
	}
	if (selected->provider == Provider::ChatGPT && selected->chatGPTAccount.empty())
	{
		throw std::runtime_error("Sign in to the selected ChatGPT account for this sub-agent.");
	}
	Ember::Profile profile = *selected;
	if (!workerCapacity.Practicing())
		profile.SetEffort(options->effort);
	return profile;
}

void ModuleAI::CancelChatGPT(const std::string& account)
{
	for (ModuleAI::Worker& worker : workers)
	{
		if (worker.provider == Provider::ChatGPT && worker.chatGPTAccount == account)
			worker.job->Cancel();
	}
}

Job ModuleAI::SignInClaude(const Profile& draft)
{
	return Start(Task::ClaudeLogin, &draft, {}, false, std::nullopt);
}

Job ModuleAI::Test(const Profile& draft, const std::string& newKey, bool clearKey)
{
	return Start(Task::ConnectionTest, &draft, newKey, clearKey, std::nullopt);
}

Job ModuleAI::Discover(const Profile& profile)
{
	return Start(Task::Discovery, &profile, {}, false, std::nullopt);
}

Job ModuleAI::FetchPlanUsage(const Profile& profile)
{
	return Start(Task::PlanUsage, &profile, {}, false, std::nullopt);
}

Job ModuleAI::Generate(Request request)
{
	if (request.image)
	{
		const Ember::Profile* source = Find(request.image->profile);
		if (source)
		{
			Ember::Profile profile = *source;
			profile.model = request.image->model;
			return Start(Task::Generation, &profile, {}, false, std::move(request));
		}
		return Start(Task::Generation, nullptr, {}, false, std::move(request));
	}
	return Start(Task::Generation, Active(), {}, false, std::move(request));
}

Job ModuleAI::Generate(Request request, const Profile& profile)
{
	return Start(Task::Generation, &profile, {}, false, std::move(request));
}

Job ModuleAI::Start(Task task, const Profile* profile, const std::string& newKey, bool clearKey, std::optional<Request> request)
{
	const char* action = "Connection test";
	switch (task)
	{
		case Task::Generation:
			action = "Generation";
			break;
		case Task::Discovery:
			action = "Model discovery";
			break;
		case Task::PlanUsage:
			action = "Plan usage";
			break;
		case Task::ClaudeLogin:
			action = "Claude Code sign-in";
			break;
		case Task::ConnectionTest:
			break;
	}
	std::shared_ptr<Ember::Operation> job = std::make_shared<Operation>();
	auto fail = [&](const char* reason)
	{
		job->response.error = reason;
		ReportFailure(action, reason, profile ? ProviderName(profile->provider) : nullptr,
			profile && request ? std::string_view(profile->model) : std::string_view{});
		job->complete = true;
		return job;
	};
	if (!IsEnabled())
		return fail("Enable Ember in Configuration first.");
	if (!profile)
		return fail("Choose an active Ember profile.");
	if (task == Task::PlanUsage && profile->provider != Provider::ClaudeCode && !PlanUsagePath(profile->provider))
	{
		return fail("This provider has no supported usage endpoint.");
	}
	if (request && profile->model.empty())
		return fail("Choose a model for this profile.");
	if (request && request->input.empty())
		return fail("Enter a request.");
	if (request && request->web &&
		(!SupportsWeb(*profile) || !PublicWebQuery(request->input) || skills.textOnly || workerCapacity.Practicing() ||
			GetApprovals().GetPolicy("search_web") == Policy::Deny))
	{
		return fail("Web research is unavailable for this request.");
	}
	if (profile->timeout < 0 || profile->timeout > 3600)
		return fail("Enter 0 for no timeout or 1 to 3600 seconds.");
	if (std::string error = ValidateEndpoint(*profile); !error.empty())
		return fail(error.c_str());
	// ChatSession queues assignments before dispatch. Discovery, sign-in and practice
	// evaluation cannot take the leader's reserved request or any worker slot.
	Pool pool = Pool::Services;
	if (request && request->number > 0)
		pool = request->subagent ? Pool::Subagents : Pool::Leader;
	if (!Available(pool))
		return fail("Too many active requests. Wait for one to finish.");
	const Ember::Profile* saved = Find(profile->id);
	const bool plan = UsesPlan(profile->provider);
	if (task == Task::ClaudeLogin && profile->provider != Provider::ClaudeCode)
		return fail("Select Claude Code first.");
	if (plan)
	{
		if (!newKey.empty())
			return fail("Select API key authentication to enter a key.");
		if (profile->provider == Provider::ChatGPT && profile->chatGPTAccount.empty())
			return fail("Continue with ChatGPT in Ember settings.");
		if (request && request->image)
			return fail("This plan connection does not support image generation.");
	}
	const bool reuse = !plan && newKey.empty() && !clearKey && saved && saved->hasKey && KeyProvider(saved->provider) == profile->provider &&
		saved->endpoint == profile->endpoint;
	if (!plan && !reuse && newKey.empty() && !Local(profile->provider))
		return fail("Enter an API key.");

	try
	{
		std::shared_ptr<Ember::Secret> key = std::make_shared<Secret>();
		if (reuse)
			key->Read(*saved);
		else
			key->value = newKey;
		if (profile->provider == Provider::OpenCode && request && request->sessionId.empty())
		{
			request->sessionId = LS_UUID::Generate();
		}
		Worker worker{action, profile->provider, request ? profile->model : std::string{}, job, {}, profile->chatGPTAccount, pool};
		job->remote = request && !plan && !Local(profile->provider);
		job->activity.retry = request && (request->corrections > 0 || request->omitEffort || request->resumingPlan);
		if (!plan && task != Task::PlanUsage)
		{
			catalog.Refresh(profile->provider);
		}
		const char* label = action;
		if (request)
		{
			if (request->image)
				label = "Generating image";
			else if (request->web)
				label = "Researching the web";
			else if (request->subagent)
				label = "Ember subagent";
			else
				label = "Ember response";
		}
		const BackgroundJobVisibility visibility = request ? BackgroundJobVisibility::Hidden : BackgroundJobVisibility::Visible;
		worker.work = BackgroundJobManager::Instance().Start(label,
			[job, task, p = *profile, request = std::move(request), key, &prices = catalog](std::stop_token shutdown) mutable
		{
			std::stop_callback cancel(shutdown, [job]
			{
				job->Cancel();
			});
			std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
			{
				std::lock_guard lock(job->mutex);
				job->timer.Start(Activity::Wait);
			}
			auto elapsed = [start]
			{
				return int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
			};
			Ember::Result& out = job->response;
			std::stop_token stop = job->stop.get_token();
			unsigned status = 0;
			try
			{
				if (stop.stop_requested())
					throw std::runtime_error(cancelled);
				if (p.provider == Provider::ChatGPT)
				{
					p.stream = true;
					key->value = ChatGPT::AccessToken(p.chatGPTAccount, stop);
				}
				out.web = request && request->web;
				if (out.web)
				{
					p.stream = p.provider == Provider::ChatGPT;
					job->SetPhase(RequestPhase::WebResearch);
				}
				auto progress = [&](RequestPhase phase)
				{
					job->SetPhase(out.web ? RequestPhase::WebResearch : phase);
				};
				auto get = [&](const std::string& path)
				{
					std::string body;
					Http(p, key->value, path, {}, stop, status, [&](std::string_view bytes)
					{
						body.append(bytes);
					});
					return body;
				};
				if (task == Task::PlanUsage && p.provider != Provider::ClaudeCode)
				{
					out.planUsage = ReadPlanUsage(p.provider, get(PlanUsagePath(p.provider)));
				}
				else if (p.provider == Provider::OpenCode && task != Task::Discovery)
				{
					progress(RequestPhase::CheckingPlan);
					out.openCodeRoute = CheckOpenCodePlan(p.model, get, out.planUsage);
					status = 0;
				}
				auto text = [&](const std::string& delta)
				{
					if (out.web)
						return;
					if (p.stream && !out.firstTextMs)
						out.firstTextMs = elapsed();
					std::lock_guard lock(job->mutex);
					job->pending += delta;
				};
				if (p.provider == Provider::ClaudeCode)
				{
					ClaudeCode::Action clientAction = ClaudeCode::Action::Connect;
					if (task == Task::ClaudeLogin)
						clientAction = ClaudeCode::Action::Login;
					else if (task == Task::PlanUsage)
						clientAction = ClaudeCode::Action::Usage;
					ClaudeCode::Run(p, request ? &*request : nullptr, clientAction, stop, out, progress, text);
				}
				else if (task == Task::ConnectionTest || task == Task::Discovery)
				{
					std::string cursor;
					int pages = 0;
					do
					{
						if (++pages > 100)
							throw std::runtime_error("Too many model list pages.");
						const std::string body = get(ModelsPath(p.provider, cursor));
						cursor = ReadModels(p.provider, body, out.models);
					} while (!cursor.empty());
					if ((task == Task::Discovery || p.provider == Provider::ChatGPT) && out.models.empty())
						out.error = "No models returned.";
				}
				else if (request && request->image)
				{
					GenerateImages(p, key->value, *request, stop, status, out, progress);
				}
				else if (request)
				{
					progress(RequestPhase::Preparing);
					Decoder decoder(p, out, text, progress);
					const std::string body = Encode(p, *request);
					progress(RequestPhase::Sending);
					Http(p, key->value, GenerationPath(p.provider, out.openCodeRoute), body, stop, status,
						[&](std::string_view bytes)
					{
						if (!p.stream)
							progress(RequestPhase::Receiving);
						decoder.Feed(bytes);
					}, "application/json", request->sessionId, [&]
					{
						progress(RequestPhase::Waiting);
					});
					progress(RequestPhase::Processing);
					decoder.Finish();
				}
				if (out.web && (out.webSources.empty() || !out.calls.empty()))
				{
					throw std::runtime_error("Web research returned no verifiable public sources.");
				}
				if (request && !request->image && !request->schema.is_null() && out.calls.empty())
				{
					out.structured = nlohmann::json::parse(out.text, nullptr, false);
					if (out.structured.is_discarded())
						throw std::runtime_error("The model returned invalid JSON.");
				}
			}
			catch (const GoEntitlementError&)
			{
				out.openCodeRoute = OpenCodeRoute::NoSubscription;
			}
			catch (const RejectedEffort& error)
			{
				out.effortRejected = request && !request->sentEffort.empty() && out.text.empty() && out.calls.empty();
				out.error = error.what();
			}
			catch (const InvalidReply& error)
			{
				out.correctable = request && request->number > 0 && !request->image;
				if (out.correctable && error.expectsTool && !request->tools.empty())
					request->expectsTool = true;
				out.error = error.what();
			}
			catch (const std::runtime_error& error)
			{
				out.error = error.what();
			}
			catch (...)
			{
				out.error = "Unable to process the provider response.";
			}
			if (p.provider == Provider::ChatGPT && !out.error.empty() && !out.error.contains("subscription_sharing_"))
			{
				if (status == 401)
					out.error = "Check your ChatGPT account and sign in again in Ember settings.";
				if (status == 403)
					out.error = "ChatGPT plan access was denied. Check account, workspace and region eligibility.";
				if (status == 429)
					out.error = "ChatGPT limit reached. Open Manage usage in Ember settings to check your plan and app limits.";
				if (status == 503)
					out.error = "ChatGPT plan usage is temporarily unavailable. Try again later.";
			}
			if (job->remote && !request->image && !out.web)
				out.cost = EstimateCost(prices, p, out.usage);
			out.httpStatus = status;
			if (request && request->number > 0)
				job->original = std::move(*request);
			if (stop.stop_requested())
			{
				BackgroundJobManager::ReportCancelled();
				out.error = cancelled;
				out.correctable = false;
			}
			else if (!out.error.empty())
			{
				BackgroundJobManager::ReportFailure();
				if (!out.correctable && status)
					out.error += "\nHTTP status: " + std::to_string(status);
			}
			if (!out.error.empty())
			{
				out.models.clear();
				out.calls.clear();
				out.structured = nullptr;
			}
			out.elapsedMs = elapsed();
			std::lock_guard lock(job->mutex);
			job->timer.Stop();
			job->complete = true;
		}, BackgroundJobPolicy::Cancel, visibility);
		workers.push_back(std::move(worker));
	}
	catch (const BackgroundJobCancelled&)
	{
		return fail(cancelled);
	}
	catch (const std::system_error&)
	{
		return fail("Unable to start an AI request worker.");
	}
	catch (const std::runtime_error& error)
	{
		return fail(error.what());
	}
	return job;
}

void ModuleAI::Finish(const Worker& worker)
{
	const Ember::Result& result = worker.job->GetResult();
	if (!result.correctable && !result.error.empty() && result.error != cancelled)
	{
		const Ember::Request& request = worker.job->original;
		std::string detail = result.error;
		if (request.number)
			detail += "\nRequest: " + Ember::RequestCount(request.number, request.limit);
		ReportFailure(request.subagent ? "Subagent generation" : worker.action, detail, ProviderName(worker.provider), worker.model);
	}
	RecordUsage(worker);
}

UpdateStatus ModuleAI::Update()
{
	workerCapacity.Update();
	std::erase_if(workers, [this](const Worker& worker)
	{
		if (!worker.work.Ready())
			return false;
		Finish(worker);
		return true;
	});
	return UPDATE_CONTINUE;
}

bool ModuleAI::CleanUp()
{
	catalog.Stop();
	for (ModuleAI::Worker& worker : workers)
	{
		worker.work.Cancel();
	}
	for (ModuleAI::Worker& worker : workers)
	{
		worker.work.Wait();
		Finish(worker);
	}
	workers.clear();
	return true;
}

namespace Ember
{
	void Operation::Cancel()
	{
		stop.request_stop();
	}

	Request Operation::TakeRequest()
	{
		return std::move(original);
	}

	bool Operation::Done() const
	{
		return complete.load();
	}

	bool Operation::Charged() const
	{
		return remote;
	}
}

bool ModuleAI::IsEnabled() const
{
	return settings.enabled;
}

Ember::Permissions ModuleAI::GetPermissions() const
{
	return settings.permissions;
}

const Ember::Approvals& ModuleAI::GetApprovals() const
{
	return settings.approvals;
}

Ember::Verbosity ModuleAI::GetVerbosity() const
{
	return settings.verbosity;
}

bool ModuleAI::AutomaticCompilation() const
{
	return settings.automaticCompilation;
}

bool ModuleAI::AutoTesting() const
{
	return settings.autoTesting;
}

int ModuleAI::CorrectionLimit() const
{
	return settings.correctionLimit;
}

int ModuleAI::WebLimit() const
{
	return settings.webLimit;
}

int ModuleAI::RequestLimit() const
{
	return settings.requestLimit;
}

bool ModuleAI::RequestsLeft(int used) const
{
	return !settings.requestLimit || used < settings.requestLimit;
}

const Ember::ImageOptions& ModuleAI::GetImages() const
{
	return settings.images;
}

const std::vector<Ember::Profile>& ModuleAI::Profiles() const
{
	return settings.profiles;
}

const std::string& ModuleAI::Warning() const
{
	return status;
}

const std::filesystem::path& ModuleAI::Preferences() const
{
	return directory;
}

const Ember::UsageLog& ModuleAI::GetUsage() const
{
	return usage;
}

const std::string& ModuleAI::UsageError() const
{
	return usageError;
}

std::shared_ptr<const Ember::PriceList> ModuleAI::Prices(Ember::Provider provider) const
{
	return catalog.Find(provider);
}

#include "BackgroundJobManager.h"

thread_local BackgroundJobManager::Job* BackgroundJobManager::current = nullptr;

BackgroundJobManager& BackgroundJobManager::Instance()
{
	static BackgroundJobManager manager;
	return manager;
}

BackgroundJobManager::~BackgroundJobManager()
{
	Shutdown();
}

void BackgroundJobManager::BeginSession()
{
	std::lock_guard lock(mutex);
	if (!stopping)
		return;
	if (!active.empty())
		throw std::logic_error("Previous background jobs still running");
	inactive.clear();
	stopping = false;
}

void BackgroundJobManager::BeginShutdown()
{
	std::vector<std::stop_source> pending;
	{
		std::lock_guard lock(mutex);
		stopping = true;
		for (const BackgroundJobManager::Job& job : active)
		{
			if (job.cancel.stop_possible())
				pending.push_back(job.cancel);
		}
	}
	// Stop callbacks may wake other workers or re-enter the manager.
	for (std::stop_source& cancel : pending)
		cancel.request_stop();
}

void BackgroundJobManager::Shutdown()
{
	BeginShutdown();
	std::unique_lock lock(mutex);
	idle.wait(lock, [this]
	{
		return active.empty();
	});
}

std::thread BackgroundJobManager::Launch(std::string name, std::stop_source cancel,
	std::move_only_function<void(std::stop_token)> task, BackgroundJobVisibility visibility)
{
	std::lock_guard lock(mutex);
	if (stopping && cancel.stop_possible())
		throw BackgroundJobCancelled();
	std::list<Job>::iterator job = active.emplace(active.end(), std::move(name), std::move(cancel), visibility);
	try
	{
		return std::thread([this, job, task = std::move(task)]() mutable
		{
			current = &*job;
			task(job->cancel.get_token());
			task = nullptr;
			current = nullptr;

			std::lock_guard lock(mutex);
			job->end = Clock::now();
			if (job->cancel.stop_requested())
				job->outcome = BackgroundJobStatus::Cancelled;
			if (job->visibility == BackgroundJobVisibility::Visible)
			{
				inactive.splice(inactive.begin(), active, job);
				if (inactive.size() > 64)
					inactive.pop_back();
			}
			else
			{
				active.erase(job);
			}
			if (active.empty())
				idle.notify_all();
		});
	}
	catch (...)
	{
		active.erase(job);
		throw;
	}
}

void BackgroundJobManager::ThrowIfCancelled()
{
	if (current && current->cancel.stop_requested())
		throw BackgroundJobCancelled();
}

void BackgroundJobManager::ReportProgress(uint64_t done, uint64_t total)
{
	if (!current)
		return;
	if (current->total.load(std::memory_order_relaxed) == total)
	{
		current->done.store(done, std::memory_order_relaxed);
		return;
	}
	// Keep Snapshot from pairing a new phase's total with the previous count.
	std::lock_guard lock(Instance().mutex);
	current->total.store(total, std::memory_order_relaxed);
	current->done.store(done, std::memory_order_relaxed);
}

void BackgroundJobManager::ReportFailure()
{
	if (current)
		current->outcome = BackgroundJobStatus::Failed;
}

void BackgroundJobManager::ReportCancelled()
{
	if (current)
		current->outcome = BackgroundJobStatus::Cancelled;
}

std::vector<BackgroundJobInfo> BackgroundJobManager::Snapshot(bool includeInactive) const
{
	std::lock_guard lock(mutex);
	std::vector<BackgroundJobInfo> rows;
	rows.reserve(active.size() + (includeInactive ? inactive.size() : 0));
	auto append = [&](const Job& job, BackgroundJobStatus status, Clock::time_point end)
	{
		if (job.visibility != BackgroundJobVisibility::Visible)
			return;
		rows.push_back({job.name, status, std::chrono::duration_cast<std::chrono::milliseconds>(end - job.start),
			job.done.load(std::memory_order_relaxed), job.total.load(std::memory_order_relaxed)});
	};
	const std::chrono::steady_clock::time_point now = Clock::now();
	for (const BackgroundJobManager::Job& job : active)
	{
		append(job, job.cancel.stop_requested() ? BackgroundJobStatus::Cancelling : BackgroundJobStatus::Running, now);
	}
	if (includeInactive)
	{
		for (const BackgroundJobManager::Job& job : inactive)
			append(job, job.outcome, job.end);
	}
	return rows;
}

void BackgroundJobManager::ClearInactive()
{
	std::lock_guard lock(mutex);
	inactive.clear();
}

BackgroundJobCancelled::BackgroundJobCancelled() : std::runtime_error("Background job cancelled")
{
}

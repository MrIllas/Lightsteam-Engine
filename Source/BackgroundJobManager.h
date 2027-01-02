#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <list>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

enum class BackgroundJobPolicy
{
	Cancel,
	Finish
};
enum class BackgroundJobVisibility
{
	Visible,
	Hidden
};
enum class BackgroundJobStatus
{
	Running,
	Cancelling,
	Completed,
	Cancelled,
	Failed
};

struct BackgroundJobCancelled : std::runtime_error
{
	BackgroundJobCancelled();
};

struct BackgroundJobInfo
{
	std::string name;
	BackgroundJobStatus status;
	std::chrono::milliseconds elapsed;
	uint64_t done, total;
};

// Keep the worker with its owner so borrowed resources outlive every access.
template<typename T> class BackgroundJob
{
	friend class BackgroundJobManager;

public:
	BackgroundJob() = default;
	BackgroundJob(BackgroundJob&&) noexcept = default;
	~BackgroundJob()
	{
		Reset();
	}

	BackgroundJob& operator=(BackgroundJob&& other) noexcept
	{
		if (this != &other)
		{
			Reset();
			cancel = std::move(other.cancel);
			worker = std::move(other.worker);
			result = std::move(other.result);
		}
		return *this;
	}

	bool Valid() const
	{
		return result.valid();
	}
	bool Ready() const
	{
		return Valid() && result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
	}
	bool CancellationRequested() const
	{
		return cancel.stop_requested();
	}
	void Cancel()
	{
		cancel.request_stop();
	}

	void Wait()
	{
		if (worker.joinable())
			worker.join();
	}

	T Get()
	{
		Wait();
		return result.get();
	}

	void Reset()
	{
		if (Valid() && !Ready())
			Cancel();
		Wait();
		result = {};
		cancel = std::stop_source(std::nostopstate);
	}

private:
	std::stop_source cancel{std::nostopstate};
	std::thread worker;
	std::future<T> result;
};

class BackgroundJobManager
{
public:
	static BackgroundJobManager& Instance();
	void BeginSession();
	void BeginShutdown();
	void Shutdown();

	template<typename Function>
	BackgroundJob<std::invoke_result_t<Function&, std::stop_token>> Start(std::string name, Function function,
		BackgroundJobPolicy policy = BackgroundJobPolicy::Cancel,
		BackgroundJobVisibility visibility = BackgroundJobVisibility::Visible)
	{
		using Result = std::invoke_result_t<Function&, std::stop_token>;
		BackgroundJob<Result> job;
		if (policy == BackgroundJobPolicy::Cancel)
			job.cancel = std::stop_source();
		std::packaged_task<Result(std::stop_token)> task([function = std::move(function)](std::stop_token stop) mutable -> Result
		{
			try
			{
				Function run = std::move(function);
				return run(stop);
			}
			catch (const BackgroundJobCancelled&)
			{
				ReportCancelled();
				throw;
			}
			catch (...)
			{
				ReportFailure();
				throw;
			}
		});
		job.result = task.get_future();
		job.worker = Launch(std::move(name), job.cancel, std::move(task), visibility);
		return job;
	}

	static void ThrowIfCancelled();
	static void ReportProgress(uint64_t done, uint64_t total);
	static void ReportFailure();
	static void ReportCancelled();
	std::vector<BackgroundJobInfo> Snapshot(bool includeInactive = true) const;
	void ClearInactive();

private:
	BackgroundJobManager() = default;
	~BackgroundJobManager();
	using Clock = std::chrono::steady_clock;
	struct Job
	{
		std::string name;
		std::stop_source cancel;
		BackgroundJobVisibility visibility = BackgroundJobVisibility::Visible;
		Clock::time_point start = Clock::now(), end;
		std::atomic<uint64_t> done = 0, total = 0;
		BackgroundJobStatus outcome = BackgroundJobStatus::Completed;
	};
	std::thread Launch(std::string name, std::stop_source cancel, std::move_only_function<void(std::stop_token)> task,
		BackgroundJobVisibility visibility);
	static thread_local Job* current;
	mutable std::mutex mutex;
	std::condition_variable idle;
	std::list<Job> active, inactive;
	bool stopping = false;
};

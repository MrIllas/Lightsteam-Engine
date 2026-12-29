#ifdef __APPLE__
#include "Platform/macOS/Desktop.h"
#endif
#define NOMINMAX
#include "EmberCapacity.h"
#include "LSUUID.h"
#ifdef _WIN32
#include <Windows.h>
#endif
#include <algorithm>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		// Creation is atomic. Windows returns a slot even if an editor crashes.
		std::shared_ptr<void> Claim(const std::string& name)
		{
#ifdef _WIN32
			HANDLE handle = CreateEventA(nullptr, TRUE, FALSE, name.c_str());
			if (!handle) throw std::runtime_error("Cannot access the shared Ember worker limit.");
			if (GetLastError() == ERROR_ALREADY_EXISTS)
			{
				CloseHandle(handle);
				return {};
			}
			return {handle, CloseHandle};
#else
			return Mac::TryLock(name);
#endif
		}
	}

	WorkerCapacity::WorkerCapacity() : session(LS_UUID::Generate())
	{
	}

	const std::string& WorkerCapacity::Session() const
	{
		return session;
	}

	void WorkerCapacity::JoinPractice(const std::string& owner)
	{
		if (!owner.empty())
		{
			if (owner.size() != 36 || owner.find_first_not_of("0123456789abcdef-") != owner.npos)
			{
				throw std::runtime_error("Invalid practice session.");
			}
			session = owner;
		}
		practice = true;
	}

	bool WorkerCapacity::Practicing() const
	{
		return practice;
	}

	std::shared_ptr<void> WorkerCapacity::TryAcquire(int limit)
	{
		if (limit <= 0 || limit > 16 || saturated) return {};
		const std::string prefix = "Local\\Lightsteam.Ember." + session + ".";
		const auto priority = prefix + "foreground";
		if (practice)
		{
#ifdef _WIN32
			if (HANDLE pending = OpenEventA(SYNCHRONIZE, FALSE, priority.c_str()))
			{
				CloseHandle(pending);
				saturated = true;
				return {};
			}
			if (GetLastError() != ERROR_FILE_NOT_FOUND) throw std::runtime_error("Cannot check Ember worker availability.");
#else
			if (!Mac::TryLock(priority))
			{
				saturated = true;
				return {};
			}
#endif
		}
		// If the user lowered the limit, let the existing workers finish first.
		const auto active = std::ranges::count_if(owned, [](const auto& entry) { return !entry.expired(); });
		for (int i = 0; active < limit && i < limit; ++i)
		{
			if (!owned[i].expired()) continue;
			auto slot = Claim(prefix + std::to_string(i));
			if (slot)
			{
				owned[i] = slot;
				foreground.reset();
				return slot;
			}
		}
		saturated = true;
		if (!practice)
		{
			if (!foreground) foreground = Claim(priority);
			lastWait = Clock::now();
		}
		return {};
	}

	void WorkerCapacity::Update()
	{
		saturated = false;
		// An unrelated cancellation must not leave the background editors blocked.
		if (foreground && Clock::now() - lastWait > std::chrono::milliseconds(250)) foreground.reset();
	}
}

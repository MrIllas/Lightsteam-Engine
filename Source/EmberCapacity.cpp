#define NOMINMAX
#include "EmberCapacity.h"
#include "LSUUID.h"
#include <Windows.h>
#include <algorithm>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		// Creation is atomic. Windows returns a slot even if an editor crashes.
		std::shared_ptr<void> Claim(const std::string& name)
		{
			HANDLE handle = CreateEventA(nullptr, TRUE, FALSE, name.c_str());
			if (!handle)
				throw std::runtime_error("Cannot access the shared Ember worker limit.");
			if (GetLastError() == ERROR_ALREADY_EXISTS)
			{
				CloseHandle(handle);
				return {};
			}
			return {handle, CloseHandle};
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
		if (limit <= 0 || limit > 16 || saturated)
			return {};
		const std::string prefix = "Local\\Lightsteam.Ember." + session + ".";
		const std::string priority = prefix + "foreground";
		if (practice)
		{
			if (HANDLE pending = OpenEventA(SYNCHRONIZE, FALSE, priority.c_str()))
			{
				CloseHandle(pending);
				saturated = true;
				return {};
			}
			if (GetLastError() != ERROR_FILE_NOT_FOUND)
				throw std::runtime_error("Cannot check Ember worker availability.");
		}
		// If the user lowered the limit, let the existing workers finish first.
		const std::ptrdiff_t active = std::ranges::count_if(owned, [](const std::weak_ptr<void>& entry)
		{
			return !entry.expired();
		});
		for (int i = 0; active < limit && i < limit; ++i)
		{
			if (!owned[i].expired())
				continue;
			std::shared_ptr<void> slot = Claim(prefix + std::to_string(i));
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
			if (!foreground)
				foreground = Claim(priority);
			lastWait = Clock::now();
		}
		return {};
	}

	void WorkerCapacity::Update()
	{
		saturated = false;
		// An unrelated cancellation must not leave the background editors blocked.
		if (foreground && Clock::now() - lastWait > std::chrono::milliseconds(250))
			foreground.reset();
	}
}

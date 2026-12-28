#pragma once
#include <array>
#include <chrono>
#include <memory>
#include <string>

namespace Ember
{
	// Shared by the visible editor and its hidden practice processes.
	class WorkerCapacity
	{
	public:
		WorkerCapacity();
		const std::string& Session() const;
		void JoinPractice(const std::string& session);
		bool Practicing() const;
		std::shared_ptr<void> TryAcquire(int limit);
		void Update();

	private:
		using Clock = std::chrono::steady_clock;
		std::string session;
		bool practice = false;
		std::array<std::weak_ptr<void>, 16> owned;
		bool saturated = false;
		std::shared_ptr<void> foreground;
		Clock::time_point lastWait;
	};
}

#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace Ember
{
	enum class RequestPhase;

	// The order matches the animation atlas and the saved conversation counters.
	enum class Activity : unsigned
	{
		Think,
		Plan,
		Write,
		Program,
		ReadCode,
		Debug,
		Compile,
		Research,
		Search,
		Construct,
		Place,
		Physics,
		Animate,
		Materials,
		Shaders,
		Lighting,
		Camera,
		Audio,
		Interface,
		Paint,
		Assets,
		Import,
		Save,
		Play,
		Review,
		Configure,
		Build,
		Delegate,
		Communicate,
		Wait,
		Approval,
		Error,
		Success,
		Web,
		Count
	};

	using ActivityTimes = std::array<uint64_t, static_cast<size_t>(Activity::Count)>; // Microseconds
	Activity ActionActivity(std::string_view action);
	Activity PhaseActivity(RequestPhase phase, Activity fallback);
	const char* ActivityName(Activity activity);
	void AddTimes(ActivityTimes& totals, const ActivityTimes& times);

	class ActivityClock
	{
	public:
		void Start(Activity next);
		void Stop();
		ActivityTimes Read() const;
		void Add(const ActivityTimes& times);

	private:
		ActivityTimes totals{};
		Activity current = Activity::Count;
		std::chrono::steady_clock::time_point started;
	};
}

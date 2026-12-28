#pragma once
#include <chrono>
#include <string>
#include <string_view>

struct ImVec2;

namespace Ember
{
	struct Conversation;

	// Animation state belongs to the individual agent and is shared by all its views.
	class Mascot
	{
	public:
		void Update(const Conversation& chat, std::string_view status = {}, std::string_view assignment = {});
		void Draw(ImVec2 pos, float size, bool variants, unsigned identity = 0) const;

	private:
		enum class Pose : unsigned
		{
			Think, Plan, Write, Program, ReadCode, Debug, Compile, Research, Search, Construct, Place,
			Physics, Animate, Materials, Shaders, Lighting, Camera, Audio, Interface, Paint, Assets, Import,
			Save, Play, Review, Configure, Build, Delegate, Communicate, Wait, Approval, Error, Success, Count
		};

		static Pose Action(std::string_view action);
		static Pose Assignment(std::string_view assignment);
		Pose Current(const Conversation& chat, std::string_view status) const;
		Pose pose = Pose::Think;
		Pose pending = Pose::Think;
		Pose specialty = Pose::Think;
		std::string lastAssignment;
		bool hasPending = false;
		bool paused = false;
		std::chrono::steady_clock::time_point changed;
		std::size_t previousTurn = 0;
		std::size_t previousStep = 0;
	};
}

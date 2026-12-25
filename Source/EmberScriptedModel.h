#pragma once
#include "Ember.h"
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

// Tests only: a loopback server that answers like an OpenAI-compatible provider. It never leaves this computer.
namespace Ember
{
	class ScriptedModel
	{
	public:
		using Json = nlohmann::json;
		using Handler = std::function<Json(const Json&)>; // Returns the message, or {"status": code}.

		explicit ScriptedModel(Handler handler);
		~ScriptedModel();
		ScriptedModel(const ScriptedModel&) = delete;
		ScriptedModel& operator=(const ScriptedModel&) = delete;

		std::string Endpoint() const { return "http://127.0.0.1:" + std::to_string(port); }

		static Json Say(const std::string& text);
		static Json Call(const std::string& tool, const Json& arguments);

	private:
		void Serve(std::stop_token stop);
		void Answer(uintptr_t peer);

		Handler handler;
		uintptr_t listener;
		int port = 0;
		std::jthread thread;
	};
}

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include "EmberScriptedModel.h"
#include <cstdio>
#include <format>
#include <stdexcept>

#pragma comment(lib, "ws2_32.lib")

namespace Ember
{
	ScriptedModel::ScriptedModel(Handler value) : handler(std::move(value)), listener(INVALID_SOCKET)
	{
		WSADATA data{};
		if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw std::runtime_error("Winsock failed.");
		listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		int length = sizeof(address);
		if (bind(listener, reinterpret_cast<sockaddr*>(&address), length) != 0 ||
			getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) != 0 || listen(listener, 16) != 0)
		{
			closesocket(listener);
			WSACleanup();
			throw std::runtime_error("The scripted model did not start.");
		}
		port = ntohs(address.sin_port);
		thread = std::jthread([this](std::stop_token stop) { Serve(stop); });
	}

	ScriptedModel::~ScriptedModel()
	{
		thread.request_stop();
		thread.join();
		closesocket(listener);
		WSACleanup();
	}

	ScriptedModel::Json ScriptedModel::Say(const std::string& text)
	{
		return {{"role", "assistant"}, {"content", text}};
	}

	ScriptedModel::Json ScriptedModel::Call(const std::string& tool, const Json& arguments)
	{
		return {{"role", "assistant"}, {"content", nullptr},
			{"tool_calls", {{{"id", "call"}, {"type", "function"}, {"function", {{"name", tool}, {"arguments", arguments.dump()}}}}}}};
	}

	void ScriptedModel::Serve(std::stop_token stop)
	{
		while (!stop.stop_requested())
		{
			fd_set readable{};
			FD_SET(listener, &readable);
			timeval timeout{0, 50000};
			if (select(0, &readable, nullptr, nullptr, &timeout) != 1) continue;
			const SOCKET peer = accept(listener, nullptr, nullptr);
			if (peer != INVALID_SOCKET) Answer(peer);
		}
	}

	void ScriptedModel::Answer(uintptr_t peer)
	{
		std::string text;
		Json posted;
		for (char bytes[8192];;)
		{
			const int count = recv(peer, bytes, sizeof(bytes), 0);
			if (count <= 0) break;
			text.append(bytes, count);
			const auto end = text.find("\r\n\r\n");
			if (end == text.npos) continue;
			if (text.starts_with("GET ")) break;
			posted = Json::parse(text.substr(end + 4), nullptr, false);
			if (!posted.is_discarded()) break;
		}
		std::string status = "200 OK", body = R"({"data":[{"id":"practice"}]})";
		if (posted.is_object())
		{
			Json message;
			try
			{
				message = handler(posted);
			}
			catch (const std::exception& e)
			{
				fprintf(stderr, "Scripted model: %s\n%s\n", e.what(), posted.at("messages").dump().substr(0, 20000).c_str());
				message = {{"status", 500}};
			}
			if (message.contains("status")) status = std::to_string(message.at("status").get<int>()) + " Error";
			const bool calls = message.contains("tool_calls");
			body = Json{{"choices", {{{"index", 0}, {"message", message}, {"finish_reason", calls ? "tool_calls" : "stop"}}}},
				{"usage", {{"prompt_tokens", 1000}, {"completion_tokens", 100}, {"total_tokens", 1100}}}}.dump();
		}
		const auto reply = std::format("HTTP/1.1 {}\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{}", status, body.size(), body);
		send(peer, reply.data(), int(reply.size()), 0);
		closesocket(peer);
	}
}

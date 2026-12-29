#include "EmberHttp.h"
#include "EmberProtocol.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
using INTERNET_PORT = uint16_t;
using DWORD = unsigned;
constexpr INTERNET_PORT INTERNET_DEFAULT_HTTP_PORT = 80, INTERNET_DEFAULT_HTTPS_PORT = 443;
constexpr unsigned WINHTTP_ACCESS_TYPE_NO_PROXY = 0, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY = 1;
#endif
#pragma comment(lib, "winhttp.lib")

namespace Ember
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr auto noDeadline = (Clock::time_point::max)();
		constexpr size_t maxBytes = 32 * 1024 * 1024;

		struct Origin
		{
			std::wstring host;
			INTERNET_PORT port;
			bool secure;
		};

		std::string ParseOrigin(const Profile& profile, Origin& origin)
		{
			std::string_view url = profile.endpoint;
			if (!Local(profile.provider) && url != DefaultEndpoint(profile.provider))
			{
				return "Use the official server address for this provider.";
			}
			origin.secure = url.starts_with("https://");
			if (!origin.secure && (!Local(profile.provider) || !url.starts_with("http://")))
			{
				return "The server URL must start with http:// or https://.";
			}
			url.remove_prefix(origin.secure ? 8 : 7);
			if (url.ends_with('/')) url.remove_suffix(1);

			// Accept an origin only. Provider adapters own all paths and query parameters.
			const bool ipv6 = url.starts_with('[');
			const size_t colon = url.find(':', ipv6 ? url.find(']') : 0);
			const auto host = url.substr(0, colon);
			constexpr auto addressError = "Enter a host and optional port, without credentials, path or query.";
			if (host.empty() || host.size() > 255) return addressError;
			if (ipv6)
			{
				if (!host.ends_with(']') || host.find(':') == host.npos ||
					host.substr(1, host.size() - 2).find_first_not_of("0123456789abcdefABCDEF:.") != host.npos)
				{
					return addressError;
				}
			}
			else if (host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") != host.npos)
			{
				return addressError;
			}
			origin.host.assign(host.begin(), host.end());
			origin.port = origin.secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
			if (colon != url.npos)
			{
				const char* end = url.data() + url.size();
				const auto [last, error] = std::from_chars(url.data() + colon + 1, end, origin.port);
				if (error != std::errc{} || last != end || !origin.port) return "Enter a port from 1 to 65535.";
			}
			return {};
		}

#ifdef _WIN32
		[[noreturn]] void NetworkError(DWORD error)
		{
			switch (error)
			{
				case ERROR_WINHTTP_TIMEOUT: throw std::runtime_error(requestTimeout);
				case ERROR_WINHTTP_NAME_NOT_RESOLVED: throw std::runtime_error("Cannot resolve the server name. Check the URL and network.");
				case ERROR_WINHTTP_CANNOT_CONNECT: throw std::runtime_error("Cannot connect");
				case ERROR_WINHTTP_SECURE_FAILURE: throw std::runtime_error("TLS failed. Check the server certificate and your system clock.");
				default: throw std::runtime_error("Network request failed (WinHTTP " + std::to_string(error) + ").");
			}
		}

#endif
		const char* StatusReason(unsigned status)
		{
			const char* reason = "Check the server status and request settings.";
			if (status >= 300 && status < 400) reason = "Redirect blocked. Use the server's direct URL.";
			if (status == 400 || status == 422) reason = "Check the model and its advanced settings.";
			if (status == 401 || status == 403) reason = "Check the API key and its permissions.";
			if (status == 402) reason = "Check your provider account balance.";
			if (status == 404) reason = "Check the model ID and server API support.";
			if (status == 429) reason = "Check your quota or retry later.";
			if (status >= 500) reason = "The provider reported a server error. Try again later.";
			return reason;
		}

#ifdef _WIN32
		auto MakeHandle(HINTERNET value)
		{
			if (!value) NetworkError(GetLastError());
			return std::unique_ptr<void, decltype(&WinHttpCloseHandle)>(value, WinHttpCloseHandle);
		}

		// The worker alone calls WinHTTP. Closing a pending async request cancels it,
		// but WinHTTP can still access both buffers until its final closing callback.
		struct Transfer
		{
			~Transfer()
			{
				SecureZeroMemory(payload.data(), payload.size());
				SecureZeroMemory(buffer, sizeof(buffer));
			}
			std::string payload;
			char buffer[16384];
			std::mutex mutex;
			std::condition_variable_any changed;
			bool ready = false;
			bool sent = false;
			DWORD error = 0, bytes = 0;

			static void CALLBACK Notify(HINTERNET, DWORD_PTR context, DWORD event, void* data, DWORD size)
			{
				auto* self = reinterpret_cast<Transfer*>(context);
				if (event == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)
				{
					delete self;
					return;
				}
				std::lock_guard lock(self->mutex);
				if (event == WINHTTP_CALLBACK_STATUS_SENDING_REQUEST) return;
				if (event == WINHTTP_CALLBACK_STATUS_REQUEST_SENT)
				{
					self->sent = true;
					self->changed.notify_one();
					return;
				}
				if (event == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
				{
					self->error = static_cast<WINHTTP_ASYNC_RESULT*>(data)->dwError;
				}
				self->bytes = event == WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE ? *static_cast<DWORD*>(data) : size;
				self->ready = true;
				self->changed.notify_one();
			}

			DWORD Wait(BOOL started, std::stop_token stop, Clock::time_point deadline,
				const std::function<void()>& onSent = {})
			{
				if (!started) NetworkError(GetLastError());
				std::unique_lock lock(mutex);
				auto waitFor = [&](auto condition)
				{
					if (deadline == noDeadline) changed.wait(lock, stop, condition);
					else changed.wait_until(lock, stop, deadline, condition);
					if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
					if (!condition() || Clock::now() >= deadline) NetworkError(ERROR_WINHTTP_TIMEOUT);
					if (error) NetworkError(error);
				};
				if (onSent)
				{
					waitFor([this] { return sent || ready; });
					lock.unlock();
					onSent();
					lock.lock();
				}
				waitFor([this] { return ready; });
				ready = false;
				return bytes;
			}
		};

#endif
		void SendRequest(const Origin& origin, DWORD proxy, int timeout, std::wstring headers, const std::string& path,
			const std::string& body, std::stop_token stop, unsigned& status, const std::function<void(std::string_view)>& consume,
			const std::function<void()>& onSent = {});
	}

	std::string ValidateEndpoint(const Profile& profile)
	{
		Origin origin;
		return ParseOrigin(profile, origin);
	}

	void Http(const Profile& profile, const std::string& key, const std::string& path, const std::string& body,
		std::stop_token stop, unsigned& status, const std::function<void(std::string_view)>& consume, const std::string& contentType,
		std::string_view sessionId, const std::function<void()>& onSent)
	{
		status = 0;
		if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
		Origin origin;
		if (auto error = ParseOrigin(profile, origin); !error.empty()) throw std::runtime_error(error);
		if (body.size() > maxBytes) throw std::runtime_error("Request exceeds 32 MiB.");
		if (!path.starts_with('/') || path.starts_with("//") || path.find_first_of("\r\n\\#\0", 0, 5) != path.npos)
		{
			throw std::runtime_error("Invalid provider API path.");
		}
		if (profile.timeout < 0 || profile.timeout > 86400) throw std::runtime_error("Invalid request timeout.");
		if (key.empty() && !Local(profile.provider)) throw std::runtime_error("Enter an API key.");
		for (unsigned char c : key)
		{
			if (c < 33 || c > 126) throw std::runtime_error("Check the API key for spaces or invalid characters.");
		}

		const auto proxy = Local(profile.provider) ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
		std::wstring headers;
		if (!body.empty()) headers = L"Content-Type: " + std::wstring(contentType.begin(), contentType.end()) + L"\r\n";
		if (profile.provider == Provider::OpenCode && !body.empty())
		{
			if (sessionId.empty() || sessionId.size() > 64 || sessionId.find_first_not_of("0123456789abcdef-") != sessionId.npos)
			{
				throw std::runtime_error("Invalid OpenCode session ID.");
			}
			headers += L"x-opencode-session: ";
			headers.append(sessionId.begin(), sessionId.end());
			headers += L"\r\n";
		}
		if (!key.empty())
		{
			headers += profile.provider == Provider::Anthropic ? L"anthropic-version: 2023-06-01\r\nx-api-key: " : L"Authorization: Bearer ";
			headers.append(key.begin(), key.end());
			headers += L"\r\n";
		}
		SendRequest(origin, proxy, profile.timeout, std::move(headers), path, body, stop, status, consume, onSent);
	}

	std::string OpenAIForm(const std::string& path, const std::string& body, std::stop_token stop, unsigned& status)
	{
		const Origin origin{L"auth.openai.com", INTERNET_DEFAULT_HTTPS_PORT, true};
		std::string data;
		SendRequest(origin, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 15, L"Content-Type: application/x-www-form-urlencoded\r\n",
			path, body, stop, status, [&](std::string_view bytes) { data.append(bytes); });
		return data;
	}

	std::string HttpDownload(const std::string& host, const std::string& path, std::stop_token stop)
	{
		const Origin origin{{host.begin(), host.end()}, INTERNET_DEFAULT_HTTPS_PORT, true};
		std::string data;
		unsigned status = 0;
		SendRequest(origin, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 10, L"Accept: application/json\r\n", path, {}, stop, status,
			[&](std::string_view bytes) { data.append(bytes); });
		return data;
	}

	namespace
	{
		void SendRequest(const Origin& origin, DWORD proxy, int timeout, std::wstring headers, const std::string& path,
			const std::string& body, std::stop_token stop, unsigned& status, const std::function<void(std::string_view)>& consume,
			const std::function<void()>& onSent)
		{
#ifdef _WIN32
			auto deadline = noDeadline;
			if (timeout > 0) deadline = Clock::now() + std::chrono::seconds(timeout);
			auto session = MakeHandle(WinHttpOpen(L"Lightsteam/Ember", proxy, nullptr, nullptr, WINHTTP_FLAG_ASYNC));
			const int ms = timeout * 1000;
			if (!WinHttpSetTimeouts(session.get(), ms, ms, ms, ms)) NetworkError(GetLastError());
			// WinHTTP also has an independent deadline for receiving all response headers.
			DWORD headerTimeout = timeout == 0 ? INFINITE : static_cast<DWORD>(ms);
			if (!WinHttpSetOption(session.get(), WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &headerTimeout, sizeof(headerTimeout)))
			{
				NetworkError(GetLastError());
			}
			auto connection = MakeHandle(WinHttpConnect(session.get(), origin.host.c_str(), origin.port, 0));
			const std::wstring route(path.begin(), path.end());
			auto request = MakeHandle(WinHttpOpenRequest(connection.get(), body.empty() ? L"GET" : L"POST",
				route.c_str(), nullptr, nullptr, nullptr, origin.secure ? WINHTTP_FLAG_SECURE : 0));
			DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
			if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)))
			{
				NetworkError(GetLastError());
			}

			auto pending = std::make_unique<Transfer>();
			pending->payload = body;
			DWORD_PTR context = reinterpret_cast<DWORD_PTR>(pending.get());
			DWORD events = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES;
			if (onSent) events |= WINHTTP_CALLBACK_FLAG_SEND_REQUEST;
			if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) ||
				WinHttpSetStatusCallback(request.get(), Transfer::Notify, events, 0) == WINHTTP_INVALID_STATUS_CALLBACK) NetworkError(GetLastError());
			auto* transfer = pending.release(); // HANDLE_CLOSING owns the lifetime from here.
			if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
			const auto size = static_cast<DWORD>(body.size());
			const BOOL sent = WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
				size ? transfer->payload.data() : nullptr, size, size, context);
			SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
			transfer->Wait(sent, stop, deadline, onSent);
			transfer->Wait(WinHttpReceiveResponse(request.get(), nullptr), stop, deadline);
			DWORD code = 0, length = sizeof(code);
			if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
					nullptr, &code, &length, nullptr)) NetworkError(GetLastError());
			status = code;
			auto read = [&](Clock::time_point limit) -> std::string_view
			{
				// A live SSE connection can stay open indefinitely between small deltas.
				// Request only bytes already received instead of waiting for a full read.
				const DWORD available = transfer->Wait(WinHttpQueryDataAvailable(request.get(), nullptr), stop, limit);
				if (!available) return {};
				const DWORD wanted = available < sizeof(transfer->buffer) ? available : sizeof(transfer->buffer);
				const DWORD count = transfer->Wait(WinHttpReadData(request.get(), transfer->buffer,
													   wanted, nullptr),
					stop, limit);
				return {transfer->buffer, count};
			};
			if (status < 200 || status >= 300)
			{
				if (origin.host == L"auth.openai.com") throw std::runtime_error("OpenAI authorization failed.");
				const auto fallback = StatusReason(status);
				if (status < 400) throw std::runtime_error(fallback);
				// A missing, oversized or stalled error body must not hide the HTTP failure.
				std::string details;
				const auto limit = (std::min)(deadline, Clock::now() + std::chrono::seconds(1));
				try
				{
					for (;;)
					{
						const auto bytes = read(limit);
						if (bytes.empty()) break;
						if (details.size() + bytes.size() > 16384) throw std::runtime_error(fallback);
						details.append(bytes);
					}
				}
				catch (const std::runtime_error&)
				{
					if (stop.stop_requested()) throw;
					throw std::runtime_error(fallback);
				}
				const auto data = nlohmann::json::parse(details, nullptr, false);
				const auto reason = ProviderError(data, fallback);
				if (status == 403 && path == goUsagePath && data.contains("error") &&
					data.at("error").contains("type") && data.at("error").at("type") == "EntitlementError")
				{
					throw GoEntitlementError(reason);
				}
				if ((status == 400 || status == 422) && EffortRejected(data)) throw RejectedEffort(reason);
				throw std::runtime_error(reason);
			}

			size_t total = 0;
			for (;;)
			{
				const auto bytes = read(deadline);
				if (bytes.empty()) break;
				total += bytes.size();
				if (total > maxBytes) throw std::runtime_error("Response exceeds 32 MiB.");
				consume(bytes);
			}
#else
			struct Transfer
			{
				CURL* curl;
				std::stop_token stop;
				const std::function<void(std::string_view)>& consume;
				std::exception_ptr error;
				size_t total = 0;
				std::string details;
				static size_t Write(char* data, size_t size, size_t count, void* context) noexcept
				{
					auto& self = *static_cast<Transfer*>(context);
					try
					{
						const auto bytes = size * count;
						if ((self.total += bytes) > maxBytes) throw std::runtime_error("Response exceeds 32 MiB.");
						long code = 0;
						curl_easy_getinfo(self.curl, CURLINFO_RESPONSE_CODE, &code);
						if (code >= 200 && code < 300) self.consume({data, bytes});
						else if (self.details.size() < 65536) self.details.append(data, bytes);
						return bytes;
					}
					catch (...) { self.error = std::current_exception(); return 0; }
				}
				static int Cancel(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
				{
					return static_cast<Transfer*>(context)->stop.stop_requested();
				}
			};
			static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
			if (initialized != CURLE_OK) throw std::runtime_error("Cannot initialize HTTP");
			std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
			auto curl = handle.get();
			if (!curl) throw std::runtime_error("Cannot initialize HTTP");
			const auto url = std::string(origin.secure ? "https://" : "http://") +
				std::string(origin.host.begin(), origin.host.end()) + ":" + std::to_string(origin.port) + path;
			Transfer transfer{curl, stop, consume};
			std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> list(nullptr, curl_slist_free_all);
			while (!headers.empty())
			{
				auto end = headers.find(L"\r\n");
				if (end == headers.npos) throw std::runtime_error("Invalid header");
				std::string field(headers.begin(), headers.begin() + end);
				auto next = curl_slist_append(list.get(), field.c_str());
				if (!next) throw std::bad_alloc();
				list.release();
				list.reset(next);
				headers.erase(0, end + 2);
			}
			curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
			curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list.get());
			curl_easy_setopt(curl, CURLOPT_TIMEOUT, long(timeout));
			curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
			curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
			if (!proxy) curl_easy_setopt(curl, CURLOPT_PROXY, "");
			if (!body.empty())
			{
				curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.data());
				curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, long(body.size()));
			}
			curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Transfer::Write);
			curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
			curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
			curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Transfer::Cancel);
			curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
			if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
			if (onSent) onSent();
			auto result = curl_easy_perform(curl);
			long code = 0;
			curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
			status = unsigned(code);
			if (transfer.error) std::rethrow_exception(transfer.error);
			if (stop.stop_requested()) throw std::runtime_error("Request cancelled.");
			if (result == CURLE_OPERATION_TIMEDOUT) throw std::runtime_error(requestTimeout);
			if (result != CURLE_OK) throw std::runtime_error(curl_easy_strerror(result));
			if (status < 200 || status >= 300)
			{
				if (origin.host == L"auth.openai.com") throw std::runtime_error(StatusReason(status));
				const auto data = nlohmann::json::parse(transfer.details, nullptr, false);
				auto reason = ProviderError(data, StatusReason(status));
				if ((status == 400 || status == 422) && EffortRejected(data)) throw RejectedEffort(reason);
				if (status == 403 && path == goUsagePath && data.contains("error") &&
					data.at("error").value("type", "") == "EntitlementError") throw GoEntitlementError(reason);
				throw std::runtime_error(reason);
			}
#endif
		}
	}
}

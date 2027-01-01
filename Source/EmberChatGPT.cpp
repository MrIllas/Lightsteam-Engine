#include "EmberChatGPT.h"
#include "Tools/NlohmannUtilities.h"
#include "EmberHttp.h"
#include <Nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <map>
#include <stdexcept>
#include <thread>
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <wincrypt.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")

namespace Ember::ChatGPT
{
	namespace
	{
		using Json = nlohmann::json;
		using namespace std::chrono_literals;
		using Clock = std::chrono::steady_clock;
		using Fields = std::map<std::string, std::string>;
		constexpr const char* issuer = "https://auth.openai.com";
		constexpr const char* resource = "https://api.openai.com/v1";
		constexpr const char* dynamicClient = "dynamic_agent_client";
		constexpr const char* tokenPath = "/api/accounts/oauth/token";
		constexpr const wchar_t* storeKey = L"Software\\Lightsteam\\Engine\\Ember";
		constexpr const wchar_t* storeName = L"ChatGPT";
		constexpr const char* storageError = "Cannot access the ChatGPT accounts protected by this Windows user.";
		constexpr const char* signIn = "Continue with ChatGPT in Ember settings to sign in again.";
		constexpr const char* noPlan = "ChatGPT plan usage is disabled. Grant permission in Ember settings or select an API key profile.";
		constexpr const char* invalidToken = "Could not verify the OpenAI sign-in. Check your system clock and try again.";

		void Require(bool ok, const char* message)
		{
			if (!ok)
				throw std::runtime_error(message);
		}

		void CheckStop(std::stop_token stop)
		{
			Require(!stop.stop_requested(), "Sign-in cancelled.");
		}

		std::string Random(size_t size = 32)
		{
			std::string value(size, '\0');
			Require(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(value.data()), ULONG(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0,
				"Cannot start secure sign-in.");
			return value;
		}

		std::string Uuid()
		{
			std::string bytes = Random(16);
			bytes[6] = char((bytes[6] & 15) | 0x40);
			bytes[8] = char((bytes[8] & 63) | 0x80);
			constexpr const char* hex = "0123456789abcdef";
			std::string result;
			for (size_t i = 0; i < bytes.size(); ++i)
			{
				if (i == 4 || i == 6 || i == 8 || i == 10)
					result += '-';
				unsigned char b = static_cast<unsigned char>(bytes[i]);
				result += hex[b >> 4];
				result += hex[b & 15];
			}
			return result;
		}

		// A rotating refresh token must only be consumed by one editor at a time.
		// Never hold this lock while waiting for the user in the browser.
		struct Lock
		{
			std::unique_ptr<void, decltype(&CloseHandle)> handle{CreateMutexW(nullptr, FALSE, L"Global\\LightsteamEmberChatGPT"), CloseHandle};
			explicit Lock(std::stop_token stop)
			{
				std::chrono::steady_clock::time_point deadline = Clock::now() + 40s;
				for (;;)
				{
					CheckStop(stop);
					DWORD result = WaitForSingleObject(handle.get(), 100);
					if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED)
						break;
					Require(result == WAIT_TIMEOUT && Clock::now() < deadline, "ChatGPT accounts are busy. Try again.");
				}
			}
			~Lock()
			{
				ReleaseMutex(handle.get());
			}
		};

		// One atomic registry value keeps the host ID and all rotating tokens together.
		// User-scoped DPAPI also protects registrations larger than a generic credential.
		Json Load()
		{
			DWORD size = 0;
			long status = RegGetValueW(HKEY_CURRENT_USER, storeKey, storeName, RRF_RT_REG_BINARY, nullptr, nullptr, &size);
			if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)
				return {{"accounts", Json::object()}};
			Require(status == ERROR_SUCCESS && size && size <= 4 * 1024 * 1024, storageError);
			std::vector<BYTE> bytes(size);
			Require(RegGetValueW(HKEY_CURRENT_USER, storeKey, storeName, RRF_RT_REG_BINARY, nullptr, bytes.data(), &size) == ERROR_SUCCESS,
				storageError);
			DATA_BLOB encrypted{size, bytes.data()}, plain{};
			Require(
				CryptUnprotectData(&encrypted, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain) != FALSE, storageError);
			std::unique_ptr<void, decltype(&LocalFree)> owned(plain.pbData, LocalFree);
			nlohmann::json data = Json::parse(plain.pbData, plain.pbData + plain.cbData, nullptr, false);
			SecureZeroMemory(plain.pbData, plain.cbData);
			Require(data.contains("accounts") && data.at("accounts").is_object() && data.contains("host"), storageError);
			return data;
		}

		void Save(const Json& data)
		{
			std::string text = data.dump();
			DATA_BLOB plain{DWORD(text.size()), reinterpret_cast<BYTE*>(text.data())}, encrypted{};
			const BOOL ok = CryptProtectData(&plain, L"Lightsteam Ember", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &encrypted);
			SecureZeroMemory(text.data(), text.size());
			Require(ok != FALSE, storageError);
			std::unique_ptr<void, decltype(&LocalFree)> owned(encrypted.pbData, LocalFree);
			Require(encrypted.cbData <= 4 * 1024 * 1024 &&
					RegSetKeyValueW(HKEY_CURRENT_USER, storeKey, storeName, REG_BINARY, encrypted.pbData, encrypted.cbData) == ERROR_SUCCESS,
				storageError);
		}

		std::string Base64Url(std::string_view bytes)
		{
			DWORD size = 0;
			const unsigned char* data = reinterpret_cast<const BYTE*>(bytes.data());
			constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
			Require(CryptBinaryToStringA(data, DWORD(bytes.size()), flags, nullptr, &size) != FALSE, invalidToken);
			std::string result(size, '\0');
			Require(CryptBinaryToStringA(data, DWORD(bytes.size()), flags, result.data(), &size) != FALSE, invalidToken);
			result.resize(size);
			while (result.ends_with('='))
				result.pop_back();
			std::ranges::replace(result, '+', '-');
			std::ranges::replace(result, '/', '_');
			return result;
		}

		std::string Decode(std::string value)
		{
			Require(!value.empty() && value.size() <= 65536 && value.size() % 4 != 1 &&
					value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == value.npos,
				invalidToken);
			std::ranges::replace(value, '-', '+');
			std::ranges::replace(value, '_', '/');
			while (value.size() % 4)
				value += '=';
			DWORD size = DWORD(value.size());
			std::string result(size, '\0');
			Require(CryptStringToBinaryA(value.data(), DWORD(value.size()), CRYPT_STRING_BASE64, reinterpret_cast<BYTE*>(result.data()), &size,
						nullptr, nullptr) != FALSE,
				invalidToken);
			result.resize(size);
			return result;
		}

		std::string Sha256(std::string_view value)
		{
			std::string digest(32, '\0');
			Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(value.data())),
						ULONG(value.size()), reinterpret_cast<PUCHAR>(digest.data()), ULONG(digest.size())) >= 0,
				invalidToken);
			return digest;
		}

		void VerifySignature(const Json& jwk, std::string_view message, std::string signature)
		{
			std::string exponent = Decode(jwk.at("e"));
			std::string modulus = Decode(jwk.at("n"));
			Require(modulus.size() >= 256 && modulus.size() <= 1024 && signature.size() == modulus.size(), invalidToken);
			BCRYPT_RSAKEY_BLOB header{BCRYPT_RSAPUBLIC_MAGIC, ULONG(modulus.size() * 8), ULONG(exponent.size()), ULONG(modulus.size()), 0, 0};
			std::string blob(reinterpret_cast<const char*>(&header), sizeof(header));
			blob += exponent;
			blob += modulus;
			BCRYPT_KEY_HANDLE key = nullptr;
			Require(BCryptImportKeyPair(BCRYPT_RSA_ALG_HANDLE, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key, reinterpret_cast<PUCHAR>(blob.data()),
						ULONG(blob.size()), 0) >= 0,
				invalidToken);
			std::unique_ptr<void, decltype(&BCryptDestroyKey)> owned(key, BCryptDestroyKey);
			std::string digest = Sha256(message);
			BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
			Require(BCryptVerifySignature(key, &padding, reinterpret_cast<PUCHAR>(digest.data()), ULONG(digest.size()),
						reinterpret_cast<PUCHAR>(signature.data()), ULONG(signature.size()), BCRYPT_PAD_PKCS1) >= 0,
				invalidToken);
		}

		Json VerifyIdentity(const std::string& token, const std::string& client, const std::string& nonce, const Json& keys)
		{
			size_t first = token.find('.');
			size_t last = token.rfind('.');
			Require(first != token.npos && first < last, invalidToken);
			const nlohmann::json header = Json::parse(Decode(token.substr(0, first)));
			Require(header.at("alg") == "RS256" && !header.contains("crit"), invalidToken);
			const nlohmann::json& list = keys.at("keys");
			nlohmann::json::const_iterator key = std::ranges::find_if(list, [&](const Json& item)
			{
				return item.at("kid") == header.at("kid") && item.at("kty") == "RSA" && item.value("use", "sig") == "sig" &&
					item.value("alg", "RS256") == "RS256";
			});
			Require(key != list.end(), invalidToken);
			VerifySignature(*key, std::string_view(token).substr(0, last), Decode(token.substr(last + 1)));
			nlohmann::json claims = Json::parse(Decode(token.substr(first + 1, last - first - 1)));
			const nlohmann::json& aud = claims.at("aud");
			const int64_t now = std::time(nullptr);
			Require(claims.at("iss") == issuer &&
					(aud == client ||
						(aud.is_array() && std::ranges::contains(aud, Json(client)) && (aud.size() == 1 || claims.at("azp") == client))) &&
					claims.value("azp", client) == client && claims.at("exp").get<int64_t>() > now &&
					claims.value("nbf", int64_t(0)) <= now + 60 && claims.at("nonce") == nonce && !claims.at("sub").get<std::string>().empty(),
				invalidToken);
			return claims;
		}

		std::string Form(const Fields& fields)
		{
			constexpr const char* hex = "0123456789ABCDEF";
			std::string result;
			for (const std::pair<const std::string, std::string>& keyEntry : fields)
			{
				const std::string& key = keyEntry.first;
				const std::string& value = keyEntry.second;
				if (!result.empty())
					result += '&';
				result += key + "=";
				for (unsigned char c : value)
				{
					if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
						c == '~')
						result += c;
					else
					{
						result += '%';
						result += hex[c >> 4];
						result += hex[c & 15];
					}
				}
			}
			return result;
		}

		std::string Unescape(std::string_view value)
		{
			std::string result;
			auto digit = [](char c)
			{
				if (c >= '0' && c <= '9')
					return c - '0';
				if (c >= 'a' && c <= 'f')
					return c - 'a' + 10;
				if (c >= 'A' && c <= 'F')
					return c - 'A' + 10;
				throw std::runtime_error("Invalid callback.");
			};
			for (size_t i = 0; i < value.size(); ++i)
			{
				if (value[i] == '%')
				{
					Require(i + 2 < value.size(), "Invalid callback.");
					result += char(digit(value[i + 1]) * 16 + digit(value[i + 2]));
					i += 2;
				}
				else
					result += value[i] == '+' ? ' ' : value[i];
			}
			return result;
		}

		Fields ParseCallback(std::string_view request, const std::string& state, unsigned short port)
		{
			constexpr std::string_view prefix = "GET /auth/callback?";
			if (!request.starts_with(prefix))
				return {};
			request.remove_prefix(prefix.size());
			size_t end = request.find(" HTTP/1.");
			if (end == request.npos || request.find("\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n") == request.npos)
				return {};
			std::string_view query = request.substr(0, end);
			Fields fields;
			while (!query.empty())
			{
				size_t split = query.find('&');
				std::string_view pair = query.substr(0, split);
				size_t equal = pair.find('=');
				if (equal == pair.npos || !fields.emplace(Unescape(pair.substr(0, equal)), Unescape(pair.substr(equal + 1))).second)
					return {};
				if (split == query.npos)
					break;
				query.remove_prefix(split + 1);
			}
			if (fields["state"] != state || (fields.contains("iss") && fields.at("iss") != issuer))
				return {};
			return fields;
		}

		struct Winsock
		{
			Winsock()
			{
				WSADATA data{};
				Require(WSAStartup(MAKEWORD(2, 2), &data) == 0, "Could not initialize the sign-in listener.");
			}
			~Winsock()
			{
				WSACleanup();
			}
		};
		struct Socket
		{
			SOCKET value;
			~Socket()
			{
				if (value != INVALID_SOCKET)
					closesocket(value);
			}
			bool Ready(Clock::time_point deadline, std::stop_token stop) const
			{
				while (Clock::now() < deadline)
				{
					CheckStop(stop);
					WSAPOLLFD fd{value, POLLRDNORM, 0};
					const int result = WSAPoll(&fd, 1, 100);
					if (result != 0)
						return result > 0 && (fd.revents & POLLRDNORM);
				}
				return false;
			}
		};

		Fields Authorize(Fields params, std::string& redirect, std::stop_token stop)
		{
			Winsock network;
			Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			int length = sizeof(address);
			sockaddr* local = reinterpret_cast<sockaddr*>(&address);
			BOOL exclusive = TRUE;
			Require(listener.value != INVALID_SOCKET &&
					setsockopt(listener.value, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) ==
						0 &&
					bind(listener.value, local, length) == 0 && getsockname(listener.value, local, &length) == 0 &&
					listen(listener.value, 8) == 0,
				"Cannot listen for ChatGPT on 127.0.0.1.");
			const unsigned short port = ntohs(address.sin_port);
			redirect = "http://127.0.0.1:" + std::to_string(port) + "/auth/callback";
			params["redirect_uri"] = redirect;
			const std::string url = std::string(issuer) + "/api/accounts/authorize?" + Form(params);
			const std::wstring wide(url.begin(), url.end());
			CheckStop(stop);
			Require(reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32,
				"Could not open your default browser for ChatGPT.");
			const std::chrono::steady_clock::time_point deadline = Clock::now() + 5min;
			while (listener.Ready(deadline, stop))
			{
				Socket peer{accept(listener.value, nullptr, nullptr)};
				if (peer.value == INVALID_SOCKET)
					continue;
				std::string request;
				std::chrono::steady_clock::time_point limit = (std::min)(deadline, Clock::now() + 2s);
				while (request.size() < 16384 && peer.Ready(limit, stop))
				{
					char buffer[2048];
					int bytes = recv(peer.value, buffer, sizeof(buffer), 0);
					if (bytes <= 0)
						break;
					request.append(buffer, bytes);
					if (request.contains("\r\n\r\n"))
						break;
				}
				Fields fields;
				try
				{
					if (request.contains("\r\n\r\n"))
						fields = ParseCallback(request, params.at("state"), port);
				}
				catch (const std::runtime_error&)
				{
					// Ignore unrelated or malformed browser requests.
				}
				const std::string reply = std::string(fields.empty() ? "HTTP/1.1 400 Bad Request" : "HTTP/1.1 200 OK") +
					"\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer"
					"\r\nConnection: close\r\n\r\nReturn to Lightsteam Engine to check your ChatGPT sign-in. You can close this tab.";
				send(peer.value, reply.data(), int(reply.size()), 0);
				shutdown(peer.value, SD_SEND);
				if (!fields.empty())
					return fields;
			}
			throw std::runtime_error("ChatGPT sign-in timed out. Try again.");
		}

		Json Tokens(const Fields& form, std::stop_token stop)
		{
			unsigned status = 0;
			try
			{
				return Json::parse(OpenAIForm(tokenPath, Form(form), stop, status));
			}
			catch (...)
			{
				CheckStop(stop);
				if (status == 400 || status == 401)
					throw std::runtime_error(signIn);
				throw std::runtime_error("Could not reach OpenAI to authorize ChatGPT. Try again later.");
			}
		}

		bool Allowed(const Json& account)
		{
			return (" " + account.value("scope", "") + " ").contains(" chatgpt.tokens.use.direct ");
		}

		void SetTokens(Json& account, const Json& response)
		{
			Require(_stricmp(response.at("token_type").get<std::string>().c_str(), "Bearer") == 0, invalidToken);
			const int64_t seconds = response.at("expires_in").get<int64_t>();
			Require(seconds > 0 && seconds < 31536000, invalidToken);
			account["expires"] = std::time(nullptr) + seconds;
			account["access"] = response.at("access_token").get<std::string>();
			if (response.contains("refresh_token"))
				account["refresh"] = response.at("refresh_token").get<std::string>();
			if (response.contains("scope"))
				account["scope"] = response.at("scope").get<std::string>();
			Require(account.at("access") != "" && account.value("refresh", "") != "", invalidToken);
		}

		void Connect(Login& login, std::string id, std::stop_token stop)
		{
			Json previous = Json::object();
			std::string host;
			{
				Lock lock(stop);
				nlohmann::json store = Load();
				if (!store.contains("host"))
				{
					store["host"] = "urn:uuid:" + Uuid();
					Save(store);
				}
				host = store.at("host");
				if (!id.empty())
					previous = store.at("accounts").at(id);
			}
			std::string state = Base64Url(Random());
			std::string nonce = Base64Url(Random());
			std::string verifier = Base64Url(Random());
			std::string client = previous.value("client", dynamicClient);
			Fields params{{"client_id", client}, {"ext_agent_host_id", host}, {"resource", resource},
				{"scope", "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct"}, {"state", state}, {"nonce", nonce},
				{"response_type", "code"}, {"code_challenge_method", "S256"}, {"code_challenge", Base64Url(Sha256(verifier))}};
			if (id.empty())
				params["agent_name_hint"] = "Lightsteam Engine";
			else if (previous.contains("identity"))
			{
				params["id_token_hint"] = previous.at("identity");
				if (!Allowed(previous))
					params["prompt"] = "consent";
			}
			std::string redirect;
			std::map<std::string, std::string> callback = Authorize(params, redirect, stop);
			Require(!callback.contains("error"), "ChatGPT sign-in was declined or interrupted.");
			if (id.empty())
				client = callback["client_id"];
			Require(!client.empty() && client != dynamicClient && !callback["code"].empty() &&
					(!callback.contains("client_id") || callback.at("client_id") == client),
				"Invalid ChatGPT registration. Try again.");
			nlohmann::json tokens = Tokens({{"client_id", client}, {"code", callback.at("code")}, {"code_verifier", verifier},
											   {"grant_type", "authorization_code"}, {"redirect_uri", redirect}, {"resource", resource}},
				stop);
			nlohmann::json keys = Json::parse(HttpDownload("auth.openai.com", "/.well-known/jwks.json", stop));
			std::string identity = tokens.at("id_token").get<std::string>();
			nlohmann::json claims = VerifyIdentity(identity, client, nonce, keys);
			if (!id.empty())
				Require(previous.at("subject") == claims.at("sub"), "Sign in with the original ChatGPT account.");
			Json account{
				{"client", client}, {"subject", claims.at("sub")}, {"email", claims.value("email", "ChatGPT")}, {"identity", identity}};
			SetTokens(account, tokens);

			Lock lock(stop);
			nlohmann::json store = Load();
			nlohmann::json& accounts = store.at("accounts");
			Require(store.at("host") == host, storageError);
			if (id.empty())
			{
				for (const nlohmann::json& entry : accounts)
					Require(entry.at("client") != client, "Choose this existing ChatGPT account and sign in again.");
				id = Uuid();
			}
			else
				Require(accounts.at(id) == previous, "This account changed in another editor. Try again.");
			login.welcome = Allowed(account) && !store.value("welcomed", false);
			if (login.welcome)
				store["welcomed"] = true;
			accounts[id] = std::move(account);
			CheckStop(stop);
			Save(store);
			login.account = id;
			if (!Allowed(accounts.at(id)))
				login.message = noPlan;
		}

		void Disconnect(Login& login, const std::string& id, std::stop_token stop)
		{
			Lock lock(stop);
			nlohmann::json store = Load();
			nlohmann::json& account = store.at("accounts").at(id);
			bool revoked = !account.contains("refresh");
			for (int attempt = 0; !revoked && attempt < 2; ++attempt)
			{
				unsigned status = 0;
				try
				{
					OpenAIForm("/api/accounts/oauth/revoke",
						Form({{"token", account.at("refresh")}, {"token_type_hint", "refresh_token"}, {"client_id", account.at("client")}}),
						stop, status);
					revoked = status == 200;
				}
				catch (...)
				{
					if (stop.stop_requested() || (status && status < 500))
						break;
					if (!attempt)
						std::this_thread::sleep_for(500ms);
				}
			}
			for (const char* field : {"access", "refresh", "identity", "scope", "expires"})
				account.erase(field);
			Save(store);
			login.account = id;
			if (!revoked)
				login.message = "Signed out locally. Revocation was not confirmed. Disconnect Lightsteam in ChatGPT settings.";
		}
	}

	std::vector<Account> Accounts()
	{
		std::vector<Account> result;
		const nlohmann::json store = Load();
		for (const NlohmannUtilities::Item<const nlohmann::json>& idEntry : store.at("accounts").items())
		{
			const std::string& id = idEntry.key();
			const nlohmann::json& entry = idEntry.value();
			std::string label = entry.at("email").get<std::string>() + " (" + id.substr(0, 8) + ")";
			result.push_back({id, label, entry.contains("refresh"), Allowed(entry)});
		}
		return result;
	}

	std::string AccessToken(const std::string& id, std::stop_token stop)
	try
	{
		Lock lock(stop);
		nlohmann::json store = Load();
		nlohmann::json& account = store.at("accounts").at(id);
		Require(account.contains("refresh"), signIn);
		Require(Allowed(account), noPlan);
		if (account.at("expires").get<int64_t>() <= std::time(nullptr) + 120)
		{
			// Finish the exchange and store any rotated token even if the request was cancelled.
			nlohmann::json response = Tokens({{"grant_type", "refresh_token"}, {"client_id", account.at("client")},
												 {"refresh_token", account.at("refresh")}, {"resource", resource}},
				{});
			SetTokens(account, response);
			Save(store);
			Require(Allowed(account), noPlan);
		}
		return account.at("access").get<std::string>();
	}
	catch (const Json::exception&)
	{
		throw std::runtime_error(signIn);
	}

	Login::Login(std::string id, bool signOut)
		: worker(BackgroundJobManager::Instance().Start(signOut ? "Signing out of ChatGPT" : "Signing in to ChatGPT",
			  [this, id, signOut](std::stop_token stop)
	{
		try
		{
			if (signOut)
				Disconnect(*this, id, stop);
			else
				Connect(*this, id, stop);
		}
		catch (const std::runtime_error& error)
		{
			message = error.what();
		}
		catch (...)
		{
			message = "Could not validate the ChatGPT account. Try signing in again.";
		}
		if (!message.empty() && !stop.stop_requested())
			BackgroundJobManager::ReportFailure();
	}))
	{
	}
}

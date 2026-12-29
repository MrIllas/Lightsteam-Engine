#pragma once
#include <chrono>
#include <filesystem>
#include <thread>
#include <csignal>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <crt_externs.h>

namespace Mac
{
	// Each assistant run gets its own process group. Cancel descendants too.
	class Child
	{
		pid_t pid = -1;
		mutable int status = 0;
		mutable bool done = false;
	public:
		Child() = default;
		Child(const Child&) = delete;
		Child& operator=(const Child&) = delete;
		~Child() { Stop(); }

		void Start(const std::filesystem::path& cwd, char* const argv[], char* const env[])
		{
			posix_spawn_file_actions_t files;
			posix_spawnattr_t attrs;
			if (auto e = posix_spawn_file_actions_init(&files)) throw std::system_error(e, std::generic_category());
			if (auto e = posix_spawnattr_init(&attrs))
			{
				posix_spawn_file_actions_destroy(&files);
				throw std::system_error(e, std::generic_category());
			}
			int error = posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_CLOEXEC_DEFAULT);
			if (!error) error = posix_spawnattr_setpgroup(&attrs, 0);
			if (!error) error = posix_spawn_file_actions_addchdir_np(&files, cwd.c_str());
			pid_t next = -1;
			if (!error) error = posix_spawn(&next, argv[0], &files, &attrs, argv, env);
			posix_spawn_file_actions_destroy(&files);
			posix_spawnattr_destroy(&attrs);
			if (error) throw std::system_error(error, std::generic_category(), "Launch editor process");
			pid = next;
		}

		bool Wait(std::chrono::milliseconds timeout) const
		{
			auto until = std::chrono::steady_clock::now() + timeout;
			while (!done)
			{
				auto result = waitpid(pid, &status, WNOHANG);
				if (result == pid) { done = true; break; }
				if (result < 0 && errno != EINTR) throw std::system_error(errno, std::generic_category());
				if (std::chrono::steady_clock::now() >= until) return false;
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			return true;
		}
		int ExitCode() const { return WIFEXITED(status) ? WEXITSTATUS(status) : -1; }
		void Stop()
		{
			if (pid <= 0) return;
			if (!done)
			{
				kill(-pid, SIGKILL);
				while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
			}
			pid = -1;
		}
	};
}

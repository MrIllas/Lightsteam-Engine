#ifdef __APPLE__
#include "Platform/macOS/Desktop.h"
#endif
#define NOMINMAX
#include "AssetVault.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <array>

namespace AssetVault
{
#ifdef _WIN32
	// Windows writes into this buffer until the overlapped read completes or is cancelled.
	struct Catalog::Watcher
	{
		HANDLE directory = INVALID_HANDLE_VALUE;
		OVERLAPPED read{};
		alignas(DWORD) std::array<unsigned char, 64 * 1024> buffer;
		bool outstanding = false;

		explicit Watcher(const fs::path& root)
		{
			directory = CreateFileW(root.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
			if (directory == INVALID_HANDLE_VALUE) return;
			read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			if (read.hEvent) Arm();
		}

		~Watcher()
		{
			if (outstanding)
			{
				CancelIoEx(directory, &read);
				DWORD bytes = 0;
				GetOverlappedResult(directory, &read, &bytes, TRUE);
			}
			if (read.hEvent) CloseHandle(read.hEvent);
			if (directory != INVALID_HANDLE_VALUE) CloseHandle(directory);
		}

		void Arm()
		{
			constexpr DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
				FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;
			ResetEvent(read.hEvent);
			outstanding = ReadDirectoryChangesW(directory, buffer.data(), DWORD(buffer.size()), TRUE,
				filter, nullptr, &read, nullptr) != FALSE;
		}

		void Collect(Catalog& catalog)
		{
			if (WaitForSingleObject(read.hEvent, 0) != WAIT_OBJECT_0) return;
			DWORD bytes = 0;
			outstanding = false;
			if (!GetOverlappedResult(directory, &read, &bytes, FALSE))
			{
				catalog.Refresh();
				return;
			}
			// A zero-length result means Windows lost events. Recover from the filesystem.
			if (!bytes) catalog.Refresh();
			DWORD offset = 0;
			while (offset < bytes)
			{
				auto& event = *reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
				const std::wstring_view name(event.FileName, event.FileNameLength / sizeof(wchar_t));
				auto path = Ember::Utf8(fs::path(name));
				auto lower = Ember::LowerCase(path);
				if (lower == ".lightsteam/catalog.json") catalog.metadataChanged = true;
				else if (!Under(lower, ".lightsteam") &&
					(event.Action != FILE_ACTION_MODIFIED || !catalog.Data().folders.contains(path)))
				{
					catalog.queued.insert(std::move(path));
				}
				if (!event.NextEntryOffset) break;
				offset += event.NextEntryOffset;
			}
			Arm();
		}
	};

#else
	struct Catalog::Watcher : Mac::Watch { using Watch::Watch; };

#endif
	Catalog::Catalog() = default;
	Catalog::~Catalog() = default;

	void Catalog::Watch()
	{
#ifdef _WIN32
		if (watch)
		{
			watch->Collect(*this);
			if (watch->outstanding) return;
		}
		if (GetTickCount64() < nextCheck) return;
		// Unsupported volumes get a periodic refresh. Retry in case the root was replaced.
		watch = std::make_unique<Watcher>(root);
		if (!watch->outstanding)
		{
			watch.reset();
			nextCheck = GetTickCount64() + 10000;
		}
#else
		if (!watch) watch = std::make_unique<Watcher>(root);
		else if (!watch->Changed(true)) return;
		metadataChanged = true;
#endif
		Refresh();
	}
}

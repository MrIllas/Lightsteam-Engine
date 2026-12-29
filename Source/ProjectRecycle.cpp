#ifdef __APPLE__
#include "Platform/macOS/Desktop.h"
#endif
#include "ProjectRecycle.h"
#include "ProjectCatalog.h"
#include "GameConfig.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <wrl/implements.h>
#endif
#include <memory>
#include <stdexcept>

namespace fs = std::filesystem;

namespace
{
#ifdef _WIN32
	using namespace Microsoft::WRL;

	void Check(HRESULT result)
	{
		if (FAILED(result))
		{
			throw std::system_error(result, std::system_category(), "Cannot move this item to the Recycle Bin");
		}
	}

	struct ComApartment
	{
		ComApartment() { Check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
		~ComApartment() { CoUninitialize(); }
	};

	fs::path KnownFolder(REFKNOWNFOLDERID id)
	{
		PWSTR path = nullptr;
		const auto result = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path);
		std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> memory(path, CoTaskMemFree);
		Check(result);
		return fs::path(path);
	}

#endif
	bool Contains(const fs::path& parent, const fs::path& child)
	{
		auto current = child.begin();
		for (const auto& part : parent)
		{
			if (current == child.end() || _wcsicmp(part.c_str(), current->c_str()) != 0)
			{
				return false;
			}
			++current;
		}
		return true;
	}

	void RejectLink(const fs::path& path)
	{
		const auto attributes = GetFileAttributesW(path.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
		{
			throw std::runtime_error("Cannot recycle a project with linked or inaccessible paths.");
		}
	}

	fs::path CheckedProject(const fs::path& directory)
	{
#ifdef _WIN32
		if (!directory.is_absolute() || !directory.has_relative_path() || directory.root_name().native().size() != 2 ||
			directory != directory.lexically_normal() || GetDriveTypeW(directory.root_path().c_str()) != DRIVE_FIXED)
#else
		if (!directory.is_absolute() || !directory.has_relative_path() || directory != directory.lexically_normal() ||
			!Mac::Local(directory))
#endif
		{
			throw std::runtime_error("Only local project folders on a fixed drive can be recycled.");
		}

		for (auto path = directory; path.has_relative_path(); path = path.parent_path())
		{
			RejectLink(path);
		}

		if (!fs::is_directory(directory) || !fs::is_directory(directory / "Assets") ||
			!fs::is_directory(directory / "Project"))
		{
			throw std::runtime_error("The project folder is incomplete. Remove it from the list instead.");
		}

		RejectLink(directory / Projects::manifestFile);
		const auto root = Projects::ImportProject(directory);
		if (root != directory || Projects::InAssetVault(root) || Contains(root, Projects::VaultDirectory()) ||
			Contains(root, GameFiles::Binaries()) || Contains(root, Projects::VaultDirectory().parent_path() / "Projects") ||
#ifdef _WIN32
			_wcsicmp(root.parent_path().c_str(), KnownFolder(FOLDERID_UserProfiles).c_str()) == 0 ||
			(GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_SYSTEM))
		{
			throw std::runtime_error("This folder is protected.");
		}

		for (auto id : {FOLDERID_Windows, FOLDERID_ProgramFiles, FOLDERID_ProgramFilesX86, FOLDERID_ProgramData})
		{
			const auto system = KnownFolder(id);
			if (Contains(root, system) || Contains(system, root))
			{
				throw std::runtime_error("Cannot recycle a Windows system folder.");
			}
		}

		for (auto id : {FOLDERID_Profile, FOLDERID_Public, FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads,
				 FOLDERID_Music, FOLDERID_Pictures, FOLDERID_Videos, FOLDERID_LocalAppData, FOLDERID_RoamingAppData})
		{
			if (Contains(root, KnownFolder(id)))
			{
				throw std::runtime_error("Cannot recycle a Windows user folder.");
			}
		}

#else
			!Contains(Mac::Home(), root) || Contains(Mac::Home() / "Library", root))
			throw std::runtime_error("This folder is protected.");
		for (auto special : {"Desktop", "Documents", "Downloads", "Music", "Pictures", "Movies", "Public", "Library"})
			if (Contains(root, Mac::Home() / special)) throw std::runtime_error("Cannot recycle a user folder.");

#endif
		const fs::path manifest = Projects::manifestFile;
		for (const auto& entry : fs::recursive_directory_iterator(root))
		{
			const auto& path = entry.path();
			RejectLink(path);
			if (path.parent_path() != root && _wcsicmp(path.filename().c_str(), manifest.c_str()) == 0)
			{
				throw std::runtime_error("This folder contains another Lightsteam project.");
			}
		}
		return root;
	}

#ifdef _WIN32
	struct RecycleOnly final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IFileOperationProgressSink>
	{
		bool recycled = false;

		HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override
		{
			return (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) ? S_OK : E_ABORT;
		}

		HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT result, IShellItem* item) override
		{
			recycled = SUCCEEDED(result) && item != nullptr;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
		HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
		HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
		HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
	};
}

static void MoveToRecycleBin(const fs::path& root)
{
	auto guard = Make<RecycleOnly>();
	if (!guard)
	{
		throw std::bad_alloc();
	}

	ComPtr<IShellItem> item;
	Check(SHCreateItemFromParsingName(root.c_str(), nullptr, IID_PPV_ARGS(&item)));

	ComPtr<IFileOperation> operation;
	Check(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&operation)));
	Check(operation->SetOperationFlags(FOF_NO_UI | FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE));
	Check(operation->DeleteItem(item.Get(), guard.Get()));
	Check(operation->PerformOperations());

	BOOL aborted = FALSE;
	Check(operation->GetAnyOperationsAborted(&aborted));
	if (aborted || !guard.Get()->recycled || fs::exists(root))
	{
		throw std::runtime_error("Windows could not confirm moving this item to the Recycle Bin.");
	}
}

#else
}
static void MoveToRecycleBin(const fs::path& root) { Mac::Trash(root); }

#endif
void Projects::Recycle(const fs::path& directory)
{
#ifdef _WIN32
	ComApartment apartment;
#endif
	MoveToRecycleBin(CheckedProject(directory));
}

void Projects::RecycleVaultEntry(const fs::path& path)
{
#ifdef _WIN32
	ComApartment apartment;
#endif
	RejectLink(path);
	auto root = fs::canonical(path);
#ifdef _WIN32
	if (!InAssetVault(root) || fs::equivalent(root, VaultDirectory()) || GetDriveTypeW(root.root_path().c_str()) != DRIVE_FIXED)
#else
	if (!InAssetVault(root) || fs::equivalent(root, VaultDirectory()) || !Mac::Local(root))
#endif
		throw std::runtime_error("Only local entries inside Vault can be recycled.");
	if (fs::is_directory(root))
	{
		for (const auto& entry : fs::recursive_directory_iterator(root)) RejectLink(entry.path());
	}
	MoveToRecycleBin(root);
}

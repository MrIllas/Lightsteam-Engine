#include "ProjectRecycle.h"
#include "ProjectCatalog.h"
#include "GameConfig.h"

#include <windows.h>
#include <shlobj.h>
#include <wrl/implements.h>
#include <memory>
#include <stdexcept>

namespace fs = std::filesystem;

namespace
{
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
		ComApartment()
		{
			Check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
		}
		~ComApartment()
		{
			CoUninitialize();
		}
	};

	fs::path KnownFolder(REFKNOWNFOLDERID id)
	{
		PWSTR path = nullptr;
		const long result = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path);
		std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> memory(path, CoTaskMemFree);
		Check(result);
		return fs::path(path);
	}

	bool Contains(const fs::path& parent, const fs::path& child)
	{
		std::filesystem::path::iterator current = child.begin();
		for (const std::filesystem::path& part : parent)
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
		const unsigned long attributes = GetFileAttributesW(path.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
		{
			throw std::runtime_error("Cannot recycle a project with linked or inaccessible paths.");
		}
	}

	fs::path CheckedProject(const fs::path& directory)
	{
		if (!directory.is_absolute() || !directory.has_relative_path() || directory.root_name().native().size() != 2 ||
			directory != directory.lexically_normal() || GetDriveTypeW(directory.root_path().c_str()) != DRIVE_FIXED)
		{
			throw std::runtime_error("Only local project folders on a fixed drive can be recycled.");
		}

		for (std::filesystem::path path = directory; path.has_relative_path(); path = path.parent_path())
		{
			RejectLink(path);
		}

		if (!fs::is_directory(directory) || !fs::is_directory(directory / "Assets") || !fs::is_directory(directory / "Project"))
		{
			throw std::runtime_error("The project folder is incomplete. Remove it from the list instead.");
		}

		RejectLink(directory / Projects::manifestFile);
		const std::filesystem::path root = Projects::ImportProject(directory);
		if (root != directory || Projects::InAssetVault(root) || Contains(root, Projects::VaultDirectory()) ||
			Contains(root, GameFiles::Binaries()) || Contains(root, Projects::VaultDirectory().parent_path() / "Projects") ||
			_wcsicmp(root.parent_path().c_str(), KnownFolder(FOLDERID_UserProfiles).c_str()) == 0 ||
			(GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_SYSTEM))
		{
			throw std::runtime_error("This folder is protected.");
		}

		for (_GUID id : {FOLDERID_Windows, FOLDERID_ProgramFiles, FOLDERID_ProgramFilesX86, FOLDERID_ProgramData})
		{
			const std::filesystem::path system = KnownFolder(id);
			if (Contains(root, system) || Contains(system, root))
			{
				throw std::runtime_error("Cannot recycle a Windows system folder.");
			}
		}

		for (_GUID id : {FOLDERID_Profile, FOLDERID_Public, FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads, FOLDERID_Music,
				 FOLDERID_Pictures, FOLDERID_Videos, FOLDERID_LocalAppData, FOLDERID_RoamingAppData})
		{
			if (Contains(root, KnownFolder(id)))
			{
				throw std::runtime_error("Cannot recycle a Windows user folder.");
			}
		}

		const fs::path manifest = Projects::manifestFile;
		for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(root))
		{
			const std::filesystem::path& path = entry.path();
			RejectLink(path);
			if (path.parent_path() != root && _wcsicmp(path.filename().c_str(), manifest.c_str()) == 0)
			{
				throw std::runtime_error("This folder contains another Lightsteam project.");
			}
		}
		return root;
	}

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

		HRESULT STDMETHODCALLTYPE StartOperations() override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE ResetTimer() override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE PauseTimer() override
		{
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE ResumeTimer() override
		{
			return S_OK;
		}
	};
}

static void MoveToRecycleBin(const fs::path& root)
{
	Microsoft::WRL::ComPtr<RecycleOnly> guard = Make<RecycleOnly>();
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

void Projects::Recycle(const fs::path& directory)
{
	ComApartment apartment;
	MoveToRecycleBin(CheckedProject(directory));
}

void Projects::RecycleVaultEntry(const fs::path& path)
{
	ComApartment apartment;
	RejectLink(path);
	std::filesystem::path root = fs::canonical(path);
	if (!InAssetVault(root) || fs::equivalent(root, VaultDirectory()) || GetDriveTypeW(root.root_path().c_str()) != DRIVE_FIXED)
		throw std::runtime_error("Only local entries inside Vault can be recycled.");
	if (fs::is_directory(root))
	{
		for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(root))
			RejectLink(entry.path());
	}
	MoveToRecycleBin(root);
}

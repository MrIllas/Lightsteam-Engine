#pragma once
#include "Window.h"
#include "AssetGrid.h"
#include "LibraryFiles.h"
#include <functional>
#include <set>
#include <vector>

class Application;
class LibraryThumbnails;
class ResourceMesh;
namespace pugi
{
	class xml_node;
}

struct FileSystemProperties;
struct ResourceProperties;
class Resource;
class ProjectFolder;
struct ProjectItem;

class WindowLibrary : public Window
{
	friend class ProjectHistory;
	friend class WindowInspector;
	friend void HistoryTest(Application&);
	friend void InspectorTest(Application&, int);
	friend void HistoryKeyboardTest(Application&, int);
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
#pragma region Window lifecycle

	explicit WindowLibrary(LibraryThumbnails& thumbnails, bool enabled = false);

	void Start() override;
	void Update() override;
	void DrawOptions() override;
	std::function<void(const std::string&)> importVault;
	std::function<void(const std::string&, const std::string&)> showLicense;
	void LoadZoom(const pugi::xml_node& settings);
	void SaveZoom(pugi::xml_node settings) const;

#pragma endregion

private:
#pragma region File types and capabilities

	enum class FileType
	{
		Background,
		Folder,
		Script,
		Markdown,
		Style,
		Theme,
		Animation,
		Atlas,
		AudioClip,
		Playlist,
		PlainText,
		Json,
		Skybox,
		RenderProfile,
		RenderTexture,
		Material,
		Shader,
		ShaderInclude,
		Model,
		Mesh,
		Texture,
		Scene,
		Prefab,
		Unknown
	};

	struct FileOptions
	{
		const char* icon = "Library.Default";
		bool canOpen = false;
		bool canCreate = false;
		bool canRename = false;
		bool canDelete = false;
		bool canExpand = false;
		bool canDrag = false;
	};

	static FileType GetFileType(const ProjectItem& item);
	static FileOptions OptionsFor(FileType type);

	struct Entry
	{
		FileType type;
		ProjectFolder& folder; // The selected folder, or the containing folder for a file.
		ProjectItem* item = nullptr;
		ResourceMesh* mesh = nullptr; // Expanded submesh, owned by its model.
		FileOptions options = OptionsFor(type);

		const std::string& Path() const;
	};

#pragma endregion

#pragma region Drawing

	void DrawTreeView(float width);
	void DrawFolderNode(ProjectFolder& folder);
	void DrawBoxGrid();
	void DrawToolbar();
	void DrawAssetGrid();
	std::vector<Entry> VisibleEntries() const;
	void DrawTile(int index, ImVec2 size, float previewSize);
	void DrawPreview(const Entry& entry, ImVec2 position, float previewSize);
	void Select(const std::vector<Entry>& entries, int index);
	void SelectionChanged();
	void ClearSelection();
	void BeginBoxSelect(ImVec2 origin);
	void UpdateBoxSelect(ImVec2 origin, ImVec2 tile, ImVec2 spacing, int columns);
	void ScrollAtEdges();
	void DragSource(const Entry& entry);
	std::string DropProblem(const ProjectFolder& folder) const;
	void DropTarget(ProjectFolder& folder);

#pragma endregion

#pragma region File operations

	void NavigateTo(ProjectFolder& folder);
	void SynchronizeScripts();
	void BeginRename(const Entry& entry);
	void RenameDialog();
	std::string ApplyMoves(const std::vector<LibraryFiles::Move>& moves, bool background = false);
	void OpenEntry(const Entry& entry);
	Resource* FindResource(const ProjectItem& item) const;
	void DeleteResource(ProjectItem* item, ProjectFolder* folder = nullptr);
	bool CanUseShortcuts() const;
	void Shortcuts(bool tree);
	void StoreClipboard(const std::vector<std::string>& paths, bool cut);
	void Paste(ProjectFolder& folder);
	bool IsCut(const std::string& path) const;

#pragma endregion

#pragma region Right-click menu

	void RightClickMenu(const Entry& entry, bool tree = false);
	void DrawPathActions(const Entry& entry);

#pragma endregion

#pragma region File creation

	struct NewFileData
	{
		FileType type = FileType::Unknown;
		ProjectFolder* folder = nullptr;
		std::string name;
		bool openPopup = false;
		int shaderTemplate = 0;
	};

	void DrawNewMenu(ProjectFolder& folder);
	void PopUpFileName();

#pragma endregion

	LibraryThumbnails& thumbnails;
	AssetGrid view;
	std::string search;
	// Rebuild the sorted view only when the folder, filter or expansion changes.
	std::vector<Entry> grid;
	bool gridDirty = true;
	size_t folderSize = 0;
	uint64_t scriptVersion = 0;
	std::vector<std::string> scannedScripts;
	std::set<std::string> selected;
	uint64_t inspectionRevision = 0;
	std::string inspectedMesh;
	std::string anchor;
	bool scrollToTop = false;
	bool revealCurrent = false;

	// Positions are relative to the first tile, so the rectangle follows scrolling.
	struct BoxSelect
	{
		bool pressed = false;
		bool active = false;
		ImVec2 start;
		std::set<std::string> previous;
		std::string previousAnchor;
	} box;

	// Freeze the selection at drag start. Targets may be drawn before the source.
	std::vector<LibraryFiles::Move> dragged;
	std::string dragPath;
	// Targets may be drawn after the source, so the drag label shows the previous frame's target.
	std::string dropHint, nextDropHint;
	ProjectFolder* dropFolder = nullptr;
	std::string moveError;

	struct Clipboard
	{
		std::vector<std::string> paths;
		bool cut = false;
	} clipboard;

	struct RenameState
	{
		ProjectFolder* parent = nullptr;
		std::string path, name, suffix, error;
		bool open = false;
	} rename;

	bool inspection = false;
	FileSystemProperties* fsInstance = nullptr;
	ResourceProperties* resInstance = nullptr;
	ProjectFolder* currentFolder = nullptr;

	// Apply changes after both views finish iterating the current folder.
	ProjectFolder* nextFolder = nullptr;
	ProjectFolder* pasteFolder = nullptr;
	std::vector<std::string> pendingDuplicate;
	std::vector<std::string> pendingDelete;

	NewFileData newFileData;
};

#pragma once
#include "Window.h"
#include "AssetGrid.h"
#include "GridSelection.h"
#include "EditorDrawer.h"
#include "LibraryFiles.h"
#include <functional>
#include <set>
#include <vector>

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
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
#pragma region Window lifecycle

	explicit WindowLibrary(LibraryThumbnails& thumbnails, bool enabled = false);

	void Start() override;
	// Advance the slide before drawing the view above it, so both share one edge.
	void SlideDrawer();
	void DrawDrawer();
	// Escape closes the Library when it has nothing else to cancel.
	void StepBack();
	void ResetSlide();
	float VisibleHeight() const;
	void Update() override;
	void DrawOptions() override;
	void SearchAllAssets();
	bool RevealFile(const std::string& path, bool inspect = false);
	std::function<void()> revealLibrary;
	std::function<void(const std::string&)> importVault;
	std::function<void(const std::string&, const std::string&)> showLicense;
	std::function<void(const std::string&)> findUsages;
	std::string UsageTarget() const;
	void LoadZoom(const pugi::xml_node& settings);
	void SaveZoom(pugi::xml_node settings) const;
	// Width taken by Ember Chat on the right.
	float rightInset = 0;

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
		PostProcessingProfile,
		Lighting,
		RenderTexture,
		Material,
		Shader,
		ShaderInclude,
		Model,
		Mesh,
		Clip,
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
		std::string part; // Name of an expanded mesh or clip.
		FileOptions options = OptionsFor(type);

		// Expanded meshes and clips are not files of their own.
		bool IsPart() const { return !part.empty(); }
		const std::string& Path() const;
	};

#pragma endregion

#pragma region Drawing

	void DrawHeader();
	float DrawerHeight(float viewportHeight) const;
	void HandleDrawerInput(const ImGuiViewport& viewport);
	void DrawTreeView(float width);
	void DrawFolderNode(ProjectFolder& folder);
	void DrawBoxGrid();
	void DrawToolbar();
	void ResetResults();
	void RestoreSearch();
	void DrawAssetGrid();
	std::vector<Entry> VisibleEntries() const;
	void AddParts(const Entry& model, std::vector<Entry>& entries) const;
	void DrawTile(int index, ImVec2 size, float previewSize);
	void DrawPreview(const Entry& entry, ImVec2 position, float previewSize, bool hovered);
	bool DrawModel(const Entry& entry, ImVec2 position, float previewSize, bool hovered);
	void SelectionChanged();
	void ClearSelection(bool inspect = true);
	GridSelection::Tiles Tiles() const;
	void Select(int index);
	void DragSource(const Entry& entry);
	std::string DropProblem(const ProjectFolder& folder) const;
	void DropTarget(ProjectFolder& folder);

#pragma endregion

#pragma region File operations

	void NavigateTo(ProjectFolder& folder, bool inspect = true);
	void FocusLibrary();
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
		std::string packageSource;
	};

	void DrawNewMenu(ProjectFolder& folder);
	void PopUpFileName();

#pragma endregion

	LibraryThumbnails& thumbnails;
	EditorDrawer drawer;
	float drawerHeight = .35f; // Share of the editor.
	ImGuiID placementSource = 0;
	AssetGrid view;
	AssetGrid resultsView;
	std::string search;
	bool allAssets = false;
	bool focusSearch = false;
	int typeFilter = 0;
	uint64_t resourceVersion = 0;
	std::string pendingReveal, revealTile;
	float gridScroll = 0, restoreScroll = -1;
	struct SearchLocation
	{
		std::string folder, query, anchor, mesh;
		int type = 0;
		float scroll = 0;
		std::set<std::string> selected;
	} previousSearch;
	// Rebuild the sorted view only when the folder, filter or expansion changes.
	std::vector<Entry> grid;
	bool gridDirty = true;
	size_t folderSize = 0;
	uint64_t clipVersion = 0;
	uint64_t scriptVersion = 0;
	std::vector<std::string> scannedScripts;
	std::set<std::string> selected;
	uint64_t inspectionRevision = 0;
	std::string inspectedMesh;
	std::string anchor;
	bool scrollToTop = false;
	bool revealCurrent = false;

	GridSelection box{selected, anchor};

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

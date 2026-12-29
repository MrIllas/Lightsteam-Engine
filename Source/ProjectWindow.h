#pragma once

#include "ProjectCatalog.h"
#include "RenderProfile.h"
#include "Graphics.h"

#include <future>
#include <memory>
#include <string_view>
#include <unordered_map>

struct SDL_Window;
struct ImFont;
namespace pugi
{
	class xml_node;
}

class ProjectWindow
{
public:
	ProjectWindow(SDL_Window* window, const pugi::xml_node& sorting);
	~ProjectWindow();
	void DropFile(const char* path);

	void Draw();
	const std::string& OpenedName() const { return opened; }
	void SaveSorting(pugi::xml_node settings) const;

private:
	enum class SortColumn
	{
		Name,
		Version,
		Date
	};

	enum class Action
	{
		None,
		Create,
		Rename,
		Duplicate,
		Delete,
		RemoveMissing,
		OpenMismatch
	};

	void Browse(bool importing);
	void HandleBrowser();
	void Refresh(std::filesystem::path selection = {});
	void SortProjects();
	void SelectProject(const std::filesystem::path& directory);
	void RequestEdit(int index);
	void Edit(const std::filesystem::path& directory);
	void DrawProjects();
	void DrawVault();
	void DrawHeader();
	void DrawRow(int index);
	void Actions();
	void Show(Action action);
	const char* DialogTitle() const;
	void DrawDialog();
	void ProjectFields();
	void Confirm();

	struct VaultView;
	std::unique_ptr<VaultView> vault;
	std::unordered_map<std::string_view, Graphics::Handle> icons;
	SDL_Window* window;
	Graphics::Handle projectLogo = 0;
	Graphics::Handle wordmark = 0;
	Graphics::Handle warningIcon = 0;
	ImFont* bold = nullptr;
	std::vector<Projects::Entry> entries;
	std::vector<int> order;
	bool scrollToSelection = false;
	bool focused = true;
	int selected = -1;
	std::future<std::string> browser;
	std::string opened;
	std::string error;
	SortColumn sortColumn = SortColumn::Date;
	bool sortAscending = false;

	Action pending = Action::None;
	std::string name;
	std::string path;
	std::filesystem::path parentFolder;
	bool automaticPath = false;
	bool recycleFolder = false;
	bool includeVault = true;
	GraphicsPipeline pipeline = GraphicsPipeline::Rasterized;
	bool renderingShowcase = false;
};

#pragma once
#include "AssetVault.h"
#include "VaultExtraction.h"
#include "VaultViewport.h"
#include "AudioTypes.h"
#include "PanelEditor.h"
#include "AssetGrid.h"
#include "GridSelection.h"
#include "TileHover.h"
#include "EmberMedia.h"
#include "ModuleAI.h"
#include "FontPreview.h"
#include "EmberTranscript.h"
#include <future>
#include <optional>

namespace pugi
{
	class xml_node;
}

class ModuleAudio;

namespace AssetVault
{
	class Playback;
	class VaultModelGPU;
}

// Browses the collection of assets that all projects share. The editor shows it with panels.
// The Project Manager draws the same tools on a single page.
class WindowVault final : public PanelEditor
{
	friend struct EmberEditor;
	using Paths = AssetVault::Paths;
	using Asset = AssetVault::Asset;
	using Json = Ember::Json;
	using Path = std::filesystem::path;

public:
	WindowVault(ModuleAI& module, ModuleAudio& audio, Ember::Vault* bridge = nullptr);
	~WindowVault() override;
	static void LoadIcons(const std::function<void(const char*, std::initializer_list<std::string_view>)>& load);
	// Draws the page of the Project Manager.
	void DrawContents();
	std::function<void()> revealVault;
	void ProjectLicense(const std::string& path, const std::string& id);
	void Hide();
	void EndFrame();
	void Start() override;
	bool HasOptions() const override { return true; }
	void DrawOptions() override;
	void LoadSettings(const pugi::xml_node& settings) override;
	void SaveSettings(pugi::xml_node settings) const override;
	void Poll();
	void Shutdown();
	bool Drop(const char* path, float x, float y);
	bool Importing() const { return !transfer.files.empty() && !transfer.toVault; }
	void ImportInto(const std::string& folder);
	Json Execute(const Ember::Step& step);
	void Inspect(Ember::Request& request, const Ember::Profile& profile, const std::string& file, const std::string& version);
	Path directory;
	class ScenePreviews* scenePreviews = nullptr;

private:
	struct FooterLayout
	{
		AssetVault::IndexProgress indexing;
		std::string indexingLabel;
		const char* tagLabel = nullptr;
		float indexingWidth = 0;
		float taggingWidth = 0;
		float progressWidth = 0;
		float width = 0;
		int rows = 1;
	};

	// The editor, in VaultPanels.cpp.
	void BuildLayout(ImGuiID root) override;
	void BeginFrame() override;
	void DrawTools() override;
	void DrawAssets();
	void DrawPreview();
	void DrawDetails();
	void DrawImportButton();

	void TrackPage(const ImGuiWindow& window);
	void UpdateResults();
	bool DrawUnavailable() const;
	void DrawMessages();
	void ReleasePreviews();
	void ClearSelectionPreview();
	void AddPopup();
	void SuggestTags();
	void OpenFolder() const;
	float SearchToolsWidth() const;
	void SearchBar();
	FooterLayout MeasureFooter(float width) const;
	void Footer(const FooterLayout& layout);
	void DrawProgress(const FooterLayout& layout);
	void Categories();
	void CategoryDropdown();
	void Browser();
	void ShowDiscoveries();
	const Asset& DisplayAsset(const std::string& path) const;
	bool SelectionReady() const;
	void SortResults(Paths& results) const;
	GridSelection::Tiles Tiles() const;
	void Tile(const Asset& item, int index);
	void Details();
	// The asset that the preview and the details show, or null.
	const Asset* ShownAsset() const;
	void LoadSelection(const Asset& item);
	void LoadMesh(const Asset& item, const std::string& key);
	void AssetHeader(const Asset& item) const;
	void AssetDetails(const Asset& item);
	void Properties(const Asset& item);
	void TagsPanel(const Asset& item);
	void EditTags(const Paths& add, const Paths& remove);
	void IndexClips(const AssetVault::Index& index);
	Paths SearchClips(const AssetVault::Index& index, Paths& assets);
	void SaveViewport();
	float ResizePreview(float defaultHeight);
	void ViewportTools();
	void RenderPreview(ImVec2 box, bool cameraMoved);
	bool PreviewInput(ImVec2 box);
	void ModelPreview(float height, bool resizable);
	void ModelPanel(const Asset& item);
	void PlaybackPanel();
	void PlaybackTimeline();
	void MaterialsPanel();
	void ObjectsPanel();
	void ImportPanel(const Asset& item);
	bool AssetPicker(const char* label, const std::string& value, bool models, std::string& choice);
	void HoverPreview(const Asset& item, ImVec2 center, float side);
	BackgroundJob<std::unique_ptr<AssetVault::Playback>> LoadPreview(const Asset& item, const char* label);
	void ClearHover();
	void ClearPosters();
	AssetVault::Extraction ImportOptions(std::string& path) const;
	void LicenseMenu();
	void LicenseDialogs();
	void LicenseButton(const Paths& links);
	void LicenseChoices();
	void DetectLicenses();
	void DrawThumbnail(const Asset& item, ImVec2 center, float side);
	void DrawDialogs() override;
	void DialogFields(std::string_view mode);
	void RecycleFields();
	void ApplyDialog(std::string_view mode);
	void Recycle();
	void RenameTag();
	void CreateFolder(const std::string& target);
	void MoveEntry(const std::string& target);
	void Filter();
	void Choose(bool chooseFolders, bool destination = false);
	void Manage();
	void StartImport(const Paths& files, const std::string& target, const std::string& filename = {});
	void StartSettingsImport(const std::string& source);
	void RestoreSettings();
	void ImportDialog();
	void PlanImport();
	using NameIndex = std::map<std::string, Paths>;
	void Dependencies();
	void ProjectReferences(const std::string& source, std::set<std::string>& dependencies) const;
	void ModelTextures(const std::string& source, NameIndex& names, std::set<std::string>& dependencies);
	bool CanCopyDependency(const std::string& path, const std::string& source);
	void SortDependencies(const std::map<std::string, size_t>& known);
	void ImportFiles();
	void AddFiles(const Paths& files);
	void LibraryDrop();
	std::string Imported(const Asset& item) const;
	std::string ImportForEmber(const Asset& item, const std::string& target);
	void ShowPreview(const Asset& item, float height, bool resizable);
	void PicturePreview(const Asset& item, float height);
	void AudioPreview(const Asset& item);
	void TagDialog();
	void TickTags();
	void StopTagging(const char* status);
	void AcceptResult(const Ember::Result& result);
	void ApplyTags();
	void SetScope();

	ModuleAI& ai;
	ModuleAudio& audio;
	Ember::Vault* library;
	AssetVault::Catalog catalog;
	AssetVault::Index discoveries, clipEntries;
	bool clipsDirty = true;
	AssetVault::Query filter;
	Paths visible;
	std::set<std::string> selected;
	AssetGrid view;
	FontPreview fonts;
	EmberTranscript licenseText;
	std::string licensePath, licenseContent, oldLicense, licenseAction;
	Paths licenseSelection;
	std::set<std::string> declined;
	std::map<std::string, Paths> suggestions;
	bool pickingLicense = false, revealSelection = false;
	std::string anchor, message, tagText, oldTag, newTag, dialog, entry, editName;
	GridSelection box{selected, anchor};
	std::set<std::string> recycling;
	bool dirty = true, destinationPicker = false;
	static constexpr float defaultRightWidth = 413.f;
	float rightWidth = defaultRightWidth;
	int sort = 0, lastFrame = -10;
	ImRect pageBounds;
	bool previewVisible = false;
	std::future<Paths> picker;
	Paths dropped, dragged;
	std::map<std::string, ThumbnailEntry> images;
	std::vector<unsigned> retired;
	BackgroundJob<Ember::Picture> thumbnail;
	std::string thumbnailKey;
	ThumbnailImage preview;
	std::unique_ptr<AssetVault::VaultModelGPU> modelGPU;
	bool gpuPreview = false;
	Ember::MediaPlayer media;
	std::unique_ptr<ResourceAudioClip> audioPreview;
	std::unique_ptr<AssetVault::Playback> mesh, hover;
	BackgroundJob<std::unique_ptr<AssetVault::Playback>> hoverLoad, previewLoad;
	std::string previewLoading;
	std::string hoverLoading, assetSearch;
	TileHover hoverTile;
	ThumbnailImage hoverImage;
	AssetVault::ExtractMode mode = AssetVault::ExtractMode::Complete;
	std::string previewKey, previewText, previewError;
	bool loadPicture = false;
	ImVec2 previewSize;
	std::optional<FontInformation> font;
	// Height of the controls below the preview in the last frame.
	float controlsHeight = 0;
	AssetVault::ViewportSettings viewport;
	AssetVault::ViewportCamera camera;
	float yaw = AssetVault::ViewportCamera::defaultYaw, pitch = AssetVault::ViewportCamera::defaultPitch;
	float scale = 1;
	ImVec2 pan;
	int page = 0, pages = 0;

	struct Copy
	{
		std::string source, relative, destination, observed, existing;
		Paths dependencies, ids;
		AssetVault::Extraction extraction;
		std::string generated;
		std::map<std::string, std::string> inputs;
		Ember::Json settings;
		std::string sidecarVersion;
		bool differentSettings = false;
		bool dependency = false, include = true, conflict = false, identical = false;
		int choice = 0;
	};
	struct Association
	{
		std::string asset, source, version, destination;
		bool link = false;
	};
	struct Transfer
	{
		std::string target, warning;
		std::vector<Copy> files;
		std::vector<Association> licenses;
		size_t unsupported = 0;
		bool toVault = false;
		bool settingsOnly = false;
		bool applyAll = false;
	} transfer;

	struct Suggestion
	{
		std::string path, version, tags, error;
		bool accept = true;
	};
	struct Tagging
	{
		enum Scope
		{
			SelectedAssets,
			CurrentResults,
			WithoutTags,
			EntireVault
		};
		int scope = SelectedAssets;
		Ember::Profile profile;
		Ember::Job job;
		std::vector<Suggestion> items;
		size_t next = 0, tagged = 0, failed = 0, skipped = 0;
		bool configuring = false, running = false, review = false;
		std::string status;
	} tagging;
};

#pragma once
#include "AssetVault.h"
#include "AudioTypes.h"
#include "Window.h"
#include "AssetGrid.h"
#include "EmberMedia.h"
#include "ModuleAI.h"
#include "FontPreview.h"
#include "EmberTranscript.h"

namespace pugi
{
	class xml_node;
}

class ModuleAudio;

class WindowVault final : public Window
{
	friend struct EmberEditor;
	using Paths = AssetVault::Paths;
	using Asset = AssetVault::Asset;
	using Json = Ember::Json;
	using Path = std::filesystem::path;

public:
	WindowVault(ModuleAI& module, ModuleAudio& audio, Ember::Vault* bridge = nullptr);
	static void LoadIcons(const std::function<void(const char*, std::initializer_list<std::string_view>)>& load);
	void DrawContents();
	std::function<void()> revealVault;
	void ProjectLicense(const std::string& path, const std::string& id);
	void Hide();
	void EndFrame();
	void Start() override;
	void Update() override;
	void DrawOptions() override;
	void Load(const pugi::xml_node& settings);
	void Save(pugi::xml_node settings) const;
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
	void ReleasePreviews();
	void ClearSelectionPreview();
	void Toolbar();
	void Navigation();
	void FolderNode(const std::string& path, int depth);
	void Browser();
	void Tile(const Asset& item, int index);
	void Details();
	void TagsPanel(const Asset& item);
	void LicenseMenu();
	void LicenseDialogs();
	void LicenseButton(const Paths& links);
	void LicenseChoices();
	void DetectLicenses();
	void DrawThumbnail(const Asset& item, ImVec2 center, float side);
	void Dialogs();
	void DialogFields(std::string_view mode);
	void ApplyDialog(std::string_view mode);
	void RenameTag();
	void CreateFolder(const std::string& target);
	void MoveEntry(const std::string& target);
	void Filter();
	void Choose(bool folders, bool destination = false);
	void Manage();
	void StartImport(const Paths& files, const std::string& target, const std::string& base = {}, const std::string& filename = {});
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
	void ShowPreview(const Asset& item);
	void DrawProgress();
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
	AssetVault::Query filter;
	Paths visible;
	std::set<std::string> selected, collapsed;
	AssetGrid view;
	FontPreview fonts;
	EmberTranscript licenseText;
	std::string licensePath, licenseContent, oldLicense, licenseAction;
	Paths licenseSelection;
	std::set<std::string> declined;
	std::map<std::string, Paths> suggestions;
	bool pickingLicense = false, revealSelection = false;
	std::string anchor, folder, message, tagText, oldTag, newTag, dialog, entry, editName;
	bool folders = false, dirty = true, destinationPicker = false;
	float leftWidth = 160, rightWidth = 255;
	int sort = 0, lastFrame = -10;
	ImVec2 topLeft, bottomRight;
	std::future<Paths> picker;
	Paths dropped, dragged;
	std::map<std::string, ThumbnailEntry> images;
	std::vector<unsigned> retired;
	std::future<Ember::Picture> thumbnail;
	std::string thumbnailKey, thumbnailModel;
	ThumbnailImage preview;
	Ember::MediaPlayer media;
	std::unique_ptr<ResourceAudioClip> audioPreview;
	std::unique_ptr<Ember::MeshPreview> mesh;
	std::string previewKey, previewText, previewError;
	float yaw = .55f, pitch = .34f, scale = 1;
	ImVec2 pan;
	int page = 0, pages = 0;

	struct Copy
	{
		std::string source, relative, destination, observed, existing;
		Paths dependencies, ids;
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
		int scope = 0;
		Ember::Profile profile;
		Ember::Job job;
		std::vector<Suggestion> items;
		size_t next = 0, tagged = 0, failed = 0, skipped = 0;
		bool configuring = false, running = false, review = false;
		std::string status;
	} tagging;
};

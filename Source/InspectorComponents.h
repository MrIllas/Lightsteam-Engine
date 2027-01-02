#pragma once
#include "AddMenu.h"
#include "InspectorGrid.h"
#include "InspectorReference.h"
#include "InspectorPlay.h"
#include "PrefabEditor.h"
#include "MaterialEditor.h"
#include "PostProcessingEditor.h"
#include "Authoring.h"
#include <functional>
#include <filesystem>
#include <map>
#include <set>

namespace Inspector
{
	enum class FieldScope
	{
		Shared,
		Pipeline,
		Hidden
	};
	FieldScope GraphicsField(CO_TYPE type, const std::string& key);
	bool MatchesField(CO_TYPE type, const std::string& key, const std::string& filter);
	const char* ComponentIcon(CO_TYPE type);
	std::string InstanceName(const GameObject& node, const std::string& id);
	struct Section;
	struct Clip
	{
		CO_TYPE type = NONE;
		std::string kind, owner, property, instance, alias;
		Json value, material;
		std::map<std::string, std::string> references;
		Clip() = default;
		Clip(const Section&, GameObject&, Json value, std::string property = {}, size_t index = 0);
		void Remap(Json&, GameObject&, const std::string& id) const;
	};

	struct Navigation
	{
		std::string current, recent, directoryQuery;
		bool scriptsOnly = false;
		std::map<std::string, float> scroll;
	};

	struct Panel
	{
		// Cache only the current asset's preview. Refresh on reimport or a file write.
		struct FilePreview
		{
			std::string path, text;
			std::filesystem::file_time_type modified{};
			uint64_t revision = 0;
			std::vector<std::pair<int, std::string>> hierarchy;
		} file;
		bool followAssets = false;
		std::string filter, dropScript, message;
		Clip component, property;
		std::map<std::string, Navigation> history;
		std::string selection, scrollPage, renameId, renameText, jumpField, jumpComponent;
		double highlightEnd = 0;
		bool inResults = false, focusFilter = false, jumpPending = false, beginRename = false;
		int pendingLayer = 0;
		AddMenu addMenu;
		MaterialEditor materials;
		PostProcessingEditor effects;
	};

	// One matching component or repeated entry per selected object, in selection order.
	struct Section
	{
		CO_TYPE type;
		std::string title, kind;
		std::vector<Json> data;
		bool missing = false, overridden = false;
		bool Entry() const;
		std::string Id(size_t index) const;
		std::string Container() const;
		Json Defaults() const;
	};
	struct Objects
	{
		Panel& panel;
		ModuleScene& scene;
		float& column;
		const std::vector<GameObject*>& nodes;
		Authoring::Project& project = Authoring::GetProject();
		InspectorPlay* play = InspectorPlay::Current(scene);
		bool playing = scene.Playing(), locked = false;
		bool drewSection = false;
		std::vector<PrefabEditor::Inheritance> sources;
		Json live, snapshot;
		std::map<std::string, std::string> referenceNames;
		std::function<void()> pending;

		const GameConfig* cameraLayers = nullptr;
		void Header(const GameConfig& config);
		void Body();
		void ExecutePending();
		void Menu(Section&);
		void Add(CO_TYPE type, std::string kind, const Clip* copy = nullptr);
		AddMenu::Entries Addable();
		void PasteMenu();
		void AttachDrop();
		void Keep(const Section* part = nullptr);
		std::vector<Section> sections;
		Navigation* navigation = nullptr;
		bool ambiguous = false;
		void BuildDirectory();
		void Directory();
		void Results();
		void Details(Section& part, bool all);
		void ObjectBar(const GameConfig& config);
		// Asks whether the children of the selected nodes also get the new layer.
		void LayerPrompt(const GameConfig& config);
		void PrefabMenu();
		void AddButton();
		void ComponentBar(Section& part);
		void Rename();
		void SetEnabled(Section& part, bool enabled);
		void Navigate(const std::string& id);
		void VisitField(const Section& part, const std::string& key);
		float Highlight(const Section& part, const std::string& key);
		bool FieldMatches(const Section& part, const std::string& key, const std::string& label, const std::string& header);
		bool Collection(const Json& element, const std::vector<Json*>& cells);
		void Fields(Section&, bool all);
		void CheckScriptPaste(const std::string& kind, const Json& value, const Json& objects) const;
		void Assign(Section&, size_t index, Json value);
		void WriteScript(Section&, size_t index, const std::string& field, const Json& value, bool reset);
		bool Control(const std::string& key, const Json& shape, const std::vector<Json*>& cells, float delta);
		void Action(Section, const std::string& action);
		const Json& Types() const;
		void Error(const std::string& message);
	};
} // namespace Inspector

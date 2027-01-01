#pragma once
#include "ScriptRuntime.h"
#include "GameBuilder.h"
#include "BackgroundJobManager.h"
#include <map>
#include <thread>
#include <functional>
#include <optional>

class ModuleScene;
enum class RESOURCE_TYPE;
namespace Authoring
{
	using Scripts::Json;
	// The IDs that a script field of a native component type can hold on this object.
	// Colliders and joints also name their shape, because an object can have several.
	std::map<std::string, std::string> FindReferences(const Json& object, const std::string& type);
	RESOURCE_TYPE ResourceType(const std::string& name);

	// Installed with the built-in character. Its source always matches the engine's copy.
	inline constexpr char emberController[] = "Packages/Ember/EmberController.cs";

	struct Document
	{
		std::string path, id, text, disk;
		uint64_t revision = 0;
		bool conflict = false;
		bool Dirty() const;
	};
	struct Result
	{
		bool ok;
		Json data;
		std::string Message() const;
	};
	struct KeepItem
	{
		std::string object, name, label;
		std::string changed, skipped;
	};
	struct KeepReport
	{
		uint64_t generation = 0;
		std::map<std::string, KeepItem> items;
	};
	enum class Control
	{
		Play,
		Stop,
		Pause,
		Resume,
		Tick
	};
	enum class Change
	{
		Enable,
		Disable,
		Up,
		Down,
		Remove,
		Reassign
	};
	enum class Language
	{
		Complete,
		Signature,
		Definition,
		References,
		Format,
		Rename
	};

	class Project
	{
	public:
		Result Refresh();
		Result Create(std::string path);
		Result Relocate(std::string path, uint64_t revision, std::string destination);
		Result Remove(std::string path, uint64_t revision);
		Result Edit(std::string path, uint64_t revision, std::string text);
		Result Save(std::string path, uint64_t revision, bool allowCompile = true);
		Result Reload(std::string path, uint64_t revision);
		Result SaveAll();
		Json Documents() const;
		const std::map<std::string, Document>& Buffers() const;
		static const Json& ApiTypes();
		Json GetApi() const;
		Json Search(std::string term) const;
		Json Assets() const;
		Json Inspect(ModuleScene&, bool authored = false) const;
		Result Compile(bool background = true, bool analysis = false);
		void Poll();
		Result Verify();
		Json Status() const;
		const Json& Types() const;
		std::string Assembly() const;
		uint64_t Version() const;
		bool Busy() const;
		// Project code never runs in a contained process. A sandboxed worker compiles
		// the scripts and Publish installs only the type descriptions it returns.
		void Contain();
		bool Contained() const;
		Result Publish(uint64_t compiledRevision, const Json& compiled);
		Result QueryLanguage(Language action, std::string path, size_t line, size_t column, std::string name = {});
		void DrawGizmos(Application&, const std::string& selected, const Json& filters = Json::object());
		Result Attach(ModuleScene&, std::string object, std::string type, GameObject* prefabRoot = nullptr);
		Result ChangeScript(ModuleScene&, std::string instance, Change change, std::string type = {}, GameObject* prefabRoot = nullptr);
		Result SetField(ModuleScene&, std::string instance, std::string field, Json value, GameObject* prefabRoot = nullptr);
		static bool IsReferenceField(const Json& shape);
		static void CheckField(const Json& shape, const Json& value, const Json& objects, const Json& types);
		Result Duplicate(ModuleScene&, std::string object);
		Result ResetField(ModuleScene&, std::string instance, std::string field, GameObject* prefabRoot = nullptr);
		Result Build(const GameBuilder::Settings&);
		Result SceneFile(ModuleScene&, const std::string& path, bool save);
		Result SetControl(ModuleScene&, Control);
		KeepReport lastKeep;
		Result Validate(const Json& objects, std::function<void(std::string, RESOURCE_TYPE)> resource = {}) const;
		void SetAutoCompile(bool value);
		bool autoCompile = true;
		bool awaitingPublication = false;
		void DeferPublication();
		std::unique_ptr<Project> ExportSnapshot() const;

	private:
		std::map<std::string, Document> files;
		std::map<std::string, uint64_t> languageRevisions;
		uint64_t revision = 1, published = 0, requested = 0;
		std::string dll;
		Json classes = Json::object(), diagnostics = Json::array();
		BackgroundJob<Json> job;
		bool analyze = false, pending = false, initialized = false, contained = false;
		std::string output, state = "Idle";
		const std::thread::id thread = std::this_thread::get_id();
		bool Main() const;
		Result Finish(Json result);
		void GenerateProject();
	};
	Project& GetProject();
}

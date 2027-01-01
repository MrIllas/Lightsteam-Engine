#pragma once
#include "EmberChat.h"
#include "EmberMedia.h"
#include "EmberTranscript.h"
#include "JsonDocument.h"
#include <future>
#include <set>

namespace Ember
{
	class Browser
	{
	public:
		Browser(ChatSession& owner, ModuleAI& module);
		bool visible = false;
		void Begin();
		void Finish();
		void Draw(ImFont* codeFont);
		static bool DrawWebResearch(const std::vector<WebRecord>& records);
		void AttachButton(float size);
		bool HasControls() const;
		void Controls();
		void CapturePreview(const Screenshot& shot);
		bool Submit();
		void Cards(const FileIds& files);
		void Snippet(int turn, std::string language, std::string text);
		void Clear();
		bool Drop(const char* path, float x, float y);
		void Retry();

	private:
		ChatSession& chatSession;
		Vault& vault;
		ModuleAI& ai;
		enum class Action
		{
			None,
			Preview,
			Import,
			Delete,
			Rename,
			Snippet,
			Retry,
			Review,
			Capture
		};
		Action pending = Action::None, active = Action::None;
		enum class Picker
		{
			Attach,
			Destination,
			Export
		};
		Picker picker = Picker::Attach;
		std::future<FileIds> chosen;
		std::set<std::string> selected;
		FileIds targets;
		std::string search, filename, folder, body, problem, viewId, content;
		uint64_t archiveNumber = 0;
		int turnIndex = 0, filter = 0, type = 0, sort = 0;
		bool grid = true;
		bool showingArchives = false;
		struct ArchiveTurn
		{
			std::string user, reply, error, activity;
			std::vector<WebRecord> web;
			FileIds attached, generated;
		};
		struct ArchiveView
		{
			std::string id, title, draft, missing;
			std::vector<ArchiveTurn> turns;
		};
		ArchiveView archive;
		EmberTranscript archiveTranscript;
		std::string archiveQuery, archiveStatus;
		void OpenArchive(const std::string& id);
		void DrawArchiveTranscript();
		std::vector<std::pair<std::string, std::string>> archiveMatches;
		void DrawArchives();
		void SearchArchives();
		float left = 0, top = 0, right = 0, bottom = 0;
		int lastFrame = -1, page = 0, pages = 0;
		float zoom = 1, panX = 0, panY = 0, yaw = .55f, pitch = .34f;
		Picture pictureData;
		std::unique_ptr<MeshPreview> model;
		MediaPlayer media;
		EmberTranscript transcript;
		std::shared_ptr<TextEditor> jsonPreview;
		std::string jsonError;
		struct Texture
		{
			uint32_t id = 0;
			int w = 0, h = 0, frame = 0;
		};
		std::map<std::string, Texture> cache;
		Texture full;
		std::vector<uint32_t> retired;
		void Open(Action action, FileIds ids);
		void Choose(Picker mode);
		void ProcessPicker();
		void Attach(const std::string& path);
		void Reuse(const std::string& id);
		void ShowPreview(File& file);
		void DrawPreview(File& file);
		void DrawCanvas();
		void DrawModal();
		void DrawItem(File& file, bool selectable, bool tile);
		void FileActions(File& file);
		void Upload(Picture pic);
		void ClosePreview();
		void ShowError(const std::string& text);
	};
}

#include "ModuleAudio.h"
#include "AudioEditor.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "WindowVault.h"
#include "EmberScriptedModel.h"

#include "AssetVault.h"
#include "GameConfig.h"
#include "External/PugiXml/src/pugixml.hpp"
#include "ProjectCatalog.h"
#include <algorithm>
#include <thread>

namespace
{
	// One second of silent mono PCM for the hidden media player.
	std::string SilentWave()
	{
		std::string wave = "RIFF";
		auto write = [&](uint32_t value, int bytes)
		{
			for (int i = 0; i < bytes; ++i) wave.push_back(char((value >> (8 * i)) & 255));
		};
		constexpr uint32_t rate = 8000;
		write(36 + rate, 4);
		wave += "WAVEfmt ";
		write(16, 4);
		write(1, 2);
		write(1, 2);
		write(rate, 4);
		write(rate, 4);
		write(1, 2);
		write(8, 2);
		wave += "data";
		write(rate, 4);
		wave.append(rate, char(128));
		return wave;
	}

	void WaitForVault(AssetVault::Catalog& catalog)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (catalog.Busy())
		{
			if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Vault scan did not finish.");
			catalog.Poll();
			std::this_thread::yield();
		}
		if (!catalog.error.empty()) throw std::runtime_error(catalog.error);
	}
}

void AssetVault::Test(const fs::path& temporary)
{
	auto check = [](bool condition, const char* message)
	{
		if (!condition) throw std::runtime_error(message);
	};
	fs::create_directories(temporary / "Medieval/Castle/Tower");
	fs::create_directories(temporary / "Medieval Pack");
	GameFiles::Write(temporary / "Medieval/Wooden_Barrel_01.fbx", "data");
	GameFiles::Write(temporary / "Noise.wav", "data");
	GameFiles::Write(temporary / "Unsupported.wma", "data");
	GameFiles::Write(temporary / "Sprite.png", "data");
	GameFiles::Write(temporary / "Brick_Normal.png", "data");
	Catalog first, second;
	first.Open(temporary);
	second.Open(temporary);
	WaitForVault(first);
	WaitForVault(second);
	const auto& data = first.Data();
	check(data.files.size() == 5 && data.folders.at("") == Paths{"Medieval", "Medieval Pack"} &&
		data.folders.at("Medieval") == Paths{"Medieval/Castle"} &&
		data.folders.at("Medieval/Castle") == Paths{"Medieval/Castle/Tower"} &&
		data.folders.at("Medieval/Castle/Tower").empty(), "Vault folder hierarchy is incorrect");
	check(data.files.at("Sprite.png").category == "Sprites" && data.files.at("Brick_Normal.png").category == "Textures",
		"Vault categories must distinguish content types within the same format");
	check(data.files.at("Noise.wav").category == "Audio" && data.files.at("Noise.wav").supported, "Audio import type");
	check(!data.files.at("Unsupported.wma").supported && Search(data, {"", "", "", "", true}).size() == 4, "Supported filter");
	auto results = Search(data, {"wooden medieval barrel"});
	check(results.size() == 1 && data.files.at(results.front()).automatic.size() == 3, "Automatic tags");
	first.Edit({"Noise.wav"}, [](auto&, auto& value) { value["category"] = "Images"; });
	WaitForVault(first);
	check(first.Data().files.at("Noise.wav").category == "Audio", "Legacy category overrode the detected type");
	first.Edit(results, [](auto&, auto& value) { ChangeTags(value, Tags(" Low Poly,LOW POLY "), {"wooden"}); });
	second.Edit(results, [](auto&, auto& value) { ChangeTags(value, {"storage"}, {}); });
	WaitForVault(first);
	WaitForVault(second);
	fs::rename(temporary / results.front(), temporary / "Barrel.fbx");
	first.Refresh();
	WaitForVault(first);
	auto& item = first.Data().files.at("Barrel.fbx");
	check(item.tags == Paths{"low poly", "storage"}, "Lost edits after external rename");
	check(Search(first.Data(), {"LoW Poly storage"}) == Paths{"Barrel.fbx"}, "Ranked search");
	// Exercise the real asynchronous watcher, including changes while another window owns the catalog.
	const auto* unaffected = &first.Data().files.at("Sprite.png");
	auto waitForChange = [&](auto ready)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!ready(first.Data()) || first.Busy())
		{
			if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Missed Vault notification.");
			first.Poll();
			if (!first.error.empty()) throw std::runtime_error(first.error);
			std::this_thread::yield();
		}
		check(&first.Data().files.at("Sprite.png") == unaffected, "Unrelated Vault entry rebuilt");
	};
	second.Edit({"Noise.wav"}, [](auto&, auto& value) { ChangeTags(value, {"rainfall"}, {}); });
	waitForChange([](auto& index) { return index.vocabulary.contains("rainfall"); });
	GameFiles::Write(temporary / ".lightsteam/Thumbnails/test.png", "ignored");
	GameFiles::Write(temporary / "Noise.wav", "changed");
	waitForChange([](auto& index) { return index.files.at("Noise.wav").bytes == 7; });
	check(Search(first.Data(), {"rainfall"}) == Paths{"Noise.wav"}, "File edit lost metadata");
	fs::rename(temporary / "Noise.wav", temporary / "NOISE.wav");
	waitForChange([](auto& index) { return index.files.contains("NOISE.wav"); });
	check(!first.Data().files.contains("Noise.wav") && Search(first.Data(), {"rainfall"}) == Paths{"NOISE.wav"},
		"Case-only rename duplicated a file or lost its tags");
	GameFiles::Write(temporary / "Extra/Sub/Unique.wav", "extra");
	waitForChange([](auto& index) { return index.files.contains("Extra/Sub/Unique.wav"); });
	fs::rename(temporary / "Extra", temporary / "Moved");
	waitForChange([](auto& index) { return index.files.contains("Moved/Sub/Unique.wav") && !index.folders.contains("Extra"); });
	check(first.Data().folders.at("Moved") == Paths{"Moved/Sub"} && first.Data().formats.at(".wav") == 2,
		"Folder move did not update only its subtree");
	fs::rename(temporary / "Moved", temporary.parent_path() / "Outside");
	waitForChange([](auto& index) { return !index.folders.contains("Moved"); });
	check(first.Data().files.size() == 5 && !first.Data().vocabulary.contains("unique") &&
		first.Data().formats.at(".wav") == 1, "Removed asset retained in search data");
	WaitForVault(second);
	puts("PASS targeted Vault notifications, external metadata edits, moves and deletes");

	std::map<int, ThumbnailEntry> cache;
	cache[1] = {{0, 256, 256}, 1};
	cache[2] = {{0, 128, 128}, 2};
	cache[3] = {{0, 128, 128}, 3};
	TrimThumbnails(cache, 128 * 1024, 3);
	check(!cache.contains(1) && cache.size() == 2, "Thumbnail eviction ignored byte cost or recency");
	TrimThumbnails(cache, 1, 3);
	check(cache.size() == 1 && cache.contains(3), "Trim evicted a visible thumbnail");
	puts("PASS byte-based thumbnail budget and visible thumbnail protection");
	auto portable = temporary.parent_path() / "Portable";
	fs::copy(temporary, portable, fs::copy_options::recursive);
	auto migrated = Scan(portable, {});
	check(migrated.files.at("Barrel.fbx").tags == item.tags, "Portable catalog lost a renamed asset");
	for (auto path : {"../secret", "a/../secret", "C:/file", ".LIGHTSTEAM/Catalog.json", "file:stream"})
	{
		bool rejected = false;
		try { first.Path(path); }
		catch (const std::exception&) { rejected = true; }
		check(rejected, "Unsafe Vault path accepted");
	}
	check(Projects::DefaultDirectory().filename() == "Projects" && Projects::InAssetVault(Projects::VaultDirectory() / "a"),
		"Incorrect default paths");
	const auto collection = temporary.parent_path() / "LicenseVault";
	const auto pack = temporary.parent_path() / "LicensePack";
	GameFiles::Write(collection / "A.png", "one");
	GameFiles::Write(collection / "B.png", "two");
	GameFiles::Write(collection / "notes.md", "notes");
	GameFiles::Write(collection / "COPYING.txt", "legacy");
	GameFiles::Write(pack / "OFL.txt", "terms");
	GameFiles::Write(pack / "Copy.md", "terms");
	GameFiles::Write(pack / "Other/OFL.txt", "different terms");
	Catalog links;
	links.Open(collection);
	WaitForVault(links);
	check(links.Data().files.size() == 3 && links.Data().files.at("notes.md").category == "Other" &&
		links.Data().references.empty() && Search(links.Data(), {"copying"}).empty(), "License visibility or backfill");
	links.ChangeLicense({"A.png", "B.png"}, pack / "OFL.txt");
	links.ChangeLicense({"A.png"}, pack / "Copy.md");
	links.ChangeLicense({"B.png"}, pack / "Other/OFL.txt");
	WaitForVault(links);
	check(links.Data().files.at("A.png").licenses == Paths{"OFL.txt"} &&
		links.Data().files.at("B.png").licenses == Paths{"OFL.txt", "B - OFL.txt"} &&
		links.Data().licenses.size() == 3, "Incorrect license deduplication or collision handling");
	links.ChangeLicense({"B.png"}, {}, "OFL.txt");
	links.Edit({"A.png"}, [](auto&, auto& value) { value["imports"]["test-id"] = "version"; });
	WaitForVault(links);
	fs::rename(collection / "A.png", collection / "New.png");
	fs::rename(collection / "OFL.txt", collection / "terms.txt");
	links.Refresh({"A.png", "New.png", "OFL.txt", "terms.txt"});
	WaitForVault(links);
	check(links.Data().references.at("terms.txt") == Paths{"New.png"} &&
		links.Data().projectLicenses.at("test-id") == Paths{"terms.txt"} && !links.Data().files.contains("terms.txt"),
		"Shared license or project reference lost after rename");
	fs::rename(collection / "New.png", pack / "New.png");
	fs::rename(collection / "B - OFL.txt", pack / "Missing.txt");
	GameFiles::Write(collection / "Added/LICENSE.md", "terms");
	GameFiles::Write(collection / "Added/C.png", "three");
	links.Refresh({"New.png", "B - OFL.txt", "Added"});
	WaitForVault(links);
	check(links.Data().orphans == Paths{"terms.txt"} && links.Data().projectLicenses.at("test-id").empty() &&
		links.Data().files.at("B.png").licenses == Paths{"B - OFL.txt"} &&
		links.Data().files.at("Added/C.png").licenses == Paths{"Added/LICENSE.md"}, "Missing or newly added license");
	links.ChangeLicense({"B.png"}, collection / "Added/LICENSE.md", "B - OFL.txt");
	WaitForVault(links);
	check(links.Data().references.at("Added/LICENSE.md").size() == 2 &&
		links.Data().files.at("B.png").licenses == Paths{"Added/LICENSE.md"}, "Failed to repair a missing link");
	puts("PASS Vault license detection, sharing, deduplication, renames and missing links");
	puts("PASS shared Vault categories, tags, search, concurrent edits, external rename and containment");

	// The Project Manager opens the Vault before an Application or Code Editor exists.
	check(!EditorProperties::Instance()->codeEditor, "Launcher preview test requires no Code Editor");
	ModuleAI ai(nullptr);
	ModuleAudio audio(nullptr);
	WindowVault panel(ai, audio);
	panel.directory = temporary.parent_path() / "LauncherVault";
	GameFiles::Write(panel.directory / "Preview.wav", SilentWave());
	panel.Start();
	WaitForVault(panel.catalog);
	for (auto name : {"PREVIEW.wav", "Preview.wav"})
	{
		panel.entry = panel.catalog.Data().files.begin()->first;
		panel.MoveEntry(name);
		WaitForVault(panel.catalog);
		check(panel.catalog.Data().files.size() == 1 && panel.catalog.Data().files.contains(name), "Case-only Vault rename");
	}
	panel.entry.clear();
	const auto& clip = panel.catalog.Data().files.at("Preview.wav");
	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {640, 480};
	io.Fonts->Build();
	auto frame = [&](const char* activate = nullptr)
	{
		ImGui::NewFrame();
		ImGui::SetNextWindowSize({480, 360});
		ImGui::Begin("Launcher Vault");
		panel.ShowPreview(clip);
		if (activate) ImGui::ActivateItemByID(ImGui::GetID(activate));
		ImGui::End();
		AudioEditor::FinishPreview(audio);
		audio.Frame(io.DeltaTime);
		ImGui::Render();
		check(panel.previewError.empty(), "Project Manager Vault preview failed");
	};
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	do
	{
		frame();
		check(std::chrono::steady_clock::now() < deadline, "Missing Project Manager Vault waveform");
		std::this_thread::yield();
	} while (!panel.audioPreview || panel.audioPreview->settings.value("seconds", 0.) != 1.);
	frame("Play");
	frame();
	check(audio.preview && audio.Stats().at("streams") == 1, "Project Manager did not stream the Vault clip");
	frame("Pause");
	frame();
	check(audio.Stats().at("playing").front().at("paused"), "Project Manager did not pause the Vault clip");
	frame("Play");
	frame();
	check(audio.Stats().at("streams") == 1, "Project Manager did not resume the Vault clip");
	ImGui::NewFrame();
	panel.Hide();
	AudioEditor::FinishPreview(audio);
	ImGui::EndFrame();
	check(!audio.preview && !panel.audioPreview, "Vault audio survived returning to the project list");
	panel.Shutdown();
	ImGui::DestroyContext();
	puts("PASS Project Manager Vault waveform, play, pause, resume and Back without an open project");
}

void VaultEditorTest(Application& app, int frame)
{
	using namespace Ember;
	auto check = [](bool condition, const char* message)
	{
		if (!condition) throw std::runtime_error(message);
	};
	auto& panel = *app.editor->vaultWindow;
	if (frame == 3)
	{
		std::filesystem::create_directories(panel.catalog.root / "Sounds/Birds/Calls");
		std::filesystem::create_directories(panel.catalog.root / "Sounds/Water");
		panel.catalog.Refresh();
		WaitForVault(panel.catalog);
		panel.dirty = true;
		auto* scene = ImGui::FindWindowByName("Scene");
		auto* vault = ImGui::FindWindowByName("Vault");
		check(scene && vault && scene->DockId && vault->DockId == scene->DockId, "Vault not docked with Scene");
		check(scene->DockNode && scene->DockNode->VisibleWindow == scene, "Vault displaced Scene at startup");
		check(panel.catalog.root == app.editor->vaultDirectory && panel.catalog.Data().files.size() == 4, "Vault test catalog not ready");
		for (auto label : {"Vault.Add", "Vault.Refresh", "Vault.Import", "Icon.Warning", "Vault.Photo", "Vault.Sprite",
			"Vault.Keyframe", "Vault.Music", "Vault.Movie", "Vault.Font", "Vault.Archive"})
		{
			check(ImGui::GetLabelIcon(label) != 0, "Vault icon not loaded");
		}
		pugi::xml_document settings;
		auto node = settings.append_child("Vault");
		node.append_attribute("list") = true;
		node.append_attribute("zoom") = 121;
		panel.Load(node);
		check(panel.view.zoom == 0, "Vault did not restore legacy list mode");
		node.attribute("list") = false;
		panel.Load(node);
		check(panel.view.zoom > .5f && panel.view.zoom < .75f, "Vault did not convert its old pixel size");
		panel.view.SetZoom(.25f);
		panel.Save(node);
		check(!node.attribute("list") && node.attribute("zoom").as_float() == .25f, "Vault zoom not saved");
		app.editor->OpenPanel(panel);
		panel.selected = {"Sprite.png"};
	}
	if (frame == 6)
	{
		check(panel.preview.handle != 0, "Vault missing image preview");
		panel.selected = {"Cube.fbx"};
		auto results = panel.Execute({"vault_search", {{"category", "Audio"}}});
		check(results.at("total") == 1 && results.at("items").front().at("supported").get<bool>(), "Ember WAV support");
		auto version = panel.Execute({"vault_inspect", {{"source", "Notes.txt"}}});
		Request request;
		panel.Inspect(request, {}, "Notes.txt", version.at("version"));
		check(request.input.contains("isolated test content"), "Ember inspection failed");
		panel.Execute({"vault_import", {{"source", "Notes.txt"}, {"path", "Assets/Notes.txt"}}});
		check(GameFiles::Read("Assets/Notes.txt") == GameFiles::Read(panel.catalog.Path("Notes.txt")), "Vault copy lost data");
		bool rejected = false;
		try { panel.Execute({"vault_import", {{"source", "Notes.txt"}, {"path", "Assets/Notes.txt"}}}); }
		catch (const std::exception&) { rejected = true; }
		check(rejected, "Ember overwrote a file");
	}
	if (frame == 9)
	{
		check(panel.mesh && !panel.mesh->triangles.empty(), "Vault missing mesh preview");
		panel.StartImport({"Sprite.png", "Sounds/Bird.wav"}, "Assets");
		check(panel.transfer.unsupported == 0, "Audio file not accepted");
		panel.ImportFiles();
		check(panel.message.empty(), "Import left a success banner");
		panel.transfer = {};
		panel.dialog.clear();
		check(std::filesystem::exists("Assets/Sprite.png.meta"), "Texture not registered");
		check(std::filesystem::exists("Assets/Bird.wav.meta"), "Audio clip not registered");
		std::atomic<int> requests = 0;
		ScriptedModel model([&](const Json& posted)
		{
			++requests;
			if (!posted.at("messages").dump().contains("isolated test content")) return ScriptedModel::Say("invalid");
			return ScriptedModel::Say(R"(["Reviewed", "Manual"])");
		});
		auto& ai = *app.editor->ai;
		Profile profile;
		profile.name = "Vault test";
		profile.provider = Provider::LMStudio;
		profile.endpoint = model.Endpoint();
		profile.model = "practice";
		profile.stream = false;
		check(ai.Save(profile, {}, false, true).empty() && ai.Enable(true).empty(), "Cannot configure isolated tag test");
		panel.tagging.profile = profile;
		panel.tagging.scope = 4;
		panel.SetScope();
		panel.tagging.running = true;
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (panel.tagging.running)
		{
			check(std::chrono::steady_clock::now() < deadline, "Tag job did not finish");
			ai.Update();
			panel.TickTags();
			std::this_thread::yield();
		}
		check(panel.tagging.review && panel.tagging.tagged == 1 && panel.tagging.items.size() == 4 &&
			panel.tagging.failed == 1 && panel.tagging.skipped == 2 && requests == 2, "Incorrect tag progress");
		check(ai.Enable(false).empty(), "Failed to disable the local test profile");
		panel.selected = {"Sounds/Bird.wav"};
		panel.view.SetZoom(.5f);
	}
	if (frame == 15)
	{
		check(!panel.catalog.Data().files.at("Notes.txt").metadata.contains("tags"), "Suggestion applied without review");
		panel.ApplyTags();
		panel.tagging = {};
		panel.folders = true;
		panel.view.SetZoom(0);
		panel.dirty = true;
	}
	if (frame == 19)
	{
		check(panel.view.columns == 1 && panel.view.preview == 20 && panel.selected.contains("Sounds/Bird.wav"),
			"Vault list mode lost the active asset");
		check(panel.audioPreview && panel.audioPreview->settings.value("seconds", 0.) == 1., "Missing Vault waveform");
		app.audio->Audition(*panel.audioPreview, 0, true, .4f);
		check(app.audio->preview && app.audio->Stats().at("music") == panel.audioPreview->GetUUID(), "Vault audition failed");
		app.audio->Stop();
		puts("PASS read-only Vault waveform and miniaudio audition");
		WaitForVault(panel.catalog);
		auto results = panel.Execute({"vault_search", {{"search", "reviewed"}}});
		check(results.at("total") == 1 && results.at("items").front().at("source") == "Notes.txt", "Approved tag is not searchable");
		auto& sprite = panel.catalog.Data().files.at("Sprite.png");
		check(!sprite.details.empty(), "Missing texture dimensions");
		check(panel.Imported(sprite) == "Assets/Sprite.png", "Imported status not linked to destination UUID");
		panel.StartImport({"Sprite.png"}, "Assets");
		check(panel.transfer.files.size() == 1 && panel.transfer.files.front().identical, "Duplicate not recognized");
		panel.transfer = {};
		panel.dialog.clear();
		panel.folders = true;
		panel.folder = "Sounds";
		panel.AddFiles({"Assets/Notes.txt"});
		panel.ImportFiles();
		check(panel.message.empty(), "Add left a success banner");
		panel.transfer = {};
		panel.dialog.clear();
		check(GameFiles::Read(panel.catalog.Path("Sounds/Notes.txt")) == "isolated test content", "Library to Vault failed");
		auto oldId = panel.library->identify("Assets/Sprite.png");
		check(!oldId.empty(), "Sprite UUID missing");
		GameFiles::Write("Assets/Group.prefab", Json{{"GameObjects", Json::array()}, {"reference", oldId}}.dump());
		panel.AddFiles({"Assets/Group.prefab"});
		check(panel.transfer.files.size() == 2 && panel.transfer.files.front().source == "Assets/Sprite.png",
			"Missing serialized Library dependency");
		panel.ImportFiles();
		panel.transfer = {};
		WaitForVault(panel.catalog);
		panel.StartImport({"Sounds/Group.prefab"}, "Assets/Imported");
		check(panel.transfer.files.size() == 2 && panel.transfer.files.front().dependency, "Lost Vault bundle dependencies");
		panel.ImportFiles();
		panel.transfer = {};
		panel.dialog.clear();
		auto newId = panel.library->identify("Assets/Imported/Sprite.png");
		check(!newId.empty() && oldId != newId && Json::parse(GameFiles::Read("Assets/Imported/Group.prefab")).at("reference") == newId,
			"Imported prefab still points at the source UUID");
		Plan plan;
		Json action = {{"action", "vault_inspect"}, {"args", {{"source", "Notes.txt"}}}};
		AppendPlan(plan, {{"id", "engine_plan", {{"windows", Json::array()}, {"steps", Json::array({action})}, {"follow_up", false}}}});
		check(plan.followUp && !plan.steps.front().approval.empty() && (plan.required & Access::Library) &&
			(plan.required & Access::Code), "Missing Vault inspection permissions");
		auto pack = panel.catalog.root.parent_path() / "FontPack";
		GameFiles::Write(pack / "LICENSE.md", "# Test terms");
		std::filesystem::copy_file(GameFiles::Binaries() / "Roboto-Medium.ttf", pack / "Sample.ttf");
		check(!FontPreview::Describe(pack / "Sample.ttf").family.empty(), "Font family not read");
		panel.folders = false;
		panel.folder.clear();
		GameFiles::Write(pack / "OFL.txt", "Copyright by another author");
		panel.AddFiles({Utf8(pack / "Sample.ttf")});
		check(panel.transfer.licenses.size() == 2 &&
			std::ranges::none_of(panel.transfer.licenses, [](auto& choice) { return choice.link; }),
			"Ambiguous license suggested without review");
		std::filesystem::rename(pack / "OFL.txt", pack / "other.txt");
		panel.AddFiles({Utf8(pack / "Sample.ttf")});
		check(panel.transfer.licenses.size() == 1 && panel.transfer.licenses.front().link, "Sibling license not detected");
		panel.ImportFiles();
		panel.transfer = {};
		panel.dialog.clear();
		WaitForVault(panel.catalog);
		auto fonts = panel.Execute({"vault_search", {{"category", "Fonts"}}});
		check(fonts.at("total") == 1 && fonts.at("items").front().at("licenses") == Json::array({"LICENSE.md"}),
			"License metadata missing");
		auto document = panel.Execute({"vault_inspect", {{"source", "LICENSE.md"}}});
		Request request;
		panel.Inspect(request, {}, "LICENSE.md", document.at("version"));
		check(request.input.contains("Test terms"), "License not available to Ember");
		bool rejected = false;
		try { panel.Execute({"vault_import", {{"source", "LICENSE.md"}, {"path", "Assets/LICENSE.md"}}}); }
		catch (const std::exception&) { rejected = true; }
		check(rejected, "Ember imported a license");
		auto imported = panel.Execute({"vault_import", {{"source", "Sample.ttf"}, {"path", "Assets/Sample.ttf"}}});
		WaitForVault(panel.catalog);
		check(!std::filesystem::exists("Assets/LICENSE.md") &&
			panel.catalog.Data().projectLicenses.at(imported.at("id").get<std::string>()) == AssetVault::Paths{"LICENSE.md"},
			"Project import should reference the original license in Vault");
		panel.selected = {"Sample.ttf"};
		panel.filter = {};
		panel.view.SetZoom(.7f);
		panel.dirty = true;
		puts("PASS font metadata, license inspection and Vault-only license storage");
	}
	if (frame == 23) panel.view.SetZoom(0);
	if (frame == 26)
	{
		check(panel.view.columns == 1 && panel.selected.contains("Sample.ttf"), "Lost font on list view change");
		panel.selected = {"Cube.fbx"};
	}
	if (frame == 28)
	{
		check(panel.mesh && panel.preview.handle, "Expected a live model preview");
		auto wave = panel.catalog.root.parent_path() / "Silence.wav";
		GameFiles::Write(wave, SilentWave());
		panel.media.Play(wave, false);
		check(panel.media.window && panel.media.player, "Could not start the hidden audio preview");
		ImGui::SetWindowFocus("Scene");
	}
	if (frame == 31)
	{
		check(panel.enabled && !panel.mesh && !panel.preview.handle && panel.images.empty(), "Hidden Vault retained previews");
		check(!panel.media.window && !panel.media.player, "Audio preview survived leaving the Vault tab");
		puts("PASS Vault media player shutdown on tab switch");
		auto results = panel.Execute({"vault_search", {{"category", "Fonts"}}});
		check(results.at("total") == 1, "Ember lost the index while Vault was hidden");
		app.editor->OpenPanel(panel);
	}
	if (frame == 34)
	{
		check(panel.mesh && panel.preview.handle, "Reopening Vault did not restore the selected preview");
		panel.enabled = false;
	}
	if (frame == 36)
	{
		check(!panel.mesh && !panel.preview.handle && panel.images.empty(), "Closed Vault retained previews");
		check(!panel.catalog.Data().files.empty(), "Closed Vault lost search data");
		app.editor->OpenPanel(panel);
	}
	if (frame == 39)
	{
		auto texture = panel.preview.handle;
		check(texture && Graphics::IsTexture(texture), "Missing preview before hiding Vault");
		if (panel.thumbnail.valid()) panel.thumbnail.get();
		std::promise<Picture> decode;
		panel.thumbnailKey = "late";
		panel.thumbnail = decode.get_future();
		panel.Hide();
		decode.set_value({1, 1, {255, 255, 255, 255}});
		panel.Poll();
		check(!panel.enabled && panel.images.empty() && !Graphics::IsTexture(texture) && !panel.thumbnail.valid(),
			"Back retained a GPU texture or uploaded the late thumbnail");
		puts("PASS Vault tab switch, close, reopen, late thumbnail disposal and hidden search");
		puts("PASS Vault docking, icons, zoom, previews, Ember reads, imports, overwrite refusal and reviewed tags");
	}
}

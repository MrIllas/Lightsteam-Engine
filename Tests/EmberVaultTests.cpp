#ifdef NDEBUG
#undef NDEBUG
#endif
#include "EmberChat.h"
#include "EmberMedia.h"
#include "EmberProtocol.h"
#include "GameConfig.h"
#include <PhysFS/include/physfs.h>
#include <format>
#include <cassert>

static void CheckDocumentPreviews(const std::filesystem::path& root)
{
	auto document = Ember::Unbase64("UEsDBBQAAAAIABhsll2klqWYQgAAAFAAAAARAAAAd29yZC9kb2N1bWVudC54bWyyKbdKyU8uzU3NK1GoyM3JK7Yqt1UqLcqzKkktLlGysym3KgARJXZhiaU5JQowtTb6IDEQWQAmYeJ2AAAAAP//AwBQSwECFAAUAAAACAAYbJZdpJalmEIAAABQAAAAEQAAAAAAAAAAAAAAAAAAAAAAd29yZC9kb2N1bWVudC54bWxQSwUGAAAAAAEAAQA/AAAAcQAAAAAA");
	GameFiles::Write(root / "doc.docx", document);
	GameFiles::Write(root / "archive.zip", document);
	assert(PHYSFS_init(nullptr));
	assert(Ember::DescribeDocument(root / "doc.docx").contains("Vault document"));
	assert(Ember::DescribeDocument(root / "archive.zip").contains("word/document.xml"));
	assert(PHYSFS_deinit());

	std::string pdf = "%PDF-1.4\n";
	std::string index = "xref\n0 4\n0000000000 65535 f \n";
	int number = 0;
	for (auto object : {"/Type /Catalog /Pages 2 0 R", "/Type /Pages /Kids [3 0 R] /Count 1",
			 "/Type /Page /Parent 2 0 R /MediaBox [0 0 300 200] /Resources << >>"})
	{
		index += std::format("{:010} 00000 n \n", pdf.size());
		pdf += std::format("{} 0 obj\n<< {} >>\nendobj\n", ++number, object);
	}
	pdf += index + "trailer\n<< /Size 4 /Root 1 0 R >>\nstartxref\n" + std::to_string(pdf.size()) + "\n%%EOF\n";
	GameFiles::Write(root / "page.pdf", pdf);
	int pages = 0;
	auto page = Ember::PdfPage(root / "page.pdf", 0, pages);
	assert(pages == 1 && page.width == 1500 && page.height == 1000);
}

void TestVault(const std::filesystem::path& directory)
{
	using namespace Ember;
	auto root = directory / "vault-project";
	fs::create_directories(root / "Assets");
	CheckDocumentPreviews(root);
	ModuleAI ai(nullptr, directory / "vault-configuration");
	assert(ai.Init());
	{
		assert(ai.Enable(true).empty() && !ai.Active());
		Chats local(ai);
		fs::create_directories(directory / "offline");
		local.OpenVault(directory / "offline");
		local.editor.execute = [](const Step&) -> Json
		{
			assert(false);
			return {};
		};
		int captures = 0;
		bool playing = false;
		local.editor.playing = [&] { return playing; };
		local.editor.capture = [&](int, Step&, Permissions, Picture& out)
		{
			++captures;
			out = {2, 2, std::vector<unsigned char>(16, 128)};
			return true;
		};
		auto run = [](Chats& chats, const char* prompt) -> const Turn&
		{
			chats.Current().draft = prompt;
			assert(chats.CanCaptureLocally() && chats.Send());
			chats.Sync();
			assert(!chats.Current().Busy() && !chats.Current().job);
			return chats.Current().turns.back();
		};
		auto prompt = "Takea  screenshot of the game scene";
		auto show = "show me the screenshot";
		auto& first = run(local, prompt);
		assert(first.plan.steps.front().args.at("window") == "Scene" && first.plan.steps.front().args.at("mode") == "viewport");
		auto ids = first.generated;
		assert(ids.size() == 1 && run(local, show).generated == ids && captures == 1);
		auto& repeated = run(local, prompt);
		assert(repeated.generated == ids && repeated.plan.steps.front().result.contains("Unchanged") && captures == 2);
		playing = true;
		auto& game = run(local, prompt);
		assert(game.plan.steps.front().args.at("window") == "Game" && game.plan.steps.front().args.at("mode") == "viewport");
		auto gameIds = game.generated;
		assert(gameIds.size() == 1 && gameIds != ids && run(local, show).generated == gameIds && captures == 3);
		local.OpenVault(directory / "offline");
		assert(run(local, show).generated == gameIds);
		assert(run(local, "Screenshot the Scene").plan.steps.front().args.at("window") == "Scene");
		assert(run(local, "Show me the game").generated == gameIds);
		local.Create();
		assert(run(local, show).error.contains("No screenshot") && captures == 5);
		Plan plan;
		assert(!ScreenshotPrompt("Screenshot my desktop", plan));
		assert(!ScreenshotPrompt("Take a screenshot of the Scene and then fix the lights", plan));
		assert(RequestsScreenshot("Fix the lights and take a screenshot of the Scene"));
		assert(!RequestsScreenshot("Analyze this screenshot"));
		for (auto args : {Json{{"window", "Desktop"}}, Json{{"window", "Inspector"}, {"mode", "viewport"}},
				 Json{{"window", "Game"}, {"crop", {-1, 0, 4, 4}}}})
		{
			auto steps = Json::array({{{"action", "screenshot"}, {"args", args}}});
			bool denied = false;
			try
			{
				AppendPlan(plan, {{"id", "engine_plan", {{"steps", steps}, {"windows", Json::array()}, {"follow_up", true}}}});
			}
			catch (...)
			{
				denied = true;
			}
			assert(denied && plan.steps.empty());
		}
	}
	Profile profile;
	profile.provider = Provider::LMStudio;
	profile.name = "Vault test";
	profile.model = "fixture";
	profile.endpoint = DefaultEndpoint(profile.provider);
	profile.inputOverrides[profile.model] = Vision | Pdf;
	assert(ai.Save(profile, {}, false).empty() && ai.Enable(true).empty());
	ImageOptions options;
	options.profile = profile.id;
	options.model = "fixture-image";
	assert(ai.SetImages(options).empty());
	ModuleAI saved(nullptr, directory / "vault-configuration");
	assert(saved.Init() && saved.GetImages().profile == profile.id && saved.Active()->Inputs() == (Vision | Pdf));
	Chats chats(ai);
	chats.OpenVault(root);
	auto& vault = chats.vault;
	assert(vault.Enabled() && vault.root == root / "Ember's Vault");
	auto external = directory / "read me.md";
	GameFiles::Write(external, "# attached text");
	chats.Attach(external);
	auto& c = chats.Current();
	c.title = "Keep";
	c.pinned = true;
	c.draft = "unfinished";
	auto file = c.attached.front();
	assert(!c.CanRead(file, ai.GetPermissions()));
	GameFiles::Write(external, "changed");
	assert(GameFiles::Read(vault.Path(vault.ById(file))) == "# attached text");
	auto& turn = c.turns.emplace_back();
	turn.messages.user = "Make a file";
	auto& first = chats.Deliver(c, turn, "Test.cs", "// first");
	assert(c.CanRead(first.id, ai.GetPermissions()));
	auto& second = chats.Deliver(c, turn, "Test.cs", "// second");
	assert(second.version == 2 && first.family == second.family && first.id != second.id);
	auto& third = vault.Restore(first);
	assert(third.version == 3 && GameFiles::Read(vault.Path(third)) == "// first");
	vault.Rename(third, "Restored.cs");
	assert(fs::is_regular_file(vault.Path(third)));
	for (auto name : {"../outside.txt", "C:/unsafe/file.txt", "..", "CON", "copy.exe:stream", "empty."})
	{
		bool denied = false;
		try
		{
			vault.Store(name, "test");
		}
		catch (...)
		{
			denied = true;
		}
		assert(denied);
	}
	Picture original{2, 1, {255, 0, 0, 255, 0, 0, 255, 64}};
	auto binary = original.Png();
	assert(Decode(binary).rgba == original.rgba && Unbase64(Base64(binary)) == binary);
	auto sample = vault.Store("Image.png", binary).id;
	Request prompt;
	prompt.input = "describe";
	vault.Append(prompt, profile, {file, sample});
	assert(prompt.input.contains("# attached text") && prompt.attachments.size() == 1);
	assert(prompt.context.size() == 2 && prompt.context[0].name == "read me.md" && prompt.context[1].name == "Image.png");
	assert(prompt.context[1].tokens >= 1024 && !prompt.context[1].unmeasured);
	auto local = Json::parse(Encode(profile, prompt));
	assert(local["messages"][0]["content"][1]["type"] == "image_url");
	Profile cloud;
	auto response = Json::parse(Encode(cloud, prompt));
	assert(response["input"][0]["content"][1]["type"] == "input_image");
	cloud.provider = Provider::Anthropic;
	auto claude = Json::parse(Encode(cloud, prompt));
	assert(claude["messages"][0]["content"][1]["source"]["type"] == "base64");
	const auto pdf = vault.Store("Manual.pdf", "%PDF-1.4 fixture").id;
	Request unsupported;
	vault.Append(unsupported, cloud, {sample, pdf, file});
	assert(unsupported.attachments.empty() && unsupported.input.contains("# attached text"));
	assert(unsupported.input.contains("does not accept images") && unsupported.input.contains("does not accept PDFs"));
	assert(unsupported.input.contains("contents were not sent") && !unsupported.input.contains("%PDF-1.4"));
	bool blocked = false;
	auto source = vault.Path(second);
	vault.transfer = [](auto&, auto&) { return std::string{}; };
	blocked = false;
	try
	{
		chats.Transfer(second.id, "Assets/Test.cs");
	}
	catch (...)
	{
		blocked = true;
	}
	assert(blocked && fs::exists(source) && second.asset.empty());
	turn.plan.steps.push_back({"delete_object", Json::object()});
	c.context = ContextUsage{{{ContextKind::Messages, "", 70}, {ContextKind::Skills, "$guidance (Manual)", 30}}, true, 1234};
	turn.cost = .0125;
	assert(chats.SaveVault());
	// Vaults saved before chats became independent of the model still open.
	auto older = Json::parse(GameFiles::Read(vault.root / "vault.json"));
	for (auto& chat : older.at("chats"))
	{
		assert(!chat.contains("profile") && !chat.contains("server") && !chat.contains("model"));
		chat.update({{"profile", "removed"}, {"provider", 0}, {"server", "https://example.invalid"}, {"model", "old"}});
	}
	{
		// Chats saved before costs were recorded are unpriced instead of free.
		auto unpriced = older;
		auto& row = unpriced.at("chats")[0].at("turns")[0];
		row.erase("cost");
		row.erase("unpriced");
		row["requests"] = 1;
		GameFiles::Write(vault.root / "vault.json", unpriced.dump());
		Chats legacy(ai);
		legacy.OpenVault(root);
		assert(!legacy.Current().Cost().total && legacy.Current().Cost().unpriced == 1);
	}
	GameFiles::Write(vault.root / "vault.json", older.dump());
	Chats resumed(ai);
	resumed.OpenVault(root);
	auto& restored = resumed.Current();
	assert(restored.draft == c.draft && restored.pinned && restored.title == "Keep" && restored.attached == c.attached);
	assert(restored.turns.front().interrupted && !restored.Busy());
	assert(restored.Cost().total == .0125 && !restored.Cost().unpriced);
	assert(restored.context && restored.context->exact && restored.context->measured == 1234 && restored.context->Total() == 100);
	assert(restored.context->items.back().kind == ContextKind::Skills && restored.context->items.back().name == "$guidance (Manual)");
	resumed.Sync();
	assert(!restored.job);
	resumed.Create();
	resumed.Current().turns = restored.turns;
	resumed.Current().attached = restored.attached;
	assert(resumed.Current().id != restored.id && resumed.Current().References(first.id));
	resumed.Remove(restored.id, true);
	assert(resumed.vault.files.contains(file) && resumed.vault.files.contains(first.id));
	resumed.Remove(resumed.Current().id, true);
	assert(!resumed.vault.files.contains(file) && !resumed.vault.files.contains(first.id));
	assert(fs::exists(external) && resumed.vault.files.contains(sample));
	assert(!GameFiles::Read(vault.root / "vault.json").contains("# attached text"));
	assert(!GameFiles::Read(directory / "vault-configuration" / "ember.json").contains("unfinished"));
}

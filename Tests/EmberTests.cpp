#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberActions.h"
#include "EmberCredentials.h"
#include "EmberGuidance.h"
#include "EmberHttp.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include "Loggs.h"
#include <cassert>
#include <cstdio>
#include <crtdbg.h>

namespace fs = std::filesystem;
using namespace Ember;

void TestProtocol();
void TestTranscript();
void TestChats(const fs::path& directory);
void TestComposer(const fs::path& directory);
void TestContext(const fs::path& directory);
void TestPricing(const fs::path& directory);
void TestTransport(const fs::path& directory);
void TestSettingsUI(const fs::path& directory);

static void TestProfiles(const fs::path& directory)
{
	ModuleAI ai(nullptr, directory);
	assert(ai.Init() && ai.Warning().empty());
	assert(!ai.IsEnabled() && !ai.Active() && ai.Profiles().empty());
	Profile cloud;
	cloud.name = "Cloud";
	cloud.model = "example";
	auto* logs = Loggs::Instance();
	const auto first = logs->Size();
	assert(!ai.Test(cloud)->GetResult().error.empty());
	assert(!ai.Generate({.input = "test"})->GetResult().error.empty());
	auto fake = cloud;
	fake.endpoint = "https://example.invalid";
	assert(!ai.Save(fake, {}, false).empty());
	ai.Update();
	assert(logs->Size() == first + 3);
	assert(std::string_view(logs->GetString(first)).contains("Connection test failed"));
	assert(std::string_view(logs->GetString(first + 1)).contains("Generation failed"));
	assert(std::string_view(logs->GetString(first + 2)).contains("Profile save failed"));
	for (auto i = first; i < logs->Size(); ++i)
	{
		assert(logs->GetType(i) == LOG_TYPE::ERRO);
	}
	for (auto i = first; i < logs->Size(); ++i)
	{
		assert(logs->IsEmber(i));
	}
	ReportFailure("Correction", "Retrying", nullptr, {}, LOG_TYPE::ATTENTION);
	ReportFailure("Correction", "Recovered", nullptr, {}, LOG_TYPE::SUCCESS);
	assert(logs->IsEmber(logs->Size() - 2) && logs->IsEmber(logs->Size() - 1));
	assert(logs->IsEmber(logs->Size(true) - 1, true));
	for (const char* text : {"Loading scene", "[ERROR] Missing scene", "[Ember] without severity", "Player said [Ember] hello", "["})
	{
		LOG(LOG_TYPE::ENGINE, "%s", text);
		assert(!logs->IsEmber(logs->Size() - 1) && !logs->IsEmber(logs->Size(true) - 1, true));
	}
	assert(ai.Save(cloud, {}, false).empty());
	assert(ai.Enable(true).empty());
	assert(!ai.Test(cloud)->GetResult().error.empty());
	assert(!ai.Generate({.input = "test"})->GetResult().error.empty());

	Profile localProfile;
	localProfile.name = "Local";
	localProfile.provider = Provider::LlamaCpp;
	for (auto invalid : {"http://user:token@localhost", "http://localhost:65536",
			 "http://localhost/path", "http://localhost?key=private", "file:///test"})
	{
		localProfile.endpoint = invalid;
		assert(!ValidateEndpoint(localProfile).empty());
	}
	localProfile.endpoint = DefaultEndpoint(localProfile.provider);
	localProfile.timeout = 0;
	assert(!ai.Save(localProfile, {}, false).empty());
	localProfile.timeout = 30;
	assert(ai.Save(localProfile, {}, false).empty());
	assert(ai.Active()->id == cloud.id && ai.Select(localProfile.id).empty());

	ModuleAI restored(nullptr, directory);
	assert(restored.Init() && restored.IsEnabled() && restored.Profiles().size() == 2);
	assert(restored.Active()->timeout == 30 && restored.Active()->provider == Provider::LlamaCpp);
	assert(restored.Remove(localProfile.id).empty() && !restored.Active());
	assert(!ai.Select(cloud.id).empty()); // Stale instance must not overwrite edits.
	assert(!ai.Enable(false).empty() && !ai.IsEnabled());
	assert(!restored.Generate({.input = "test"})->GetResult().error.empty());

	GameFiles::Replace(directory / "ember.json", "{");
	ModuleAI corrupt(nullptr, directory);
	assert(corrupt.Init() && !corrupt.IsEnabled() && !corrupt.Warning().empty());
	assert(!corrupt.Enable(true).empty() && GameFiles::Read(directory / "ember.json") == "{");
}

static void TestCredentials(const fs::path& directory, Provider provider)
{
	ModuleAI ai(nullptr, directory / "credentials");
	assert(ai.Init());
	Profile p;
	p.name = "Fixture";
	p.provider = provider;
	p.endpoint = DefaultEndpoint(provider);
	const std::string dummy = "ember-dummy-" + LS_UUID::Generate();
	assert(ai.Save(p, dummy, false).empty() && p.hasKey);
	ModuleAI restored(nullptr, directory / "credentials");
	assert(restored.Init() && restored.Active() && restored.Active()->provider == provider);
	Secret saved;
	saved.Read(p);
	assert(saved.value == dummy && !GameFiles::Read(directory / "credentials/ember.json").contains(dummy));
	assert(ai.Save(p, dummy + "2", false).empty());
	Secret replaced;
	replaced.Read(p);
	assert(replaced.value == dummy + "2");
	const auto previous = p;
	p.provider = Provider::Ollama;
	p.endpoint = DefaultEndpoint(p.provider);
	assert(ai.Save(p, {}, false).empty() && !p.hasKey);
	bool removed = false;
	try
	{
		Secret{}.Read(previous);
	}
	catch (const std::runtime_error&)
	{
		removed = true;
	}
	assert(removed);
	assert(ai.Save(p, dummy, false).empty());
	assert(ai.Remove(p.id).empty());
}

static void TestSkills(const fs::path& dir)
{
	auto root = dir / "skill-test";
	auto library = root / "defaults";
	auto prefs = root / "prefs";
	auto file = library / "guidance/SKILL.md";
	auto source = root / "import";
	std::string header = "---\nname: guidance\ndescription: Help with levels\n---\n";
	GameFiles::Write(file, header + "original");
	Skills skills;
	skills.Open(prefs, library);
	auto item = skills.entries.at("guidance");
	assert(item.Available() && item.bundled && !item.automatic && skills.concurrency == 3);
	auto rejects = [](auto action)
	{
		try
		{
			action();
		}
		catch (const std::exception&)
		{
			return true;
		}
		return false;
	};
	assert(rejects([&] { skills.Remove(item.name); }));
	GameFiles::Write(source / "SKILL.md", header + "replacement");
	GameFiles::Write(source / "templates/sample.md", "sample");
	GameFiles::Write(source / "scripts/tool.py", "print('never executed')");
	auto custom = InspectSkill(source);
	assert(custom.scripts && rejects([&] { skills.Install(custom, false); }));
	skills.Install(custom, true);
	auto& installed = skills.entries.at(item.name);
	assert(installed.Available() && !installed.bundled && installed.files.at("templates/sample.md") == "sample");
	installed.automatic = true;
	skills.concurrency = 2;
	skills.Save();
	Skills reopened;
	reopened.Open(prefs, library);
	assert(reopened.entries.at(item.name).automatic && reopened.concurrency == 2);
	GameFiles::Write(prefs / "skills/guidance/templates/sample.md", "changed");
	reopened.Refresh(true);
	assert(!reopened.entries.at(item.name).trusted);
	assert(reopened.Pinned(item.name, custom.revision).files.at("templates/sample.md") == "sample");
	reopened.Remove(item.name);
	assert(reopened.entries.at(item.name).bundled && GameFiles::Read(file) == header + "original");
	reopened.SetProject(root);
	assert(fs::exists(root / "AGENTS.md") && reopened.agents.empty());
	reopened.SaveProject("", "Use $guidance");
	assert(reopened.projectTrusted);
	GameFiles::Write(root / "AGENTS.md", "External");
	assert(rejects([&] { reopened.SaveProject("Use $guidance", "conflicting draft"); }));
	assert(!reopened.projectTrusted && reopened.agents == "External");
	reopened.TrustProject("External");
	skills.SetProject(root);
	assert(!skills.projectTrusted);
	Skills next;
	next.Open(prefs, library);
	next.SetProject(root);
	assert(next.projectTrusted);
	GameFiles::Write(source / "SKILL.md", "---\nname: ../bad\ndescription: bad\n---\ninvalid");
	assert(rejects([&] { InspectSkill(source); }));
	assert(SkillNames("Use $guidance @second mail@host $20", true).size() == 2);
	assert(SkillNames("Use $guidance @second", false).size() == 1);
}

static void TestGuidance()
{
	const auto unity = UnityCorrections("CS0246 Assets/Player.cs(1,7) The type or namespace name 'UnityEngine' could not be found\n"
										"CS0246 Assets/Player.cs(3,23) The type or namespace name 'MonoBehaviour' could not be found\n"
										"CS0246 Assets/Player.cs(4,5) The type or namespace name 'Rigidbody' could not be found\n"
										"CS0246 Assets/Player.cs(5,5) The type or namespace name 'CharacterController' could not be found\n"
										"CS0117 Assets/Player.cs(9,30) 'Vector3' does not contain a definition for 'up'");
	assert(unity.contains("using Lightsteam;") && unity.contains("Inherit from Behaviour") && unity.contains("PascalCase"));
	assert(unity.contains("Physics.Raycast") && unity.find("Physics.Raycast") == unity.rfind("Physics.Raycast"));
	assert(!unity.contains("KeyCode") && !SensitiveText(unity));
	assert(UnityCorrections("CS1002 Assets/Rigidbody.cs(4,10) ; expected").empty());
	assert(UnityCorrections("CS0117 Assets/Player.cs(9,30) 'Vector3' does not contain a definition for 'Upward'").empty());
}

void TestVault(const std::filesystem::path&);
int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	_set_error_mode(_OUT_TO_STDERR);
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	const auto directory = fs::temp_directory_path() / ("EmberTests-" + LS_UUID::Generate());
	assert(fs::create_directory(directory));
	TestProtocol();
	puts("Provider fixtures passed");
	TestGuidance();
	puts("Unity corrections passed");
	TestSkills(directory);
	puts("Skill import, trust, snapshots, restoration and conflict protection passed");
	TestProfiles(directory);
	puts("Profile persistence and validation passed");
	TestCredentials(directory, Provider::OpenAI);
	TestCredentials(directory, Provider::OpenCode);
	TestCredentials(directory, Provider::Unsloth);
	puts("Disposable credential round trip passed");
	TestSettingsUI(directory);
	puts("Configuration UI passed");
	TestTranscript();
	puts("Transcript rendering, copying and selection passed");
	TestChats(directory);
	puts("Chat switching, side chats and responsive window passed");
	TestComposer(directory);
	puts("Composer and profile switching passed");
	TestContext(directory);
	puts("Context measurement, thresholds, compaction and panel passed");
	TestPricing(directory);
	puts("Model prices, request costs and chat totals passed");
	TestTransport(directory);
	puts("HTTP streaming, cancellation and usage passed");
	try
	{
		TestVault(directory);
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "Vault test error: %s\n", e.what());
		return 1;
	}
	puts("Vault persistence, sharing, recovery, versions and attachments passed");
	Loggs::Delete();
	fs::remove_all(directory);
}

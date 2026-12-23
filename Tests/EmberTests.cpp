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

void testProtocol();
void testTranscript();
void testChats(const fs::path& directory);
void testComposer(const fs::path& directory);
void testTransport(const fs::path& directory);
void testSettingsUI(const fs::path& directory);

static void testProfiles(const fs::path& directory)
{
    ModuleAI ai(nullptr, directory);
    assert(ai.Init() && ai.warning().empty());
    assert(!ai.enabled() && !ai.active() && ai.profiles().empty());
    Profile cloud;
    cloud.name = "Cloud";
    cloud.model = "example";
    auto* logs = Loggs::Instance();
    const auto first = logs->Size();
    assert(!ai.test(cloud)->result().error.empty());
    assert(!ai.generate({.input = "test"})->result().error.empty());
    auto fake = cloud;
    fake.endpoint = "https://example.invalid";
    assert(!ai.save(fake, {}, false).empty());
    ai.Update();
    assert(logs->Size() == first + 3);
    assert(std::string_view(logs->GetString(first)).contains("Connection test failed"));
    assert(std::string_view(logs->GetString(first+1)).contains("Generation failed"));
    assert(std::string_view(logs->GetString(first+2)).contains("Profile save failed"));
    for (auto i = first; i < logs->Size(); ++i) assert(logs->GetType(i) == LOG_TYPE::ERRO);
    assert(ai.save(cloud, {}, false).empty());
    assert(ai.enable(true).empty());
    assert(!ai.test(cloud)->result().error.empty());
    assert(!ai.generate({.input = "test"})->result().error.empty());

    Profile localProfile;
    localProfile.name = "Local";
    localProfile.provider = Provider::LlamaCpp;
    for (auto invalid : {"http://user:token@localhost", "http://localhost:65536",
                         "http://localhost/path", "http://localhost?key=private", "file:///test"}) {
        localProfile.endpoint = invalid;
        assert(!validateEndpoint(localProfile).empty());
    }
    localProfile.endpoint = defaultEndpoint(localProfile.provider);
    localProfile.timeout = 0;
    assert(!ai.save(localProfile, {}, false).empty());
    localProfile.timeout = 30;
    assert(ai.save(localProfile, {}, false).empty());
    assert(ai.active()->id == cloud.id && ai.select(localProfile.id).empty());

    ModuleAI restored(nullptr, directory);
    assert(restored.Init() && restored.enabled() && restored.profiles().size() == 2);
    assert(restored.active()->timeout == 30 && restored.active()->provider == Provider::LlamaCpp);
    assert(restored.remove(localProfile.id).empty() && !restored.active());
    assert(!ai.select(cloud.id).empty()); // Stale instance must not overwrite edits.
    assert(!ai.enable(false).empty() && !ai.enabled());
    assert(!restored.generate({.input = "test"})->result().error.empty());

    GameFiles::replace(directory / "ember.json", "{");
    ModuleAI corrupt(nullptr, directory);
    assert(corrupt.Init() && !corrupt.enabled() && !corrupt.warning().empty());
    assert(!corrupt.enable(true).empty() && GameFiles::read(directory / "ember.json") == "{");
}

static void testCredentials(const fs::path& directory, Provider provider)
{
    ModuleAI ai(nullptr, directory / "credentials");
    assert(ai.Init());
    Profile p;
    p.name = "Fixture";
    p.provider = provider;
    p.endpoint = defaultEndpoint(provider);
    const std::string dummy = "ember-dummy-" + LS_UUID::Generate();
    assert(ai.save(p, dummy, false).empty() && p.hasKey);
    ModuleAI restored(nullptr, directory / "credentials");
    assert(restored.Init() && restored.active() && restored.active()->provider == provider);
    Secret saved;
    saved.read(p);
    assert(saved.value == dummy && !GameFiles::read(directory / "credentials/ember.json").contains(dummy));
    assert(ai.save(p, dummy + "2", false).empty());
    Secret replaced;
    replaced.read(p);
    assert(replaced.value == dummy + "2");
    const auto previous = p;
    p.provider = Provider::Ollama;
    p.endpoint = defaultEndpoint(p.provider);
    assert(ai.save(p, {}, false).empty() && !p.hasKey);
    bool removed = false;
    try { Secret{}.read(previous); }
    catch (const std::runtime_error&) { removed = true; }
    assert(removed);
    assert(ai.save(p, dummy, false).empty());
    assert(ai.remove(p.id).empty());
}

static void testSkills(const fs::path& dir)
{
    auto root=dir/"skill-test";
    auto library=root/"defaults";
    auto prefs=root/"prefs";
    auto file=library/"guidance/SKILL.md";
    auto source=root/"import";
    std::string header="---\nname: guidance\ndescription: Help with levels\n---\n";
    GameFiles::write(file,header+"original");
    Skills skills;
    skills.open(prefs,library);
    auto item=skills.entries.at("guidance");
    assert(item.available() && item.bundled && !item.automatic && skills.concurrency==3);
    auto rejects=[](auto action) {
        try { action(); } catch (const std::exception&) { return true; }
        return false;
    };
    assert(rejects([&]{skills.remove(item.name);}));
    GameFiles::write(source/"SKILL.md",header+"replacement");
    GameFiles::write(source/"templates/sample.md","sample");
    GameFiles::write(source/"scripts/tool.py","print('never executed')");
    auto custom=inspectSkill(source);
    assert(custom.scripts && rejects([&]{skills.install(custom,false);}));
    skills.install(custom,true);
    auto& installed=skills.entries.at(item.name);
    assert(installed.available() && !installed.bundled && installed.files.at("templates/sample.md")=="sample");
    installed.automatic=true;
    skills.concurrency=2;
    skills.save();
    Skills reopened;
    reopened.open(prefs,library);
    assert(reopened.entries.at(item.name).automatic && reopened.concurrency==2);
    GameFiles::write(prefs/"skills/guidance/templates/sample.md","changed");
    reopened.refresh(true);
    assert(!reopened.entries.at(item.name).trusted);
    assert(reopened.pinned(item.name,custom.revision).files.at("templates/sample.md")=="sample");
    reopened.remove(item.name);
    assert(reopened.entries.at(item.name).bundled && GameFiles::read(file)==header+"original");
    reopened.setProject(root);
    assert(fs::exists(root/"AGENTS.md") && reopened.agents.empty());
    reopened.saveProject("","Use $guidance");
    assert(reopened.projectTrusted);
    GameFiles::write(root/"AGENTS.md","External");
    assert(rejects([&]{reopened.saveProject("Use $guidance","conflicting draft");}));
    assert(!reopened.projectTrusted && reopened.agents=="External");
    reopened.trustProject("External");
    skills.setProject(root);
    assert(!skills.projectTrusted);
    Skills next;
    next.open(prefs,library);
    next.setProject(root);
    assert(next.projectTrusted);
    GameFiles::write(source/"SKILL.md","---\nname: ../bad\ndescription: bad\n---\ninvalid");
    assert(rejects([&]{inspectSkill(source);}));
    assert(skillNames("Use $guidance @second mail@host $20",true).size()==2);
    assert(skillNames("Use $guidance @second",false).size()==1);
}

static void testGuidance()
{
    const auto unity=UnityCorrections("CS0246 Assets/Player.cs(1,7) The type or namespace name 'UnityEngine' could not be found\n"
        "CS0246 Assets/Player.cs(3,23) The type or namespace name 'MonoBehaviour' could not be found\n"
        "CS0246 Assets/Player.cs(4,5) The type or namespace name 'Rigidbody' could not be found\n"
        "CS0246 Assets/Player.cs(5,5) The type or namespace name 'CharacterController' could not be found\n"
        "CS0117 Assets/Player.cs(9,30) 'Vector3' does not contain a definition for 'up'");
    assert(unity.contains("using Lightsteam;") && unity.contains("Inherit from Behaviour") && unity.contains("PascalCase"));
    assert(unity.contains("Physics.Raycast") && unity.find("Physics.Raycast")==unity.rfind("Physics.Raycast"));
    assert(!unity.contains("KeyCode") && !sensitiveText(unity));
    assert(UnityCorrections("CS1002 Assets/Rigidbody.cs(4,10) ; expected").empty());
    assert(UnityCorrections("CS0117 Assets/Player.cs(9,30) 'Vector3' does not contain a definition for 'Upward'").empty());
}

void testVault(const std::filesystem::path&);
int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    const auto directory = fs::temp_directory_path() / ("EmberTests-" + LS_UUID::Generate());
    assert(fs::create_directory(directory));
    testProtocol();
    puts("Provider fixtures passed");
    testGuidance();
    puts("Unity corrections passed");
    testSkills(directory);
    puts("Skill import, trust, snapshots, restoration and conflict protection passed");
    testProfiles(directory);
    puts("Profile persistence and validation passed");
    testCredentials(directory, Provider::OpenAI);
    testCredentials(directory, Provider::OpenCode);
    testCredentials(directory, Provider::Unsloth);
    puts("Disposable credential round trip passed");
    testSettingsUI(directory);
    puts("Configuration UI passed");
    testTranscript();
    puts("Transcript rendering, copying and selection passed");
    testChats(directory);
    puts("Chat switching, side chats and responsive window passed");
    testComposer(directory);
    puts("Composer and profile switching passed");
    testTransport(directory);
    puts("HTTP streaming, cancellation and usage passed");
    try { testVault(directory); }
    catch (const std::exception& e) { fprintf(stderr,"Vault test error: %s\n",e.what());return 1; }
    puts("Vault persistence, sharing, recovery, versions and attachments passed");
    Loggs::Delete();
    fs::remove_all(directory);
}

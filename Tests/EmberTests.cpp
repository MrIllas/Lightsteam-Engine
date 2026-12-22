#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberCredentials.h"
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

static void testCredentials(const fs::path& directory)
{
    ModuleAI ai(nullptr, directory / "credentials");
    assert(ai.Init());
    Profile p;
    p.name = "Fixture";
    const std::string dummy = "ember-dummy-" + LS_UUID::Generate();
    assert(ai.save(p, dummy, false).empty() && p.hasKey);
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
    testProfiles(directory);
    puts("Profile persistence and validation passed");
    testSettingsUI(directory);
    puts("Configuration UI passed");
    testTranscript();
    puts("Transcript rendering, copying and selection passed");
    testChats(directory);
    puts("Chat isolation, side chats and responsive window passed");
    testComposer(directory);
    puts("Composer and profile switching passed");
    testTransport(directory);
    puts("HTTP streaming, cancellation and usage passed");
    testCredentials(directory);
    puts("Disposable credential round trip passed");
    Loggs::Delete();
    fs::remove_all(directory);
}

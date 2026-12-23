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

static void checkDocumentPreviews(const std::filesystem::path& root)
{
    auto document=Ember::unbase64("UEsDBBQAAAAIABhsll2klqWYQgAAAFAAAAARAAAAd29yZC9kb2N1bWVudC54bWyyKbdKyU8uzU3NK1GoyM3JK7Yqt1UqLcqzKkktLlGysym3KgARJXZhiaU5JQowtTb6IDEQWQAmYeJ2AAAAAP//AwBQSwECFAAUAAAACAAYbJZdpJalmEIAAABQAAAAEQAAAAAAAAAAAAAAAAAAAAAAd29yZC9kb2N1bWVudC54bWxQSwUGAAAAAAEAAQA/AAAAcQAAAAAA");
    GameFiles::write(root/"doc.docx",document);
    GameFiles::write(root/"archive.zip",document);
    assert(PHYSFS_init(nullptr));
    assert(Ember::describeDocument(root/"doc.docx").contains("Vault document"));
    assert(Ember::describeDocument(root/"archive.zip").contains("word/document.xml"));
    assert(PHYSFS_deinit());

    std::string pdf="%PDF-1.4\n";
    std::string index="xref\n0 4\n0000000000 65535 f \n";
    int number=0;
    for (auto object : {"/Type /Catalog /Pages 2 0 R","/Type /Pages /Kids [3 0 R] /Count 1",
         "/Type /Page /Parent 2 0 R /MediaBox [0 0 300 200] /Resources << >>"}) {
        index+=std::format("{:010} 00000 n \n",pdf.size());
        pdf+=std::format("{} 0 obj\n<< {} >>\nendobj\n",++number,object);
    }
    pdf+=index+"trailer\n<< /Size 4 /Root 1 0 R >>\nstartxref\n"+std::to_string(pdf.size())+"\n%%EOF\n";
    GameFiles::write(root/"page.pdf",pdf);
    int pages=0;
    auto page=Ember::pdfPage(root/"page.pdf",0,pages);
    assert(pages==1 && page.width==1500 && page.height==1000);
}

void testVault(const std::filesystem::path& directory)
{
    using namespace Ember;
    auto root=directory/"vault-project";
    fs::create_directories(root/"Assets");
    checkDocumentPreviews(root);
    ModuleAI ai(nullptr,directory/"vault-configuration");
    assert(ai.Init());
    {
        assert(ai.enable(true).empty() && !ai.active());
        Chats local(ai);
        fs::create_directories(directory/"offline");
        local.openVault(directory/"offline");
        local.editor.execute=[](const Step&)->Json{assert(false);return {};};
        int captures=0;
        bool playing=false;
        local.editor.playing=[&]{return playing;};
        local.editor.capture=[&](int,Step&,Permissions,Picture& out) {
            ++captures;
            out={2,2,std::vector<unsigned char>(16,128)};
            return true;
        };
        auto run=[](Chats& chats,const char* prompt)->const Turn& {
            chats.current().draft=prompt;
            assert(chats.canCaptureLocally() && chats.send());
            chats.sync();
            assert(!chats.current().busy() && !chats.current().job);
            return chats.current().turns.back();
        };
        auto prompt="Takea  screenshot of the game scene";
        auto show="show me the screenshot";
        auto& first=run(local,prompt);
        assert(first.plan.steps.front().args.at("window")=="Scene" && first.plan.steps.front().args.at("mode")=="viewport");
        auto ids=first.generated;
        assert(ids.size()==1 && run(local,show).generated==ids && captures==1);
        auto& repeated=run(local,prompt);
        assert(repeated.generated==ids && repeated.plan.steps.front().result.contains("Unchanged") && captures==2);
        playing=true;
        auto& game=run(local,prompt);
        assert(game.plan.steps.front().args.at("window")=="Game" && game.plan.steps.front().args.at("mode")=="viewport");
        auto gameIds=game.generated;
        assert(gameIds.size()==1 && gameIds!=ids && run(local,show).generated==gameIds && captures==3);
        local.openVault(directory/"offline");
        assert(run(local,show).generated==gameIds);
        assert(run(local,"Screenshot the Scene").plan.steps.front().args.at("window")=="Scene");
        assert(run(local,"Show me the game").generated==gameIds);
        local.create();
        assert(run(local,show).error.contains("No screenshot") && captures==5);
        Plan plan;
        assert(!screenshotPrompt("Screenshot my desktop",plan));
        assert(!screenshotPrompt("Take a screenshot of the Scene and then fix the lights",plan));
        assert(requestsScreenshot("Fix the lights and take a screenshot of the Scene"));
        assert(!requestsScreenshot("Analyze this screenshot"));
        for (auto args:{Json{{"window","Desktop"}},Json{{"window","Inspector"},{"mode","viewport"}},
                       Json{{"window","Game"},{"crop",{-1,0,4,4}}}}) {
            auto steps=Json::array({{{"action","screenshot"},{"args",args}}});
            bool denied=false;
            try { appendPlan(plan,{{"id","engine_plan",{{"steps",steps},{"windows",Json::array()},{"follow_up",true}}}}); }
            catch (...) {denied=true;}
            assert(denied && plan.steps.empty());
        }
    }
    Profile profile;
    profile.provider=Provider::LMStudio;profile.name="Vault test";
    profile.model="fixture"; profile.endpoint=defaultEndpoint(profile.provider);
    profile.inputOverrides[profile.model]=Vision|Pdf;
    assert(ai.save(profile,{},false).empty() && ai.enable(true).empty());
    ImageOptions options;
    options.profile=profile.id;options.model="fixture-image";
    assert(ai.setImages(options).empty());
    ModuleAI saved(nullptr,directory/"vault-configuration");
    assert(saved.Init() && saved.images().profile==profile.id && saved.active()->inputs()==(Vision|Pdf));
    Chats chats(ai);
    chats.openVault(root);
    auto& vault=chats.vault;
    assert(vault.enabled() && vault.root==root/"Ember's Vault");
    auto external=directory/"read me.md";
    GameFiles::write(external,"# attached text");
    chats.attach(external);
    auto& c=chats.current();
    c.title="Keep"; c.pinned=true;c.draft="unfinished";
    auto file=c.attached.front();
    assert(!c.canRead(file,ai.permissions()));
    GameFiles::write(external,"changed");
    assert(GameFiles::read(vault.path(vault.byId(file)))=="# attached text");
    auto& turn=c.turns.emplace_back();
    turn.messages.user="Make a file";
    auto& first=chats.deliver(c,turn,"Test.cs","// first");
    assert(c.canRead(first.id,ai.permissions()));
    auto& second=chats.deliver(c,turn,"Test.cs","// second");
    assert(second.version==2 && first.family==second.family && first.id!=second.id);
    auto& third=vault.restore(first);
    assert(third.version==3 && GameFiles::read(vault.path(third))=="// first");
    vault.rename(third,"Restored.cs");
    assert(fs::is_regular_file(vault.path(third)));
    for (auto name:{"../outside.txt","C:/unsafe/file.txt","..","CON","copy.exe:stream","empty."}) {
        bool denied=false;
        try {vault.store(name,"test");} catch (...) {denied=true;}
        assert(denied);
    }
    Picture original{2,1,{255,0,0,255,0,0,255,64}};
    auto binary=original.png();
    assert(decode(binary).rgba==original.rgba && unbase64(base64(binary))==binary);
    auto sample=vault.store("Image.png",binary).id;
    Request prompt;
    prompt.input="describe";
    vault.append(prompt,profile,{file,sample});
    assert(prompt.input.contains("# attached text") && prompt.attachments.size()==1);
    auto local=Json::parse(encode(profile,prompt));
    assert(local["messages"][0]["content"][1]["type"]=="image_url");
    Profile cloud;
    auto response=Json::parse(encode(cloud,prompt));
    assert(response["input"][0]["content"][1]["type"]=="input_image");
    cloud.provider=Provider::Anthropic;
    auto claude=Json::parse(encode(cloud,prompt));
    assert(claude["messages"][0]["content"][1]["source"]["type"]=="base64");
    bool blocked=false;
    try {vault.append(prompt,cloud,{sample});} catch (...) {blocked=true;}
    assert(blocked);
    auto source=vault.path(second);
    vault.transfer=[](auto&,auto&){return std::string{};};
    blocked=false;
    try {chats.transfer(second.id,"Assets/Test.cs");} catch (...) {blocked=true;}
    assert(blocked && fs::exists(source) && second.asset.empty());
    turn.plan.steps.push_back({"delete_object",Json::object()});
    assert(chats.saveVault());
    // Vaults saved before chats became independent of the model still open.
    auto older=Json::parse(GameFiles::read(vault.root/"vault.json"));
    for (auto& chat:older.at("chats")) {
        assert(!chat.contains("profile") && !chat.contains("server") && !chat.contains("model"));
        chat.update({{"profile","removed"},{"provider",0},{"server","https://example.invalid"},{"model","old"}});
    }
    GameFiles::write(vault.root/"vault.json",older.dump());
    Chats resumed(ai);
    resumed.openVault(root);
    auto& restored=resumed.current();
    assert(restored.draft==c.draft && restored.pinned && restored.title=="Keep" && restored.attached==c.attached);
    assert(restored.turns.front().interrupted && !restored.busy());
    resumed.sync();
    assert(!restored.job);
    resumed.create();
    resumed.current().turns=restored.turns;
    resumed.current().attached=restored.attached;
    assert(resumed.current().id!=restored.id && resumed.current().references(first.id));
    resumed.remove(restored.id,true);
    assert(resumed.vault.files.contains(file) && resumed.vault.files.contains(first.id));
    resumed.remove(resumed.current().id,true);
    assert(!resumed.vault.files.contains(file) && !resumed.vault.files.contains(first.id));
    assert(fs::exists(external) && resumed.vault.files.contains(sample));
    assert(!GameFiles::read(vault.root/"vault.json").contains("# attached text"));
    assert(!GameFiles::read(directory/"vault-configuration"/"ember.json").contains("unfinished"));
}

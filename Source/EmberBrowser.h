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
        Browser(Chats& owner,ModuleAI& module):chats(owner),vault(owner.vault),ai(module){}
        bool visible=false;
        void begin();
        void finish();
        void draw();
        void controls();
        void capturePreview(const Screenshot& shot);
        bool submit();
        void cards(const FileIds& files);
        void snippet(int turn,std::string language,std::string text);
        void clear();
        bool drop(const char* path,float x,float y);
        void branch(int id);
        void retry();
    private:
        Chats& chats;
        Vault& vault;
        ModuleAI& ai;
        enum class Action { None, Preview, Import, Delete, Rename, Branch, Snippet, Retry, Review, Capture };
        Action pending=Action::None,active=Action::None;
        Profile choice;
        enum class Picker { Attach, Destination, Export };
        Picker picker=Picker::Attach;
        std::future<FileIds> chosen;
        std::set<std::string> selected;
        FileIds targets;
        std::string search,filename,folder,body,problem,viewId,content;
        int conversation=0,turnIndex=0,filter=0,type=0,sort=0;
        bool grid=true;
        float left=0,top=0,right=0,bottom=0;
        int lastFrame=-1,page=0,pages=0;
        float zoom=1,panX=0,panY=0,yaw=.55f,pitch=.34f;
        Picture pictureData;
        std::unique_ptr<MeshPreview> model;
        MediaPlayer media;
        EmberTranscript transcript;
        std::shared_ptr<TextEditor> jsonPreview;
        std::string jsonError;
        struct Texture { uint32_t id=0; int w=0,h=0,frame=0; };
        std::map<std::string,Texture> cache;
        Texture full;
        std::vector<uint32_t> retired;
        void open(Action action,FileIds ids);
        void choose(Picker mode);
        void processPicker();
        void attach(const std::string& path);
        void reuse(const std::string& id);
        void preview(File& file);
        void drawPreview(File& file);
        void drawCanvas();
        void drawModal();
        void drawItem(File& file,bool selectable,bool tile);
        void fileActions(File& file);
        void upload(Picture pic);
        void closePreview();
        void showError(const std::string& text);
    };
}

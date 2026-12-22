#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberBrowser.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include "EmberSettings.h"
#include "EmberProtocol.h"
#include "GameConfig.h"
#include "Graphics.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <numeric>
#include <utility>

namespace Ember
{
namespace
{
    void SDLCALL chosenFiles(void* data,const char* const* list,int)
    {
        std::unique_ptr<std::promise<FileIds>> result(static_cast<std::promise<FileIds>*>(data));
        FileIds paths;
        if (list) for (;*list;++list) paths.emplace_back(*list);
        result->set_value(std::move(paths));
    }

    int category(const File& file)
    {
        if (imageFile(file.name)) return 1;
        if (modelFile(file.name)) return 2;
        if (textFile(file.name)) return 3;
        if (extension(file.name)==".pdf" || archiveFile(file.name)) return 4;
        return 5;
    }
    void beside(float needed=90)
    {
        if (ImGui::GetItemRectMax().x+needed<ImGui::GetWindowPos().x+ImGui::GetWindowContentRegionMax().x) ImGui::SameLine();
    }
    void fitted(const std::string& text,float width)
    {
        ImVec2 origin=ImGui::GetCursorScreenPos();
        auto end=origin+ImVec2(width,ImGui::GetTextLineHeight());
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),origin,end,end.x,text.c_str(),nullptr,nullptr);
        ImGui::Dummy(end-origin);
        ImGui::SetItemTooltip("%s",text.c_str());
    }
}

void Browser::showError(const std::string& text)
{
    problem=text;
    reportFailure("Vault",text);
}

void Browser::choose(Picker mode)
{
    if (chosen.valid()) return;
    auto* promise=new std::promise<FileIds>();
    chosen=promise->get_future();
    picker=mode;
    conversation=chats.current().id;
    if (mode==Picker::Attach) SDL_ShowOpenFileDialog(chosenFiles,promise,nullptr,nullptr,0,nullptr,true);
    else if (mode==Picker::Export && targets.size()==1)
        SDL_ShowSaveFileDialog(chosenFiles,promise,nullptr,nullptr,0,vault.byId(targets.front()).name.c_str());
    else {
        auto initial=utf8(vault.root.parent_path()/"Assets");
        SDL_ShowOpenFolderDialog(chosenFiles,promise,nullptr,mode==Picker::Destination?initial.c_str():nullptr,false);
    }
}

void Browser::processPicker()
{
    if (!chosen.valid() || chosen.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    auto paths=chosen.get();
    if (paths.empty()) return;
    if (conversation!=chats.current().id) {showError("The active chat changed. Select the files again.");return;}
    if (picker==Picker::Attach) for (auto& path:paths) attach(path);
    else if (picker==Picker::Destination) {
        auto relative=vault.projectRelative(fs::canonical(native(paths.front())));
        if (relative!="Assets" && !relative.starts_with("Assets/")) throw std::runtime_error("Choose a folder inside Assets.");
        folder=relative;
    } else for (auto& id:targets) {
        auto& item=vault.byId(id);
        auto dest=native(paths.front());
        if (targets.size()>1) dest/=native(item.name);
        auto relative=lowerCase(vault.projectRelative(fs::weakly_canonical(dest)));
        if (inVault(dest) || relative.starts_with("assets/") || relative.starts_with("packages/"))
            throw std::runtime_error("Choose an external location. Use Import to Library for project assets.");
        if (fs::exists(dest)) throw std::runtime_error("Choose an unused filename.");
        fs::copy_file(vault.path(item),dest);
    }
}

void Browser::reuse(const std::string& id)
{
    auto& chat=chats.current();
    if (!std::ranges::contains(chat.attached,id)) chat.attached.push_back(id);
    visible=false;
    chats.saveVault();
}
void Browser::attach(const std::string& path)
{
    try { chats.attach(native(path)); visible=false; }
    catch (...) { showError("Could not attach the file. Check its location and permissions."); }
}
bool Browser::drop(const char* path,float x,float y)
{
    if (!vault.enabled() || ImGui::GetFrameCount()-lastFrame>1 || x<left || x>right || y<top || y>bottom) return false;
    attach(path);
    return true;
}
void Browser::begin()
{
    if (!vault.enabled()) return;
    auto* window=ImGui::GetCurrentWindow();
    left=window->Pos.x; top=window->Pos.y;
    if (!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_ViewportsEnable)) {
        auto* sdl=SDL_GetKeyboardFocus();
        int x=0,y=0;
        if (sdl && SDL_GetWindowPosition(sdl,&x,&y)) {left+=x; top+=y;}
    }
    right=left+window->Size.x; bottom=top+window->Size.y;
    lastFrame=ImGui::GetFrameCount();
    for (auto handle:retired) Graphics::destroy(handle);
    retired.clear();
    std::erase_if(cache,[&](auto& entry){
        if (entry.second.frame+45>=lastFrame) return false;
        if (entry.second.id) Graphics::destroy(entry.second.id);
        return true;
    });
    try {
        processPicker();
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
            ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V,false) && !IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            auto pic=clipboard();
            if (pic.width) reuse(vault.store("Clipboard.png",pic.png(),false).id);
        }
    } catch (const std::system_error&) { showError("Cannot access the selected location."); }
      catch (const std::exception& e) { showError(e.what()); }
    if (media.window && !IsWindow((HWND)media.window)) media.stop();
}

void Browser::finish()
{
    if (!vault.enabled()) return;
    auto* window=ImGui::GetCurrentWindow();
    if (vault.drag && ImGui::BeginDragDropTargetCustom(window->Rect(),window->GetID("##attachFiles"))) {
        for (auto type:{"ContentBrowserItem","LibraryPaths","ScriptPath"}) {
            if (ImGui::AcceptDragDropPayload(type)) for (auto& path:vault.drag()) attach(path);
        }
        ImGui::EndDragDropTarget();
    }
    drawModal();
}

void Browser::controls()
{
    auto& chat=chats.current();
    auto h=ImGui::GetFrameHeight();
    if (ImGui::BeginChild("##attachments",{0,h+ImGui::GetStyle().ScrollbarSize},ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {
        if (ImGui::Button("+",{h,h})) ImGui::OpenPopup("##add");
        ImGui::SetItemTooltip("Attach files, paste an image or generate images");
        if (ImGui::BeginPopup("##add")) {
            if (ImGui::MenuItem("Add skill","$",false,!chat.image)) chat.addSkill=true;
            if (ImGui::MenuItem("Attach files...")) choose(Picker::Attach);
            if (ImGui::MenuItem("Paste image","Ctrl+V")) {
                try {
                    auto pic=clipboard();
                    if (!pic.width) throw std::runtime_error("No image available on the clipboard.");
                    reuse(vault.store("Clipboard.png",pic.png(),false).id);
                } catch (...) {showError("No readable clipboard image.");}
            }
            if (ImGui::MenuItem("From Vault...")) visible=true;
            if (ImGui::MenuItem("Generate images",nullptr,bool(chat.image),!chat.task)) {
                if (chat.image) chat.image.reset(); else chat.image=ai.images();
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(h*5.2f);
        EmberSettings::ModePicker(ai,problem);
        if (chat.image) {
            ImGui::SameLine();
            if (ImGui::Button("Image settings")) ImGui::OpenPopup("##imageOptions");
            ImGui::SetNextWindowSizeConstraints({260,0},{480,ImGui::GetIO().DisplaySize.y*.8f});
            if (ImGui::BeginPopup("##imageOptions")) {
                EmberSettings::ImageControls(ai,*chat.image);
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("x##exitImage")) chat.image.reset();
        }
        if (!problem.empty() || !vault.error.empty()) {
            ImGui::SameLine();
            ImGui::TextColored({1,.65f,.35f,1},"%s",problem.empty()?vault.error.c_str():problem.c_str());
            ImGui::SameLine();
            if (ImGui::Button("Dismiss")) {problem.clear();vault.error.clear();}
        }
        for (auto it=chat.attached.begin();it!=chat.attached.end();) {
            auto found=vault.files.find(*it);
            ImGui::PushID(it->c_str());
            ImGui::SameLine();
            bool remove=ImGui::Button("x");
            ImGui::SetItemTooltip("Remove from message");
            ImGui::SameLine(0,2);
            if (found!=vault.files.end()) {
                auto& file=vault.byId(*it);
                const bool image=chat.image || wantsImage(chat.draft);
                auto description=image ? (imageFile(file.name) ? "Reference image" : "Unavailable - images only")
                                       : vault.describe(file,ai.active());
                auto name=file.name;
                if (name.size()>28) {
                    size_t end=25;
                    while ((name[end]&0xc0)==0x80) --end;
                    name.resize(end);
                    name+="...";
                }
                if (ImGui::Button((name+"  "+description).c_str())) open(Action::Preview,{*it});
                ImGui::SetItemTooltip("%s\n%s",file.name.c_str(),description.c_str());
            } else ImGui::TextDisabled("Missing file");
            ImGui::PopID();
            if (remove) it=chat.attached.erase(it); else ++it;
        }
    }
    ImGui::EndChild();
}

void Browser::branch(int id)
{
    conversation=id;
    pending=Action::Branch;
}
bool Browser::submit()
{
    const auto& chat=chats.current();
    if (!chat.image && !wantsImage(chat.draft)) {
        for (auto& id:chat.attached) {
            if (!vault.files.contains(id)) continue;
            auto description=vault.describe(vault.byId(id),ai.active());
            if (description.contains("Metadata only") || description.contains("details only") ||
                description.contains("Archive listing") || description.contains("Extracted text")) {
                conversation=chat.id;
                targets=chat.attached;
                pending=Action::Review;
                return false;
            }
        }
    }
    return chats.send();
}
void Browser::retry() { conversation=chats.current().id; pending=Action::Retry; }
void Browser::snippet(int turn,std::string language,std::string text)
{
    static const std::map<std::string,std::string> suffixes={{"c#","cs"},{"csharp","cs"},{"python","py"},{"javascript","js"},{"glsl","shader"},{"plain text","txt"}};
    auto lang=lowerCase(language);
    if (suffixes.contains(lang)) lang=suffixes.at(lang);
    if (!validFileName(lang) || lang.size()>14) lang="txt";
    filename="Snippet."+lang;
    turnIndex=turn; conversation=chats.current().id;
    body=std::move(text);
    pending=Action::Snippet;
}

void Browser::open(Action action,FileIds ids)
{
    if (ids.empty() || chosen.valid()) return;
    targets=std::move(ids);
    pending=action;
    filename=vault.byId(targets.front()).name;
    if (action==Action::Import) folder=vault.destination?vault.destination():"Assets";
}

void Browser::fileActions(File& file)
{
    if (ImGui::SmallButton("Preview")) open(Action::Preview,{file.id});
    beside();
    if (ImGui::SmallButton("Reuse")) reuse(file.id);
    beside();
    if (ImGui::SmallButton("Save as...")) {targets={file.id};choose(Picker::Export);}
    if (file.asset.empty()) {
        beside(140);
        ImGui::BeginDisabled(!importable(file.name));
        if (ImGui::SmallButton("Import to Library")) open(Action::Import,{file.id});
        ImGui::EndDisabled();
        if (!importable(file.name) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("The Library has no importer for this format.");
    } else {
        beside(130);
        if (ImGui::SmallButton("Show in Library")) {
            auto path=vault.resolve(file.asset);
            if (path.empty()) showError("The Library file is missing.");
            else vault.reveal(path);
        }
    }
}

void Browser::drawItem(File& file,bool selectable,bool tile)
{
    auto path=vault.path(file);
    auto live=fs::is_regular_file(path);
    const auto name=file.asset.empty() || !live ? file.name : utf8(path.filename());
    if (selectable) {
        bool on=selected.contains(file.id);
        if (ImGui::Checkbox("##select",&on)) {
            if (on) selected.insert(file.id); else selected.erase(file.id);
        }
        ImGui::SameLine();
    }
    const auto width=ImMax(1.f,ImGui::GetContentRegionAvail().x);
    fitted(name,width);
    auto info=live?sizeLabel(fs::file_size(path)):"Missing";
    if (!file.asset.empty()) info+="  In Library";
    if (file.version>1) info+="  v"+std::to_string(file.version);
    ImGui::TextDisabled("%s",info.c_str());
    if (live && (tile || imageFile(name) || modelFile(name))) {
        const bool icon=!imageFile(name) && !modelFile(name);
        auto& entry=cache[icon?"icon"+extension(name):file.id];
        if (!entry.frame && ImGui::IsRectVisible({width,180})) {
            entry.frame=lastFrame;
            try {
                auto pic=icon?fileIcon(name):modelFile(name)?MeshPreview(path).render(320):picture(path,selectable?256:640);
                if (pic.width) {
                    entry.id=Graphics::createTexture(pic.width,pic.height,pic.rgba.data());
                    entry.w=pic.width; entry.h=pic.height;
                }
            } catch (...) { entry.id=0; }
        }
        if (entry.frame) entry.frame=lastFrame;
        if (entry.id) {
            const float scale=std::min({1.f,width/entry.w,(tile?100.f:selectable?54.f:240.f)/entry.h});
            ImGui::Image(Graphics::uiTexture(entry.id),{entry.w*scale,entry.h*scale});
            if (ImGui::IsItemClicked()) open(Action::Preview,{file.id});
        } else if (entry.frame) ImGui::TextDisabled("%s",icon?extension(name).c_str():"Preview unavailable");
        else ImGui::Dummy({width,48});
    }
    if (live && selectable) {
        if (ImGui::SmallButton("Preview")) open(Action::Preview,{file.id});
        beside();
        if (ImGui::SmallButton("Reuse")) reuse(file.id);
    } else if (live) fileActions(file);
}

void Browser::cards(const FileIds& ids)
{
    for (auto& id:ids) {
        ImGui::PushID(id.c_str());
        ImGui::Separator();
        try {
            if (vault.files.contains(id)) drawItem(vault.byId(id),false,false);
            else ImGui::TextDisabled("File removed");
        } catch (...) {ImGui::TextDisabled("Preview unavailable");}
        ImGui::PopID();
    }
}

void Browser::draw()
{
    auto width=ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##searchVault","Search by filename or extension",&search);
    ImGui::SetNextItemWidth(width*.32f);
    ImGui::Combo("##scope",&filter,"All files\0Generated\0Attachments\0");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(width*.28f);
    ImGui::Combo("##type",&type,"All types\0Images\0Models\0Text / Code\0Documents\0Others\0");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::Combo("##sort",&sort,"Newest\0Name\0Largest\0Oldest\0");
    if (ImGui::SmallButton(grid?"List":"Grid")) grid=!grid;
    ImGui::SameLine();
    if (ImGui::SmallButton("Open in Explorer"))
        ShellExecuteW(nullptr,L"open",vault.root.c_str(),nullptr,nullptr,SW_SHOW);
    if (!problem.empty() || !vault.error.empty()) {
        ImGui::TextWrapped("%s",problem.empty()?vault.error.c_str():problem.c_str());
        if (ImGui::SmallButton("Dismiss")) {problem.clear();vault.error.clear();}
    }
    uint64_t total=0;
    std::map<std::string,uint64_t> sizes;
    std::vector<File*> items;
    for (auto& [id,file]:vault.files) {
        if (!file.asset.empty()) continue;
        uint64_t size=0;
        try { size=fs::file_size(vault.path(file)); } catch (...) {}
        sizes[id]=size;
        total+=size;
        if ((filter==1 && !file.generated) || (filter==2 && file.generated) || (type && category(file)!=type) ||
            !lowerCase(file.name).contains(lowerCase(search))) continue;
        items.push_back(&file);
    }
    std::ranges::sort(items,[&](auto* a,auto* b){
        if (sort==1) return lowerCase(a->name)<lowerCase(b->name);
        if (sort==2) return sizes[a->id]>sizes[b->id];
        return sort==3?a->created<b->created:a->created>b->created;
    });
    std::erase_if(selected,[&](auto& id){return std::ranges::none_of(items,[&](auto* f){return f->id==id;});});
    ImGui::TextDisabled("%zu files    %s used    %zu selected",items.size(),sizeLabel(total).c_str(),selected.size());
    if (ImGui::SmallButton("Select all")) for (auto* f:items) selected.insert(f->id);
    beside();
    if (ImGui::SmallButton("Clear")) selected.clear();
    if (!selected.empty()) {
        FileIds ids(selected.begin(),selected.end());
        beside();
        if (ImGui::SmallButton("Reuse selected")) for (auto& id:ids) reuse(id);
        beside();
        if (ImGui::SmallButton("Save as...")) {targets=ids;choose(Picker::Export);}
        bool supported=std::ranges::all_of(ids,[&](auto& id){return importable(vault.byId(id).name);});
        ImGui::BeginDisabled(!supported);
        if (ImGui::SmallButton("Import to Library")) open(Action::Import,ids);
        ImGui::EndDisabled();
        if (!supported && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("One or more selected formats have no Library importer.");
        if (ids.size()==1) {
            beside();
            if (ImGui::SmallButton("Rename")) open(Action::Rename,ids);
        }
        beside();
        if (ImGui::SmallButton("Delete")) open(Action::Delete,ids);
    }
    ImGui::TextDisabled("Sharing the Vault also shares chat history.");
    if (ImGui::BeginChild("##vaultItems")) {
        if (items.empty()) ImGui::TextWrapped("No matching files. Drop files onto Ember to attach them to a conversation.");
        int cols=grid?std::clamp(int(width/160),1,12):1;
        if (ImGui::BeginTable("##vaultGrid",cols,ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInner)) {
            for (auto* file:items) {
                ImGui::TableNextColumn();
                ImGui::PushID(file->id.c_str());
                try { drawItem(*file,true,grid); } catch (...) { ImGui::TextDisabled("Preview unavailable"); }
                ImGui::Spacing();
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

void Browser::clear()
{
    closePreview();
    for (auto& [id,entry]:cache) if (entry.id) Graphics::destroy(entry.id);
    for (auto id:retired) Graphics::destroy(id);
    cache.clear();
    retired.clear();
}

void Browser::closePreview()
{
    if (full.id) retired.push_back(full.id);
    full={}; pictureData={}; model.reset();
    media.stop();
    content.clear(); viewId.clear(); transcript.Reset();
    jsonPreview.reset(); jsonError.clear();
    page=pages=0;
    zoom=1; panX=panY=0; yaw=.55f; pitch=.34f;
}

void Browser::upload(Picture pic)
{
    if (full.id) retired.push_back(full.id);
    full={};
    pictureData=std::move(pic);
    full={Graphics::createTexture(pictureData.width,pictureData.height,pictureData.rgba.data()),pictureData.width,pictureData.height};
}
void Browser::preview(File& file)
{
    closePreview();
    viewId=file.id;
    auto path=vault.path(file);
    auto ext=extension(file.name);
    if (imageFile(file.name)) upload(picture(path));
    else if (modelFile(file.name)) {
        model=std::make_unique<MeshPreview>(path);
        upload(model->render(720,yaw,pitch));
    } else if (ext==".pdf") upload(pdfPage(path,0,pages));
    else if (archiveFile(file.name)) content=describeDocument(path);
    else if (textFile(file.name)) {
        if (fs::file_size(path)>2*1024*1024) throw std::runtime_error("Text preview exceeds 2 MiB. Save a copy to view externally.");
        content=GameFiles::read(path);
        if (ext==".json") {
            jsonPreview=std::make_shared<TextEditor>();
            jsonPreview->SetLanguage(TextEditor::LookupLanguage("JSON"));
            jsonPreview->SetText(content);
            jsonPreview->SetReadOnlyEnabled(true);
            jsonError=JsonDocument::Validate(content,jsonPreview.get());
        }
    }
}

void Browser::drawCanvas()
{
    ImGui::TextDisabled("%s",model?"Drag to orbit   Scroll to zoom":"Drag to pan   Scroll to zoom");
    auto pos=ImGui::GetCursorScreenPos();
    auto room=ImGui::GetContentRegionAvail();
    room.x=ImMax(room.x,10.f);room.y=ImMax(60.f,room.y-ImGui::GetFrameHeightWithSpacing()*3);
    ImGui::InvisibleButton("##canvas",room);
    if (ImGui::IsItemHovered()) zoom=std::clamp(zoom*powf(1.15f,ImGui::GetIO().MouseWheel),.1f,16.f);
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) {
        auto delta=ImGui::GetIO().MouseDelta;
        if (model && (delta.x || delta.y)) {
            yaw+=delta.x*.01f;pitch+=delta.y*.01f;
            upload(model->render(720,yaw,pitch));
        } else {panX+=delta.x;panY+=delta.y;}
    }
    auto scale=ImMin(room.x/full.w,room.y/full.h)*zoom;
    auto half=ImVec2(float(full.w),float(full.h))*(scale*.5f);
    auto center=pos+room*.5f+ImVec2(panX,panY);
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(pos,pos+room,true);
    draw->AddImage(Graphics::uiTexture(full.id),center-half,center+half);
    draw->PopClipRect();
}

void Browser::capturePreview(const Screenshot& shot)
{
    if (!vault.enabled() || shot.image.bytes.empty() || !shot.captureId) return;
    auto& chat=chats.current();
    if (shot.source & ~(ai.permissions() | chat.turns.back().plan.once)) return;
    auto& entry=cache["internal/"+std::to_string(shot.captureId)];
    try {
        if (!entry.frame) {
            entry.frame=lastFrame;
            auto pic=decode(shot.image.bytes,512);
            if (!pic.width || !pic.height) return;
            entry.id=Graphics::createTexture(pic.width,pic.height,pic.rgba.data());
            entry.w=pic.width;
            entry.h=pic.height;
        }
        entry.frame=lastFrame;
        if (!entry.id) return;
        float scale=std::min({1.f,ImMax(1.f,ImGui::GetContentRegionAvail().x)/entry.w,7.f*ImGui::GetFontSize()/entry.h});
        ImGui::Image(Graphics::uiTexture(entry.id),{entry.w*scale,entry.h*scale});
        ImGui::SetItemTooltip("%s  |  Click to enlarge",shot.image.name.c_str());
        if (ImGui::IsItemClicked()) {
            closePreview();
            upload(decode(shot.image.bytes));
            if (full.id) pending=Action::Capture;
        }
    } catch (...) { ImGui::TextDisabled("Preview unavailable"); }
}

void Browser::drawPreview(File& file)
{
    if (viewId!=file.id) preview(file);
    const auto name=file.asset.empty()?file.name:utf8(vault.path(file).filename());
    ImGui::TextWrapped("%s    v%d%s",name.c_str(),file.version,file.asset.empty()?"":"    In Library");
    if (ImGui::BeginCombo("##versions","Versions")) {
        for (auto& [id,f]:vault.files) if (f.family==file.family) {
            ImGui::PushID(id.c_str());
            if (ImGui::Selectable(("v"+std::to_string(f.version)+"   "+f.name).c_str(),id==viewId)) targets={id};
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    beside(130);
    if (file.asset.empty() && ImGui::SmallButton("Restore as new")) {
        auto& copy=vault.restore(file);
        targets={copy.id};
        for (auto& t:chats.current().turns)
            if (std::ranges::contains(t.generated,file.id)) { t.generated.push_back(copy.id);break; }
        chats.saveVault();
    }
    if (full.id) {
        if (pages) {
            int p=page+1;
            if (ImGui::SliderInt("Page",&p,1,pages)) {page=p-1;upload(pdfPage(vault.path(file),page,pages));}
        }
        if (ImGui::SmallButton("Reset zoom")) { zoom=1; panX=panY=0; }
        beside();
        if (ImGui::SmallButton("Copy image")) pictureData.copy();
        if (imageFile(file.name)) {
            auto step=[&](int direction) {
                FileIds images;
                for (auto& [id,item]:vault.files) if (imageFile(item.name)) images.push_back(id);
                std::ranges::sort(images,[&](auto& a,auto& b){return vault.byId(a).created<vault.byId(b).created;});
                int i=int(std::ranges::find(images,file.id)-images.begin());
                targets={images[(i+direction+int(images.size()))%int(images.size())]};
            };
            beside();
            if (ImGui::SmallButton("Previous") || ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(-1);
            beside();
            if (ImGui::SmallButton("Next") || ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(1);
        }
        drawCanvas();
    } else if (jsonPreview) {
        JsonDocument::Status(jsonError);
        jsonPreview->Render("##jsonPreview",{0,-3*ImGui::GetFrameHeightWithSpacing()});
    } else if (!content.empty()) {
        if (ImGui::BeginChild("##content",{0,-3*ImGui::GetFrameHeightWithSpacing()})) {
            const auto ext=extension(file.name);
            if (ext==".md" || ext==".markdown" || textFile(file.name)) {
                transcript.Begin();
                const bool code=ext!=".md" && ext!=".markdown" && ext!=".txt" && ext!=".log";
                // Unlinked Markdown resolves images relative to Assets. TXT only needs its filename.
                std::string document;
                if (ext==".txt") document=file.name;
                else if (!file.asset.empty()) document=utf8(vault.path(file));
                transcript.Message(0,false,code?"```"+ext+"\n"+content+"\n```":content, nullptr, document);
                transcript.End();
            } else ImGui::TextWrapped("%s",content.c_str());
        }
        ImGui::EndChild();
    } else {
        const auto ext=extension(file.name);
        ImGui::TextWrapped("%s",vault.describe(file,ai.active()).c_str());
        if (ext==".mp3" || ext==".wav" || ext==".mp4" || ext==".webm" || ext==".wmv" || ext==".avi" || ext==".m4a") {
            if (ImGui::Button("Play in media window")) media.play(vault.path(file));
            beside();
            if (ImGui::Button("Stop")) media.stop();
        }
    }
    if (ImGui::SmallButton("Reuse")) { reuse(file.id);ImGui::CloseCurrentPopup();closePreview(); }
    beside();
    if (ImGui::SmallButton("Save as...")) choose(Picker::Export);
    beside(140);
    if (file.asset.empty() && importable(file.name) && ImGui::SmallButton("Import to Library")) {
        ImGui::CloseCurrentPopup();closePreview();open(Action::Import,{file.id});
    }
    if (!file.asset.empty() && ImGui::SmallButton("Show in Library")) {
        auto path=vault.resolve(file.asset);
        if (path.empty()) throw std::runtime_error("The Library file is missing.");
        vault.reveal(path);
        ImGui::CloseCurrentPopup();
        closePreview();
    }
}

void Browser::drawModal()
{
    static constexpr const char* titles[]={"","Preview","Import to Library","Delete files?","Rename file",
        "Continue with another model","Save to Vault","Retry task?","Review attachments","Screenshot"};
    if (pending!=Action::None) {
        active=std::exchange(pending,Action::None);
        problem.clear();
        ImGui::OpenPopup(titles[int(active)]);
        if (active==Action::Branch && ai.active()) choice=*ai.active();
    }
    if (active==Action::None) return;
    auto size=ImGui::GetWindowViewport()->WorkSize;
    const bool previewing=active==Action::Preview || active==Action::Capture;
    if (previewing) ImGui::SetNextWindowSize({ImMin(1050.f,size.x*.88f),size.y*.86f},ImGuiCond_Appearing);
    else ImGui::SetNextWindowSize({ImMin(460.f,size.x*.92f),0},ImGuiCond_Always);
    if (!ImGui::BeginPopupModal(titles[int(active)],nullptr,ImGuiWindowFlags_NoSavedSettings)) {
        closePreview(); active=Action::None; return;
    }
    bool done=false;
    try {
        if (active==Action::Capture) {
            if (ImGui::SmallButton("Reset zoom")) { zoom=1; panX=panY=0; }
            beside();
            if (ImGui::SmallButton("Copy image")) pictureData.copy();
            drawCanvas();
        }
        if (active==Action::Preview) drawPreview(vault.byId(targets.front()));
        if (active==Action::Review) {
            const auto& chat=chats.current();
            if (conversation!=chat.id || chat.attached!=targets || !chat.matches(ai.active()))
                throw std::runtime_error("The chat or its attachments changed. Cancel and review them again.");
            ImGui::TextWrapped("Ember will send only the listed content for each file to %s.",chat.endpoint.c_str());
            for (auto& id:targets) {
                auto& file=vault.byId(id);
                ImGui::TextWrapped("%s    %s",file.name.c_str(),vault.describe(file,ai.active()).c_str());
            }
            if (ImGui::Button("Send as shown")) done=chats.send();
        }
        if (active==Action::Retry) {
            ImGui::TextWrapped("Retry the original request? Completed steps may run again. Image generation requires fresh approval.");
            if (ImGui::Button("Retry request") && conversation==chats.current().id) done=chats.send(true);
        }
        if (active==Action::Branch) {
            ImGui::TextWrapped("The new chat will share prior messages and references. Sending will share eligible history with the selected server.");
            if (ImGui::BeginCombo("Profile",choice.name.c_str())) {
                for (auto& p:ai.profiles()) if (ImGui::Selectable(p.name.c_str())) choice=p;
                ImGui::EndCombo();
            }
            ImGui::TextWrapped("%s",choice.endpoint.c_str());
            ImGui::InputText("Model ID",&choice.model);
            if (choice.models && ImGui::BeginCombo("Models","Choose model")) {
                for (auto& [id,info]:*choice.models) if (ImGui::Selectable(id.c_str())) choice.model=id;
                ImGui::EndCombo();
            }
            if (!choice.model.empty() && ImGui::Button("Create branch")) {
                choice.reasoning.clear();
                if (!supportsTemperature(choice)) choice.temperature=-1;
                problem=ai.save(choice,{},false,true);
                if (problem.empty()) { chats.branch(conversation);done=true;visible=false; }
            }
        }
        if (active==Action::Delete) {
            ImGui::TextWrapped("Delete %zu file(s) from the Vault? They will be unavailable in every chat. Library assets are kept.",targets.size());
            if (ImGui::Button("Delete permanently")) {
                for (auto& id:targets) if (vault.files.contains(id)) vault.erase(id);
                selected.clear(); chats.saveVault(); done=true;
            }
        }
        if (active==Action::Rename || active==Action::Snippet || active==Action::Import) {
            if (active==Action::Import) {
                ImGui::TextWrapped("Move %zu file(s) to the Library. Only successfully imported files leave the Vault.",targets.size());
                ImGui::InputText("Folder",&folder);
                if (ImGui::Button("Choose folder...")) choose(Picker::Destination);
                if (targets.size()>1) for (auto& id:targets) ImGui::BulletText("%s",vault.byId(id).name.c_str());
            }
            if (active!=Action::Import || targets.size()==1) ImGui::InputText("Filename",&filename);
            if (active==Action::Snippet && ImGui::Button("Save")) {
                auto& chat=chats.current();
                if (chat.id!=conversation) throw std::runtime_error("The active chat changed.");
                chats.deliver(chat,chat.turns.at(turnIndex),filename,body);
                body.clear();done=true;
            }
            if (active==Action::Rename && ImGui::Button("Rename")) {
                vault.rename(vault.byId(targets.front()),filename);
                chats.saveVault();done=true;
            }
            if (active==Action::Import) {
                bool code=std::ranges::any_of(targets,[&](auto& id){return sourceCode(vault.byId(id).name);});
                if (code) ImGui::TextWrapped("Scripts and shaders may compile and execute. Review the source before importing.");
                ImGui::BeginDisabled(chosen.valid());
                bool confirm=ImGui::Button("Confirm import");
                ImGui::EndDisabled();
                if (confirm) {
                    if (targets.size()==1 && !validFileName(filename)) throw std::runtime_error("Choose a valid filename.");
                    for (auto& id:targets) {
                        auto& f=vault.byId(id);
                        if (f.asset.empty()) chats.transfer(id,folder+"/"+(targets.size()==1?filename:f.name));
                    }
                    selected.clear();done=true;
                }
            }
        }
    } catch (const std::system_error&) { problem="Check the file location, available space and write permissions."; }
      catch (const Json::exception&) { problem="The file or its Library metadata could not be verified."; }
      catch (const std::exception& e) { problem=e.what(); }
      catch (...) { problem="This file could not be opened."; }
    if (!problem.empty()) ImGui::TextWrapped("%s",problem.c_str());
    beside();
    if (ImGui::Button(previewing?"Close":"Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) done=true;
    if (done) { ImGui::CloseCurrentPopup();closePreview();active=Action::None;problem.clear(); }
    ImGui::EndPopup();
}
}

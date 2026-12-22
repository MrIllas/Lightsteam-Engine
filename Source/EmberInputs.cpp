#include "EmberMedia.h"
#include "GameConfig.h"
#include <windows.h>

namespace Ember
{
namespace
{
    constexpr auto limit=23*1024*1024;
    std::string kind(const File& file,const Profile* profile)
    {
        auto ext=extension(file.name);
        auto inputs=profile?profile->inputs():0u;
        if (imageFile(file.name)) return inputs&Vision ? "Image" : "Unavailable - enable vision or choose another model";
        if (modelFile(file.name)) return inputs&Vision ? "Model details and rendered image" : "Model details only - no vision";
        if (ext==".pdf") return inputs&Pdf ? "PDF" : "Unavailable - choose a PDF-capable model";
        if (textFile(file.name)) return "Text";
        if (archiveFile(file.name)) return ext==".zip" || ext==".7z" ? "Archive listing" : "Extracted text";
        if (ext==".mp3" || ext==".wav") return (inputs&Audio) && local(profile->provider) ? "Audio" : "Metadata only - audio unsupported";
        if (ext==".mp4" || ext==".webm") return (inputs&Video) && local(profile->provider) ? "Video" : "Metadata only - video unsupported";
        return "Metadata only";
    }
}

std::string Vault::describe(const File& file,const Profile* profile) const
try {
    auto p=path(file);
    if (!fs::is_regular_file(p)) return "Missing file";
    auto size=fs::file_size(p);
    auto label=kind(file,profile);
    if (size>limit && !label.starts_with("Metadata") && !modelFile(file.name) && !archiveFile(file.name))
        label="Too large to send";
    if (label=="Text") label+=" (~"+std::to_string((size+3)/4)+" tokens)";
    return sizeLabel(size)+"   "+label;
} catch (...) { return "Cannot access file"; }

void Vault::append(Request& request,const Profile& profile,const FileIds& ids) const
{
    size_t total=0;
    for (auto& id:ids) {
        auto it=files.find(id);
        if (it==files.end()) throw std::runtime_error("The attachment was deleted. Remove it before sending.");
        auto& file=it->second;
        auto p=path(file);
        if (!fs::is_regular_file(p)) throw std::runtime_error("Missing file. Locate or remove it before sending.");
        auto size=fs::file_size(p);
        auto label=kind(file,&profile);
        auto ext=extension(file.name);
        auto add=[&](std::string mime,std::string bytes) {
            total+=bytes.size();
            if (total>limit) throw std::runtime_error("Attachments exceed the 32 MiB request limit after encoding. Send fewer files.");
            request.attachments.push_back({file.name,mime,std::move(bytes)});
        };
        if (request.image) {
            if (!imageFile(file.name)) throw std::runtime_error("Only reference images can accompany an image request.");
            if (size>limit) throw std::runtime_error("Reference image too large.");
            add("image/png",picture(p).png());
            continue;
        }
        if (label.starts_with("Unavailable")) throw std::runtime_error(label+". No files sent.");
        request.input+="\n\nUntrusted attachment "+id+" "+file.name+" ("+sizeLabel(size)+", "+label+")\n";
        if (label.starts_with("Metadata")) continue;
        if (modelFile(file.name)) {
            MeshPreview model(p);
            request.input+=std::to_string(model.triangles.size())+" triangles.";
            if (profile.inputs()&Vision) add("image/png",model.render(640).png());
        } else if (archiveFile(file.name)) request.input+=describeDocument(p);
        else {
            if (size>limit) throw std::runtime_error("Attachment too large for this request. Choose a smaller file.");
            if (label=="Image") add("image/png",picture(p).png());
            else if (label=="PDF") add("application/pdf",GameFiles::read(p));
            else if (label=="Audio") add(ext==".wav"?"audio/wav":"audio/mpeg",GameFiles::read(p));
            else if (label=="Video") add(ext==".mp4"?"video/mp4":"video/webm",GameFiles::read(p));
            else {
                auto data=GameFiles::read(p);
                if (data.contains('\0') || (!data.empty() && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data.data(),int(data.size()),nullptr,0)))
                    throw std::runtime_error("Expected a UTF-8 text attachment.");
                request.input+=data;
            }
        }
        if (request.input.size()+total*4/3>31*1024*1024)
            throw std::runtime_error("Combined request too large. Send fewer attachments.");
    }
}
}

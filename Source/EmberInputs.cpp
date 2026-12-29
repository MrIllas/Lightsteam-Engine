#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif
#include "EmberContext.h"
#include "EmberMedia.h"
#include "GameConfig.h"
#include "ModuleFileSystem.h"
#ifdef _WIN32
#include <windows.h>
#else

static bool ValidText(const std::string& data)
{
	auto str = CFStringCreateWithBytes(nullptr, (const UInt8*)data.data(), data.size(), kCFStringEncodingUTF8, false);
	if (!str) return false;
	CFRelease(str);
	return true;
}
#endif

namespace Ember
{
	namespace
	{
		constexpr auto limit = 23 * 1024 * 1024;
	}
	std::string ContentKind(const File& file, const Profile* profile)
	{
		auto ext = Extension(file.name);
		auto inputs = profile ? profile->Inputs() : 0u;
		if (ImageFile(file.name)) return inputs & Vision ? "Image" : "Metadata only - this model does not accept images";
		if (ModelFile(file.name)) return inputs & Vision ? "Model details and rendered image" : "Model details only - no vision";
		if (ext == ".pdf") return inputs & Pdf ? "PDF" : "Metadata only - this model does not accept PDFs";
		if (TextFile(file.name)) return "Text";
		if (ArchiveFile(file.name)) return ext == ".zip" || ext == ".7z" ? "Archive listing" : "Extracted text";
		if (ext == ".mp3" || ext == ".wav") return (inputs & Audio) && Local(profile->provider) ? "Audio" : "Metadata only - audio unsupported";
		if (ext == ".mp4" || ext == ".webm") return (inputs & Video) && Local(profile->provider) ? "Video" : "Metadata only - video unsupported";
		return "Metadata only";
	}

	std::string Vault::Describe(const File& file, const Profile* profile) const
	try
	{
		auto p = Path(file);
		if (!fs::is_regular_file(p)) return "Missing file";
		auto size = fs::file_size(p);
		auto label = ContentKind(file, profile);
		if (size > limit && !label.starts_with("Metadata") && !ModelFile(file.name) && !ArchiveFile(file.name))
		{
			label = "Too large to send";
		}
		if (label == "Text") label += " (~" + std::to_string((size + 3) / 4) + " tokens)";
		return SizeLabel(size) + "   " + label;
	}
	catch (...)
	{
		return "Cannot access file";
	}

	void Vault::Append(Request& request, const Profile& profile, const FileIds& ids) const
	{
		size_t total = 0;
		for (auto& id : ids)
		{
			auto it = files.find(id);
			if (it == files.end()) throw std::runtime_error("The attachment was deleted. Remove it before sending.");
			auto& file = it->second;
			auto p = Path(file);
			if (!fs::is_regular_file(p)) throw std::runtime_error("Missing file. Locate or remove it before sending.");
			if (!file.asset.empty() && !FileSystemProperties::Instance()->CanAIRead(Utf8(p)))
			{
				throw std::runtime_error("This attachment is now in a folder that is not available to Ember.");
			}
			AppendContent(request, profile, file, p, total);
		}
	}

	void AppendContent(Request& request, const Profile& profile, const File& file, const fs::path& p, size_t& total)
	{
		auto size = fs::file_size(p);
		auto label = ContentKind(file, &profile);
		auto ext = Extension(file.name);
		auto add = [&](std::string mime, std::string bytes)
		{
			total += bytes.size();
			if (total > limit) throw std::runtime_error("Attachments exceed the 32 MiB request limit after encoding. Send fewer files.");
			request.attachments.push_back({file.name, mime, std::move(bytes)});
		};
		if (request.image)
		{
			if (!ImageFile(file.name)) throw std::runtime_error("Only reference images can accompany an image request.");
			if (size > limit) throw std::runtime_error("Reference image too large.");
			add("image/png", LoadPicture(p).Png());
			return;
		}
		const auto text = request.input.size(), first = request.attachments.size();
		request.input += "\n\nUntrusted attachment " + file.id + " " + file.name + " (" + SizeLabel(size) + ", " + label + ")\n";
		if (label.starts_with("Metadata"))
		{
			request.input += "The file contents were not sent. Tell the user you cannot read this file and why.\n";
			RecordAttachment(request, file.name, request.input.size() - text, first);
			return;
		}
		if (ModelFile(file.name))
		{
			MeshPreview model(p);
			request.input += std::to_string(model.triangles.size()) + " triangles.";
			if (profile.Inputs() & Vision) add("image/png", model.Render(640).Png());
		}
		else if (ArchiveFile(file.name)) request.input += DescribeDocument(p);
		else
		{
			if (size > limit) throw std::runtime_error("Attachment too large for this request. Choose a smaller file.");
			if (label == "Image") add("image/png", LoadPicture(p).Png());
			else if (label == "PDF") add("application/pdf", GameFiles::Read(p));
			else if (label == "Audio") add(ext == ".wav" ? "audio/wav" : "audio/mpeg", GameFiles::Read(p));
			else if (label == "Video") add(ext == ".mp4" ? "video/mp4" : "video/webm", GameFiles::Read(p));
			else
			{
				auto data = GameFiles::Read(p);
#ifdef _WIN32
				if (data.contains('\0') || (!data.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), int(data.size()), nullptr, 0)))
#else
				if (data.contains('\0') || (!data.empty() && !ValidText(data)))
#endif
				{
					throw std::runtime_error("Expected a UTF-8 text attachment.");
				}
				request.input += data;
			}
		}
		if (request.input.size() + total * 4 / 3 > 31 * 1024 * 1024)
		{
			throw std::runtime_error("Combined request too large. Send fewer attachments.");
		}
		RecordAttachment(request, file.name, request.input.size() - text, first);
	}
}

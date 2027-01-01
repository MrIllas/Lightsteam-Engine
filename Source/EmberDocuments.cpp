#include "EmberMedia.h"
#include "LSUUID.h"
#include <PhysFS/include/physfs.h>
#include <PugiXml/src/pugixml.hpp>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <future>
#include <algorithm>
#pragma comment(lib, "windowsapp.lib")

namespace Ember
{
	Picture PdfPage(const fs::path& path, int page, int& pages)
	{
		std::string bytes = std::async(std::launch::async, [&]
		{
			using namespace winrt::Windows;
			winrt::init_apartment();
			struct End
			{
				~End()
				{
					winrt::uninit_apartment();
				}
			} end;
			winrt::Windows::Storage::StorageFile file = Storage::StorageFile::GetFileFromPathAsync(fs::absolute(path).wstring()).get();
			winrt::Windows::Data::Pdf::PdfDocument doc = Data::Pdf::PdfDocument::LoadFromFileAsync(file).get();
			pages = doc.PageCount();
			winrt::Windows::Data::Pdf::PdfPage current = doc.GetPage(page);
			Storage::Streams::InMemoryRandomAccessStream output;
			Data::Pdf::PdfPageRenderOptions settings;
			settings.DestinationWidth(1500);
			current.RenderToStreamAsync(output, settings).get();
			current.Close();
			if (output.Size() > 32 * 1024 * 1024)
				throw std::runtime_error("PDF page too large.");
			Storage::Streams::DataReader reader(output.GetInputStreamAt(0));
			std::string data(reader.LoadAsync(uint32_t(output.Size())).get(), '\0');
			reader.ReadBytes({(uint8_t*)data.data(), (uint8_t*)data.data() + data.size()});
			return data;
		}).get();
		return Decode(bytes);
	}

	std::string DescribeDocument(const fs::path& path)
	{
		const std::string suffix = Extension(Utf8(path));
		bool listing = suffix == ".zip" || suffix == ".7z";
		std::string file = Utf8(fs::absolute(path));
		const std::string mount = "__ember_" + LS_UUID::Generate();
		if (!PHYSFS_isInit() || !PHYSFS_mount(file.c_str(), mount.c_str(), 1))
		{
			throw std::runtime_error("Cannot open this document or archive.");
		}
		struct Close
		{
			const std::string& file;
			~Close()
			{
				PHYSFS_unmount(file.c_str());
			}
		} close{file};
		std::string text;
		size_t entries = 0, expanded = 0;
		auto visit = [&](auto& self, const std::string& base, int depth) -> void
		{
			if (depth > 24)
				throw std::runtime_error("Archive nesting limit exceeded.");
			std::string folder = mount + "/" + base;
			std::unique_ptr<char*, decltype(&PHYSFS_freeList)> names(PHYSFS_enumerateFiles(folder.c_str()), PHYSFS_freeList);
			if (!names)
				throw std::runtime_error("Cannot list the archive.");
			for (char** list = names.get(); *list; ++list)
			{
				if (++entries > 10000)
					throw std::runtime_error("Too many archive entries.");
				std::string entry = base + *list, absolute = mount + "/" + entry;
				PHYSFS_Stat stat{};
				if (!PHYSFS_stat(absolute.c_str(), &stat))
					continue;
				if (stat.filetype == PHYSFS_FILETYPE_DIRECTORY)
				{
					self(self, entry + "/", depth + 1);
					continue;
				}
				if (listing)
				{
					text += entry + "    " + SizeLabel(stat.filesize) + "\n";
					continue;
				}
				if (!entry.ends_with(".xml") ||
					!(entry == "word/document.xml" || entry.starts_with("ppt/slides/slide") || entry == "xl/sharedStrings.xml" ||
						entry.starts_with("xl/worksheets/sheet")))
					continue;
				if (stat.filesize < 0 || (expanded += stat.filesize) > 16 * 1024 * 1024)
				{
					throw std::runtime_error("Document exceeds the text extraction limit.");
				}
				std::unique_ptr<PHYSFS_File, decltype(&PHYSFS_close)> stream(PHYSFS_openRead(absolute.c_str()), PHYSFS_close);
				std::string xml(size_t(stat.filesize), '\0');
				if (!stream || PHYSFS_readBytes(stream.get(), xml.data(), xml.size()) != stat.filesize)
				{
					throw std::runtime_error("Incomplete document.");
				}
				pugi::xml_document document;
				if (!document.load_buffer(xml.data(), xml.size()))
					throw std::runtime_error("Invalid document XML.");
				text += "\n" + entry + "\n";
				struct Walker : pugi::xml_tree_walker
				{
					std::string* out;
					bool for_each(pugi::xml_node& node) override
					{
						std::string_view tag = node.name();
						if (tag == "w:p" || tag == "a:p" || tag == "row")
							*out += "\n";
						if (tag == "w:t" || tag == "a:t" || tag == "t" || tag == "v")
						{
							*out += node.child_value();
							*out += " ";
						}
						return true;
					}
				} walker;
				walker.out = &text;
				document.traverse(walker);
			}
		};
		visit(visit, "", 0);
		if (text.empty())
			throw std::runtime_error("No readable content found.");
		return text;
	}
}

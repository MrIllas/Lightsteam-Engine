#include "../../EmberMedia.h"
#include "../../GameConfig.h"
#include <DevIL/include/il.h>
#import <AppKit/AppKit.h>
#import <PDFKit/PDFKit.h>
#import <AVKit/AVKit.h>
#import <AVFoundation/AVFoundation.h>

namespace Ember
{
	std::string Base64(std::string_view bytes)
	{
		if (bytes.empty()) throw std::runtime_error("Cannot encode empty data.");
		NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
		return [data base64EncodedStringWithOptions:0].UTF8String;
	}

	std::string Unbase64(std::string_view bytes)
	{
		auto encoded = [NSData dataWithBytes:bytes.data() length:bytes.size()];
		auto decoded = [[NSData alloc] initWithBase64EncodedData:encoded options:0];
		if (!decoded.length) throw std::runtime_error("Invalid encoded file.");
		return {static_cast<const char*>(decoded.bytes), decoded.length};
	}

	static Picture Pixels(CGImageRef image, int limit)
	{
		if (!image || limit < 1) throw std::runtime_error("Invalid image.");
		double w = CGImageGetWidth(image), h = CGImageGetHeight(image);
		if (!w || !h || w*h > 100000000) throw std::runtime_error("Invalid image dimensions.");
		auto scale = std::min(1.0, limit/std::max(w,h));
		Picture result{std::max(1,int(w*scale)), std::max(1,int(h*scale))};
		result.rgba.resize(size_t(result.width)*result.height*4);
		auto rgb = CGColorSpaceCreateDeviceRGB();
		auto context = CGBitmapContextCreate(result.rgba.data(), result.width, result.height, 8, result.width*4,
			rgb, kCGImageAlphaPremultipliedLast);
		CGColorSpaceRelease(rgb);
		if (!context) throw std::runtime_error("Cannot create image context.");
		CGContextDrawImage(context, CGRectMake(0,0,result.width,result.height), image);
		CGContextRelease(context);
		for (size_t i=0; i<result.rgba.size(); i+=4)
		{
			int alpha = result.rgba[i+3];
			if (alpha > 0 && alpha < 255)
				for (int c=0; c<3; ++c) result.rgba[i+c] = std::min(255, int(result.rgba[i+c])*255/alpha);
		}
		return result;
	}

	static NSBitmapImageRep* Bitmap(const unsigned char* data, int width, int height)
	{
		unsigned char* plane = const_cast<unsigned char*>(data);
		return [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:&plane pixelsWide:width pixelsHigh:height
			bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
			bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:width*4 bitsPerPixel:32];
	}

	Picture FileIcon(const std::string& filename)
	{
		auto image = [NSWorkspace.sharedWorkspace iconForFileType:[NSString stringWithUTF8String:filename.c_str()].pathExtension];
		return Pixels([image CGImageForProposedRect:nullptr context:nil hints:nil], 128);
	}

	Picture Decode(const std::string& data, int limit)
	{
		auto bytes = [NSData dataWithBytesNoCopy:const_cast<char*>(data.data()) length:data.size() freeWhenDone:NO];
		auto image = [[NSBitmapImageRep alloc] initWithData:bytes];
		return Pixels(image.CGImage, limit);
	}

	Picture LoadPicture(const fs::path& path, int limit)
	{
		auto data = GameFiles::Read(path);
		auto ext = Extension(Utf8(path));
		if (ext != ".dds" && ext != ".tga") return Decode(data, limit);
		struct Scope
		{
			ILuint id;
			Scope()
			{
				ilPushAttrib(IL_ORIGIN_BIT);
				ilEnable(IL_ORIGIN_SET);
				ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
				ilGenImages(1, &id);
				ilBindImage(id);
			}
			~Scope()
			{
				ilDeleteImages(1, &id);
				ilPopAttrib();
			}
		} scope;
		if (!ilLoadL(ext == ".tga" ? IL_TGA : IL_DDS, data.data(), ILuint(data.size())) || !ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
		{
			throw std::runtime_error("Invalid texture.");
		}
		auto w = ilGetInteger(IL_IMAGE_WIDTH), h = ilGetInteger(IL_IMAGE_HEIGHT);
		if (w <= 0 || h <= 0 || int64_t(w) * h > 100000000) throw std::runtime_error("Invalid texture dimensions.");
		return Pixels(Bitmap(ilGetData(), w, h).CGImage, limit);
	}

	std::string Picture::Png() const
	{
		auto bytes = [Bitmap(rgba.data(), width, height) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
		if (!bytes.length) throw std::runtime_error("Cannot encode PNG.");
		return {static_cast<const char*>(bytes.bytes), bytes.length};
	}

	Picture Clipboard()
	{
		auto image = [[NSImage alloc] initWithPasteboard:NSPasteboard.generalPasteboard];
		return Pixels([image CGImageForProposedRect:nullptr context:nil hints:nil], 4096);
	}

	void Picture::Copy() const
	{
		auto data = Png();
		auto board = NSPasteboard.generalPasteboard;
		[board clearContents];
		if (![board setData:[NSData dataWithBytes:data.data() length:data.size()] forType:NSPasteboardTypePNG])
			throw std::runtime_error("Cannot copy picture.");
	}

	Picture PdfPage(const fs::path& path, int page, int& pages)
	{
		auto url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:false relativeToURL:nil];
		auto document = [[PDFDocument alloc] initWithURL:url];
		pages = int(document.pageCount);
		if (page < 0 || page >= pages) throw std::runtime_error("Cannot open PDF page.");
		auto image = [[document pageAtIndex:page] thumbnailOfSize:NSMakeSize(1500,2000) forBox:kPDFDisplayBoxMediaBox];
		return Pixels([image CGImageForProposedRect:nullptr context:nil hints:nil], 2000);
	}

	void MediaPlayer::Play(const fs::path& path, bool showWindow)
	{
		Stop();
		auto url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:false relativeToURL:nil];
		auto av = [AVPlayer playerWithURL:url];
		if (showWindow)
		{
			auto view = [[AVPlayerView alloc] initWithFrame:NSMakeRect(0,0,800,450)];
			view.player = av;
			auto panel = [NSWindow windowWithContentViewController:[NSViewController new]];
			panel.releasedWhenClosed = NO;
			panel.contentView = view;
			panel.title = url.lastPathComponent;
			[panel center];
			[panel makeKeyAndOrderFront:nil];
			window = (__bridge_retained void*)panel;
		}
		player = (__bridge_retained void*)av;
		[av play];
	}

	void MediaPlayer::Stop()
	{
		[(__bridge_transfer AVPlayer*)player pause];
		[(__bridge_transfer NSWindow*)window close];
		player = window = nullptr;
	}
}

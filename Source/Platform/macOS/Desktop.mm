#include "Desktop.h"
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <ImageIO/ImageIO.h>
#include <CoreServices/CoreServices.h>
#include <sys/mount.h>
#include <sys/file.h>
#include <atomic>
#include <thread>

namespace Mac
{
	static NSURL* URL(const std::filesystem::path& path)
	{
		return [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:false relativeToURL:nil];
	}

	void WriteBundle(const std::filesystem::path& contents, const std::string& product, const std::string& id,
		const std::string& version, const std::filesystem::path& icon)
	{
		@autoreleasepool
		{
			NSMutableDictionary* info = [@{
				@"CFBundleName": [NSString stringWithUTF8String:product.c_str()],
				@"CFBundleExecutable": @"LightsteamPlayer",
				@"CFBundlePackageType": @"APPL",
				@"CFBundleIdentifier": [@"games.lightsteam." stringByAppendingString:[NSString stringWithUTF8String:id.c_str()]],
				@"CFBundleVersion": @"1",
				@"CFBundleShortVersionString": [NSString stringWithUTF8String:version.c_str()],
				@"NSHighResolutionCapable": @YES
			} mutableCopy];
			if (!icon.empty())
			{
				auto image = [[NSImage alloc] initWithContentsOfURL:URL(icon)];
				if (!image) throw std::runtime_error("Cannot read the game icon.");
				auto dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)URL(contents / "Resources/Game.icns"),
					CFSTR("com.apple.icns"), 1, nullptr);
				if (!dest) throw std::runtime_error("Cannot create the game icon.");
				auto bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:512 pixelsHigh:512
					bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
					bytesPerRow:0 bitsPerPixel:0];
				[NSGraphicsContext saveGraphicsState];
				NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
				[image drawInRect:NSMakeRect(0,0,512,512)];
				[NSGraphicsContext restoreGraphicsState];
				CGImageDestinationAddImage(dest, bitmap.CGImage, nullptr);
				auto ok = CGImageDestinationFinalize(dest);
				CFRelease(dest);
				if (!ok) throw std::runtime_error("Cannot write the game icon.");
				info[@"CFBundleIconFile"] = @"Game.icns";
			}
			if (![info writeToURL:URL(contents / "Info.plist") atomically:YES])
				throw std::runtime_error("Cannot write game Info.plist.");
		}
	}

	bool Open(const std::filesystem::path& path, bool reveal)
	{
		auto workspace = [NSWorkspace sharedWorkspace];
		if (!reveal) return [workspace openURL:URL(path)];
		[workspace activateFileViewerSelectingURLs:@[URL(path)]];
		return true;
	}

	void GraphicsMemory(unsigned long long& budget, unsigned long long& used)
	{
		auto gpu = MTLCreateSystemDefaultDevice();
		budget = gpu.recommendedMaxWorkingSetSize;
		used = gpu.currentAllocatedSize;
	}

	bool Local(const std::filesystem::path& path)
	{
		struct statfs info{};
		return statfs(path.c_str(), &info) == 0 && (info.f_flags & MNT_LOCAL);
	}

	void Trash(const std::filesystem::path& path)
	{
		NSError* error = nil;
		if (![[NSFileManager defaultManager] trashItemAtURL:URL(path) resultingItemURL:nil error:&error])
			throw std::runtime_error(error.localizedDescription.UTF8String);
	}

	std::filesystem::path Home() { return NSHomeDirectory().fileSystemRepresentation; }

	std::shared_ptr<void> TryLock(const std::string& name)
	{
		auto path = std::filesystem::temp_directory_path() / ("Lightsteam-" + name + ".lock");
		int fd = open(path.c_str(), O_CLOEXEC | O_CREAT | O_NOFOLLOW | O_RDWR, 0600);
		if (fd < 0) throw std::system_error(errno, std::generic_category(), "Open lock");
		auto file = std::shared_ptr<int>(new int(fd), [](int* fd) { close(*fd); delete fd; });
		if (flock(fd, LOCK_EX | LOCK_NB) == 0) return file;
		if (errno == EWOULDBLOCK) return {};
		throw std::system_error(errno, std::generic_category(), "Lock");
	}

	Lock::Lock(const std::string& name)
	{
		for (int i = 0; i < 150; ++i)
		{
			if ((file = TryLock(name))) return;
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		throw std::runtime_error(name + " is busy. Please try again.");
	}

	struct Watch::Stream
	{
		FSEventStreamRef ref = nullptr;
		std::atomic_bool dirty{false};
		static void Notify(ConstFSEventStreamRef, void* context, size_t, void*, const FSEventStreamEventFlags*, const FSEventStreamEventId*)
		{
			static_cast<Stream*>(context)->dirty = true;
		}
	};

	Watch::Watch(const std::filesystem::path& path) : stream(std::make_unique<Stream>())
	{
		FSEventStreamContext context{0, stream.get(), nullptr, nullptr, nullptr};
		auto& ref = stream->ref;
		auto paths = @[URL(std::filesystem::absolute(path)).path];
		ref = FSEventStreamCreate(nullptr, Stream::Notify, &context, (__bridge CFArrayRef)paths,
			kFSEventStreamEventIdSinceNow, 0.15, kFSEventStreamCreateFlagWatchRoot);
		if (!ref) return;
		FSEventStreamSetDispatchQueue(ref, dispatch_get_main_queue());
		if (!FSEventStreamStart(ref))
		{
			FSEventStreamInvalidate(ref);
			FSEventStreamRelease(ref);
			ref = nullptr;
		}
	}

	Watch::~Watch()
	{
		if (auto ref = stream->ref)
		{
			FSEventStreamStop(ref);
			FSEventStreamInvalidate(ref);
			FSEventStreamRelease(ref);
		}
	}

	bool Watch::Changed(bool reset)
	{
		return !stream->ref || (reset ? stream->dirty.exchange(false) : stream->dirty.load());
	}
}

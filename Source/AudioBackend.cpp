#include "Tools/MiniaudioUtilities.h"
#include "BackgroundJobManager.h"
#include "PhysFS/include/physfs.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>

using namespace Audio;

namespace
{
	ma_result OpenFile(ma_vfs*, const char* path, ma_uint32 mode, ma_vfs_file* handle)
	{
		if (mode != MA_OPEN_MODE_READ)
			return MA_ACCESS_DENIED;
		*handle = PHYSFS_openRead(path);
		return *handle ? MA_SUCCESS : MA_DOES_NOT_EXIST;
	}

	ma_result CloseFile(ma_vfs*, ma_vfs_file handle)
	{
		return PHYSFS_close(static_cast<PHYSFS_File*>(handle)) ? MA_SUCCESS : MA_IO_ERROR;
	}

	ma_result ReadFileData(ma_vfs*, ma_vfs_file handle, void* output, size_t size, size_t* read)
	{
		int64_t count = PHYSFS_readBytes(static_cast<PHYSFS_File*>(handle), output, size);
		if (read)
			*read = count > 0 ? size_t(count) : 0;
		if (count < 0)
			return MA_IO_ERROR;
		return count || !size ? MA_SUCCESS : MA_AT_END;
	}

	ma_result SeekFile(ma_vfs*, ma_vfs_file handle, ma_int64 offset, ma_seek_origin origin)
	{
		PHYSFS_File* file = static_cast<PHYSFS_File*>(handle);
		ma_int64 start = 0;
		if (origin == ma_seek_origin_current)
			start = PHYSFS_tell(file);
		if (origin == ma_seek_origin_end)
			start = PHYSFS_fileLength(file);
		if (start < 0 || offset < -start || offset > INT64_MAX - start)
			return MA_BAD_SEEK;
		return PHYSFS_seek(file, start + offset) ? MA_SUCCESS : MA_BAD_SEEK;
	}

	ma_result TellFile(ma_vfs*, ma_vfs_file handle, ma_int64* cursor)
	{
		*cursor = PHYSFS_tell(static_cast<PHYSFS_File*>(handle));
		return *cursor >= 0 ? MA_SUCCESS : MA_IO_ERROR;
	}

	ma_result FileInfo(ma_vfs*, ma_vfs_file handle, ma_file_info* info)
	{
		int64_t length = PHYSFS_fileLength(static_cast<PHYSFS_File*>(handle));
		if (length < 0)
			return MA_IO_ERROR;
		info->sizeInBytes = length;
		return MA_SUCCESS;
	}

	ma_vfs* ArchiveFiles()
	{
		static ma_vfs_callbacks callbacks{OpenFile, nullptr, CloseFile, ReadFileData, nullptr, SeekFile, TellFile, FileInfo};
		return &callbacks;
	}

	// miniaudio reads narrow paths in the ANSI code page. Engine paths are UTF-8.
	ma_result OpenNativeFile(ma_vfs* files, const char* path, ma_uint32 mode, ma_vfs_file* handle)
	{
		const std::filesystem::path native(reinterpret_cast<const char8_t*>(path));
		return ma_vfs_open_w(files, native.c_str(), mode, handle);
	}

	ma_vfs* NativeFiles()
	{
		static ma_default_vfs files = []
		{
			ma_default_vfs native{};
			ma_default_vfs_init(&native, nullptr);
			native.cb.onOpen = OpenNativeFile;
			return native;
		}();
		return &files;
	}

	void DeviceRead(ma_device* device, void* output, const void*, ma_uint32 frames)
	{
		Audio::Backend& backend = *static_cast<Backend*>(device->pUserData);
		float* samples = static_cast<float*>(output);
		if (backend.paused.load())
			return;
		std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		backend.Render(samples, frames);
		if (backend.silent.load())
			std::fill_n(samples, 2 * frames, 0.f);
		float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
		backend.milliseconds.store(ms);
		if (ms * backend.rate > 1000.f * frames)
			++backend.overruns;
	}

	void DeviceEvent(const ma_device_notification* event)
	{
		if (event->type == ma_device_notification_type_stopped)
			static_cast<Backend*>(event->pDevice->pUserData)->lost.store(true);
	}
}

ClipInfo Audio::Inspect(const std::string& path, size_t buckets)
{
	BackgroundJobManager::ThrowIfCancelled();
	ClipInfo info;
	ma_decoder decoder{};
	ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
	if (ma_decoder_init_vfs(NativeFiles(), path.c_str(), &config, &decoder) != MA_SUCCESS)
		return info;
	const std::unique_ptr<ma_decoder, decltype(&ma_decoder_uninit)> cleanup(&decoder, ma_decoder_uninit);
	ma_uint64 length = 0;
	ma_decoder_get_length_in_pcm_frames(&decoder, &length);
	info.rate = decoder.outputSampleRate;
	info.channels = decoder.outputChannels;
	if (info.rate > 0)
		info.seconds = double(length) / info.rate;
	if (length && buckets && info.channels > 0)
	{
		info.peaks.resize(buckets);
		std::vector<float> samples(4096 * info.channels);
		ma_uint64 cursor = 0, count = 0;
		while (cursor < length)
		{
			BackgroundJobManager::ThrowIfCancelled();
			ma_decoder_read_pcm_frames(&decoder, samples.data(), 4096, &count);
			if (!count)
				break;
			for (ma_uint64 i = 0; i < count; ++i)
			{
				float& peak = info.peaks[std::min<size_t>(buckets - 1, (cursor + i) * buckets / length)];
				for (int c = 0; c < info.channels; ++c)
					peak = std::max(peak, std::abs(samples[i * info.channels + c]));
			}
			cursor += count;
			BackgroundJobManager::ReportProgress(cursor, length);
		}
	}
	return info;
}

Playback::~Playback()
{
	if (loaded)
		ma_sound_uninit(&sound);
}

bool Playback::Open(
	ma_engine& engine, const std::string& file, const Json& options, const Json& effects, bool stream, bool async, double cursor)
{
	if (!rack.Open(engine, effects, options.value("mono", false)))
		return false;
	ma_sound_config cfg = ma_sound_config_init_2(&engine);
	cfg.pFilePath = file.c_str();
	cfg.pInitialAttachment = &rack.base;
	cfg.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
	if (stream)
		cfg.flags |= MA_SOUND_FLAG_STREAM;
	else if (options.value("load", "") != "Compressed in Memory")
		cfg.flags |= MA_SOUND_FLAG_DECODE;
	if (async)
		cfg.flags |= MA_SOUND_FLAG_ASYNC;
	unsigned rate = ma_engine_get_sample_rate(&engine);
	cfg.initialSeekPointInPCMFrames = ma_uint64(std::clamp(cursor, 0., 864000.) * rate);
	double begin = std::clamp(options.value("loopStart", 0.), 0., 864000.);
	double end = std::clamp(options.value("loopEnd", 0.), 0., 864000.);
	double duration = options.value("seconds", 0.);
	if (begin > 0 && end == 0)
		end = duration;
	if (end > begin && (duration <= 0 || end <= duration))
	{
		cfg.loopPointBegInPCMFrames = ma_uint64(begin * rate);
		cfg.loopPointEndInPCMFrames = ma_uint64(end * rate);
	}
	loaded = ma_sound_init_ex(&engine, &cfg, &sound) == MA_SUCCESS;
	return loaded;
}

Backend::~Backend()
{
	Disconnect();
	if (initialized)
		ma_engine_uninit(&engine);
}

bool Backend::Open(const Json& config, bool packed)
{
	rate = std::clamp(config.value("rate", 48000), 8000, 192000);
	buffer = std::clamp(config.value("buffer", 512), 64, 4096);
	ma_engine_config cfg = ma_engine_config_init();
	cfg.noDevice = true;
	cfg.sampleRate = rate;
	cfg.channels = 2;
	cfg.preMixStackSizeInBytes = 1024 * 1024;
	cfg.pResourceManagerVFS = packed ? ArchiveFiles() : NativeFiles();
	initialized = ma_engine_init(&cfg, &engine) == MA_SUCCESS;
	return initialized;
}

bool Backend::Connect()
{
	Disconnect();
	ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
	cfg.playback.channels = 2;
	cfg.playback.format = ma_format_f32;
	cfg.sampleRate = rate;
	cfg.periodSizeInFrames = buffer;
	cfg.dataCallback = DeviceRead;
	cfg.notificationCallback = DeviceEvent;
	cfg.pUserData = this;
	lost.store(false);
	if (ma_device_init(nullptr, &cfg, &device) != MA_SUCCESS)
		return false;
	if (device.playback.name[0] && device.pContext->backend != ma_backend_null && ma_device_start(&device) == MA_SUCCESS)
	{
		connected = true;
		return true;
	}
	ma_device_uninit(&device);
	return false;
}

void Backend::Disconnect()
{
	if (connected)
		ma_device_uninit(&device);
	connected = false;
}

void Backend::Render(float* samples, unsigned frames)
{
	ma_uint64 read = 0;
	ma_engine_read_pcm_frames(&engine, samples, frames, &read);
	if (read < frames)
		std::fill(samples + read * 2, samples + frames * 2, 0.f);
}

void Backend::Advance(double seconds)
{
	float samples[2048];
	fraction += std::clamp(seconds, 0., 1.) * rate;
	while (fraction >= 1)
	{
		unsigned int frames = std::min(1024u, unsigned(fraction));
		Render(samples, frames);
		fraction -= frames;
	}
}

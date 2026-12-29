#pragma once
#include "EmberVault.h"
#include <array>

namespace Ember
{
	struct Picture
	{
		int width = 0, height = 0;
		std::vector<unsigned char> rgba;
		std::string Png() const;
		void Copy() const;
	};
	Picture Decode(const std::string& data, int limit = 4096);
	Picture DecodeTexture(const std::string& data, const std::string& path, int limit = 4096);
	Picture LoadPicture(const fs::path& path, int limit = 4096);
	Picture InspectPanel(int width, int height, const std::function<void()>& paint);
	Picture Clipboard();
	Picture FileIcon(const std::string& filename);
	Picture PdfPage(const fs::path& path, int page, int& pages);
	struct MeshPreview
	{
		struct Point
		{
			float x, y, z;
		};
		std::vector<std::array<Point, 3>> triangles;
		FileIds textures;
		explicit MeshPreview(const fs::path& path);
		Picture Render(int size, float yaw = .55f, float pitch = .34f) const;
	};
	struct MediaPlayer
	{
		void* window = nullptr;
		void* player = nullptr;
		void Play(const fs::path& source, bool showWindow = true);
		void Stop();
		~MediaPlayer() { Stop(); }
	};
}

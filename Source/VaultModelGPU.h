#pragma once

#include "VaultModel.h"

struct MaterialDraw;

namespace AssetVault
{
	struct ViewportCamera;

	class VaultModelGPU
	{
	public:
		VaultModelGPU() = default;
		VaultModelGPU(const VaultModelGPU&) = delete;
		VaultModelGPU& operator=(const VaultModelGPU&) = delete;
		~VaultModelGPU();
		void Clear();
		Graphics::Handle Render(const VaultModel& asset, const std::vector<std::vector<Vertex>>& posed,
			int size, float yaw, float pitch, float3 center, float span, const ViewportCamera* camera = nullptr);

	private:
		struct Texture
		{
			std::weak_ptr<const Ember::Picture> picture;
			Graphics::Handle handle = 0;
			bool used = false;
		};

		MaterialDraw Bind(const VaultModel& asset, int id);
		std::map<std::pair<int, std::string>, Texture> textures;
		std::array<std::vector<Graphics::Handle>, Graphics::framesInFlight> meshes;
		std::vector<Graphics::VertexData> vertices;
		Graphics::Handle target = 0;
		int targetWidth = 0, targetHeight = 0;
		bool failed = false;
	};
}

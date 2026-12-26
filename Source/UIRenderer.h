#pragma once
#include "Tools/ClayUtilities.h"
#include "Graphics.h"
#include <map>
#include <memory>
#include <optional>
#include <string>
class Camera;
class TextureLease;
class Material;
struct TTF_Font;
namespace UI
{
	struct Element
	{
		GameObject* node = nullptr;
		Rect box, clip;
		float scale = 1, opacity = 1, angle = 0;
		Json style;
		std::string state;
		bool input = true, driven = false;
		std::string id;
	};
	struct Canvas
	{
		GameObject* root = nullptr;
		Rect area;
		Json settings;
		bool cpu = false;
		std::vector<Element> items;
		float scale = 1;
		float distance = 0; // From the camera to a World canvas.
	};
	float4x4 WorldMatrix(const Canvas& canvas, Camera& camera);
	struct Pixels
	{
		int w = 0, h = 0;
		std::vector<uint8_t> bytes;
		Graphics::Handle texture = 0;
		uint64_t last = 0;
		bool label = false, sdf = false;
		int atlasX = -1, atlasY = -1;
	};
	struct Statistics
	{
		double layoutMs = 0, drawMs = 0;
		size_t elements = 0, batches = 0, cacheBytes = 0, cpuLayers = 0, gpuComposites = 0;
	};
	class Renderer
	{
	public:
		Renderer();
		~Renderer();
		void Begin();
		void Draw(Canvas& canvas, int w, int h, Camera& camera);
		void Shutdown();
		Statistics stats, previous;
		float2 Measure(const Json& p, float scale, float wrapWidth); // A width of 0 only wraps at line breaks.

	private:
		struct Vertex
		{
			float x, y, u, v;
			uint32_t color;
		};
		struct Batch
		{
			Graphics::TextureBinding texture;
			std::vector<Graphics::VertexData> vertices;
			std::shared_ptr<Material> material;
			bool atlas = false;
		};
		TTF_Font* Font(const std::string& id, int size);
		Pixels* Label(const Json& props, float scale, float width, float height);
		Pixels* LoadPixels(const std::string& id);
		bool PackLabel(Pixels& label, Rect& uv);
		void Paint(const Element& e);
		void DrawTextRuns(const Element& element, Json props);
		void Quad(Rect r, uint32_t color, Pixels* pixels = nullptr, Rect uv = {0, 0, 1, 1}, std::optional<uint32_t> end = {},
			float radius = 0);
		void Triangle(Vertex a, Vertex b, Vertex c, Pixels* source);
		bool BeginLayer();
		void FlushCPU();
		void CloseFonts();
		void RefreshFonts();
		void Submit();
		float4 Project(float x, float y) const;
		std::vector<Batch> batches;
		std::map<std::string, std::unique_ptr<TextureLease>> leases;
		std::map<std::string, Pixels> labels, images;
		std::map<std::string, Json> atlases;
		std::map<std::string, std::shared_ptr<Material>> materials;
		std::shared_ptr<Material> custom;
		std::map<std::string, uint64_t> lastUse;
		uint64_t revision = 0;
		static constexpr int pageSize = 1024;
		Pixels page;
		int penX = 1, penY = 1, rowHeight = 0;
		bool pageDirty = false, pageFull = false, usingPage = false;
		bool horizontal = false;
		float radial = 1;
		struct Mask
		{
			Pixels* pixels;
			Rect rect;
			bool inverted;
		};
		std::vector<Mask> masks;
		std::map<std::string, TTF_Font*> fonts;
		std::map<std::string, std::string> files;
		std::vector<Graphics::Handle> streams[Graphics::framesInFlight];
		std::vector<Graphics::Handle> temporary;
		size_t stream = 0;
		int width = 0, height = 0;
		bool initialized = false, cpu = false, world = false, depth = false;
		Rect clip, area;
		float4x4 projection;
		float angle = 0, cx = 0, cy = 0, opacity = 1;
		Pixels surface;
		Graphics::TextureBinding image;
	};
} // namespace UI

#define NOMINMAX
#include "VaultModelGPU.h"
#include "VaultViewport.h"
#include "Material.h"
#include "MeshImporter.h"
#include "TextureLease.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace AssetVault
{
	namespace
	{
		Graphics::ViewData PreviewView(int width, int height, const ViewportCamera* camera)
		{
			Graphics::ViewData view{};
			if (camera)
			{
				// The object is already rotated into the orbit basis. Map positive
				// viewing distance to Vulkan depth [0, 1] with w = distance - z.
				const float scale = camera->farPlane / (camera->nearPlane - camera->farPlane);
				float4x4 transform = float4x4::identity;
				transform[0][0] = -1;
				transform[2][3] = -camera->distance;
				const float4x4 projection(
					camera->focal * height / width, 0, 0, 0,
					0, camera->focal, 0, 0,
					0, 0, scale, scale * camera->nearPlane,
					0, 0, -1, 0);
				const auto combined = projection * transform;
				std::memcpy(view.view, transform.Transposed().ptr(), sizeof view.view);
				std::memcpy(view.projection, projection.Transposed().ptr(), sizeof view.projection);
				std::memcpy(view.viewProjection, combined.Transposed().ptr(), sizeof view.viewProjection);
				view.cameraPosition[2] = camera->distance;
			}
			else
			{
				for (int i = 0; i < 16; i += 5) view.view[i] = 1;
				view.view[0] = -1;
				view.projection[0] = 1.26f;
				view.projection[5] = 1.26f;
				view.projection[10] = -.25f;
				view.projection[14] = .5f;
				view.projection[15] = 1;
				std::copy_n(view.projection, 16, view.viewProjection);
				view.viewProjection[0] = -view.projection[0];
				view.style[1] = 1;
				view.cameraPosition[2] = 2;
			}
			view.cameraPosition[3] = 1;
			view.screen[0] = float(width);
			view.screen[1] = float(height);
			view.screen[2] = 1.f + 1.f / width;
			view.screen[3] = 1.f + 1.f / height;
			view.ambient[0] = view.ambient[1] = .32f;
			view.ambient[2] = .34f;
			view.ambient[3] = 1;
			view.environment[0] = 1;
			view.environment[3] = .32f;
			view.lightCount[0] = 2;
			view.lights[0] = {{}, {-.4f, -.8f, -.45f, 0}, {2.98f, 2.86f, 2.70f, 0}, {}};
			view.lights[1] = {{}, {.7f, -.1f, .7f, 0}, {1.48f, 1.70f, 2.04f, 0}, {}};
			return view;
		}

		Graphics::ObjectData PreviewObject(float yaw, float pitch, float3 center, float span, const ViewportCamera* camera)
		{
			auto rotation = float4x4::identity;
			if (camera)
			{
				// The view matrix reflects X. Keep the object's rotation proper.
				rotation.SetRow(0, -camera->right, 0);
				rotation.SetRow(1, camera->up, 0);
				rotation.SetRow(2, camera->back, 0);
			}
			else
			{
				float ca = cosf(yaw), sa = sinf(yaw), cb = cosf(pitch), sb = sinf(pitch);
				rotation.SetRow(0, ca, 0, sa, 0);
				rotation.SetRow(1, sa * sb, cb, -ca * sb, 0);
				rotation.SetRow(2, -sa * cb, sb, ca * cb, 0);
			}
			Graphics::ObjectData object{};
			// Shader constants are column-major. Rotate (position - center) / span.
			for (int i = 0; i < 3; ++i)
			{
				for (int j = 0; j < 3; ++j)
				{
					float coefficient = rotation[i][j] / span;
					object.objectToWorld[j * 4 + i] = coefficient;
					object.objectToWorld[12 + i] -= center[j] * coefficient;
					object.worldToObject[j * 4 + i] = rotation[j][i] * span;
				}
				object.worldToObject[12 + i] = center[i];
			}
			object.objectToWorld[15] = object.worldToObject[15] = 1;
			return object;
		}

		Graphics::Handle Upload(const Ember::Picture& image, const Animation::SurfaceMap& map, bool linear, bool opaque)
		{
			// WIC and ImGui are top-down. Engine materials sample textures bottom-up.
			std::vector<uint8_t> pixels(image.rgba.size());
			size_t stride = size_t(image.width) * 4;
			for (int y = 0; y < image.height; ++y)
			{
				const auto* row = image.rgba.data() + (image.height - y - 1) * stride;
				std::copy_n(row, stride, pixels.data() + y * stride);
			}
			if (opaque)
			{
				for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
			}
			return Graphics::CreateTexture(image.width, image.height, pixels.data(), map.nearest, map.mipmaps, linear);
		}
	}

	VaultModelGPU::~VaultModelGPU()
	{
		Clear();
	}

	void VaultModelGPU::Clear()
	{
		for (auto& [key, texture] : textures) Graphics::Destroy(texture.handle);
		textures.clear();
		for (auto& slot : meshes)
		{
			for (auto mesh : slot) Graphics::Destroy(mesh);
			slot.clear();
		}
		Graphics::Destroy(target);
		target = 0;
		targetWidth = targetHeight = 0;
		failed = false;
	}

	MaterialDraw VaultModelGPU::Bind(const VaultModel& asset, int id)
	{
		static const Animation::Surface fallback;
		const auto& surface = asset.model.materials.contains(id) ? asset.model.materials.at(id) : fallback;
		Material material("Vault", surface.unlit ? Shader::unlit : Shader::pbr);
		MeshImporter::SetSurface(material, surface);
		std::map<std::string, Graphics::TextureBinding> bindings;
		if (asset.showTextures && asset.textures.contains(id))
		{
			for (const auto& [slot, item] : asset.textures.at(id))
			{
				if (!item.enabled || !item.picture || !surface.maps.contains(slot) || !material.Has(slot)) continue;
				const auto& map = surface.maps.at(slot);
				const bool linear = slot != "albedo" && slot != "emissionMap";
				auto& cached = textures[{id, slot}];
				if (cached.picture.lock() != item.picture)
				{
					Graphics::Destroy(cached.handle);
					cached.handle = Upload(*item.picture, map, linear, slot == "albedo" && !surface.blend && !surface.cutoff);
					cached.picture = item.picture;
				}
				cached.used = true;
				bindings[slot] = {cached.handle, linear, false, map.sampling};
			}
		}
		if (surface.maps.contains("emissionMap") && !bindings.contains("emissionMap"))
			material.SetSemantic("emission", float4(0, 0, 0, 1));
		return material.PreparePass(ShaderPass::Forward, {}, nullptr, &bindings);
	}

	Graphics::Handle VaultModelGPU::Render(const VaultModel& asset, const std::vector<std::vector<Vertex>>& posed,
		int size, float yaw, float pitch, float3 center, float span, const ViewportCamera* camera)
	{
		const int width = camera ? camera->width : size;
		const int height = camera ? camera->height : size;
		if (failed || !Graphics::Recording() || span <= 0 || !std::isfinite(span)) return 0;
		if (width < 1 || width > 4096 || height < 1 || height > 4096) return 0;
		struct Draw
		{
			Graphics::Handle mesh;
			MaterialDraw material;
			float depth;
		};
		bool started = false;
		try
		{
			auto& slot = meshes.at(Graphics::FrameSlot());
			for (auto& [key, texture] : textures) texture.used = false;
			std::map<int, MaterialDraw> materials;
			std::vector<Draw> draws;
			const auto object = PreviewObject(yaw, pitch, center, span, camera);
			for (size_t i = 0; i < asset.model.parts.size(); ++i)
			{
				const auto& part = asset.model.parts[i];
				auto& points = posed.empty() ? part.mesh.vertices : posed.at(i);
				if (points.empty()) continue;
				auto id = part.sourceMaterial;
				if (!materials.contains(id)) materials[id] = Bind(asset, id);
				auto& material = materials.at(id);
				vertices.clear();
				vertices.reserve(points.size());
				float depth = 0;
				for (auto& vertex : points)
				{
					vertices.push_back(vertex.Data());
					if (material.state.blend == Graphics::BlendMode::Opaque) continue;
					auto p = vertex.position;
					auto& matrix = object.objectToWorld;
					depth += p.x * matrix[2] + p.y * matrix[6] + p.z * matrix[10];
				}
				if (draws.size() == slot.size()) slot.emplace_back(0);
				auto& mesh = slot.at(draws.size());
				Graphics::StreamMesh(mesh, vertices, part.mesh.indices);
				draws.push_back({mesh, material, depth / float(points.size())});
			}
			if (draws.empty()) return 0;
			while (slot.size() > draws.size())
			{
				Graphics::Destroy(slot.back());
				slot.pop_back();
			}
			std::erase_if(textures, [](auto& entry)
			{
				if (entry.second.used) return false;
				Graphics::Destroy(entry.second.handle);
				return true;
			});
			std::ranges::stable_sort(draws, {}, [](const Draw& draw)
			{
				return std::pair{draw.material.state.blend != Graphics::BlendMode::Opaque, draw.depth};
			});
			if (width != targetWidth || height != targetHeight)
			{
				auto replacement = Graphics::CreateTarget(width, height, false, true);
				Graphics::Destroy(target);
				target = replacement;
				targetWidth = width;
				targetHeight = height;
			}
			const auto environment = TextureLease::Builtin("white");
			const float clear[4]{};
			Graphics::BeginTarget(target);
			started = true;
			Graphics::Viewport(0, 0, width, height, clear, true);
			Graphics::SetView(PreviewView(width, height, camera), {}, environment);
			for (auto& draw : draws)
			{
				Graphics::DrawOptions options;
				options.state = draw.material.state;
				options.state.cull = Graphics::CullMode::Off;
				options.writeAlpha = true;
				options.mirrored = true;
				Graphics::Draw(draw.mesh, draw.material.program, options, draw.material.binding, &object);
			}
			Graphics::EndTarget();
			return target;
		}
		catch (const std::exception& e)
		{
			if (started) Graphics::EndTarget();
			std::fprintf(stderr, "Vault shader preview failed, using CPU preview: %s\n", e.what());
			Clear();
			failed = true;
			return 0;
		}
	}
}

#include "Gizmos.h"
#include "../Graphics.h"
#include "../Material.h"
#include <memory>

namespace Gizmos
{
	namespace
	{
		struct Instance
		{
			Graphics::Handle geometry;
			float4x4 clipTransform;
			float4 color;
		};
		struct Batch
		{
			std::vector<Instance> instances;
			std::vector<Graphics::VertexData> vertices;
			Graphics::Handle meshes[Graphics::framesInFlight]{};
			bool Empty() const
			{
				return instances.empty() && vertices.empty();
			}
			void Clear()
			{
				instances.clear();
				vertices.clear();
			}
		};
		struct Geometry
		{
			Batch opaque, transparent, overlay;
		} geometry[3]; // Scene, Game and panel.
		constexpr int panel = 2;
		std::unique_ptr<Material> material;

		Batch& Current()
		{
			Geometry& layer = geometry[Detail::view.panel ? panel : int(Detail::view.game)];
			if (!depthTest)
				return layer.overlay;
			return color.w < 1.f ? layer.transparent : layer.opaque;
		}

		float4 Clip(float3 point)
		{
			return Detail::view.projection.Mul(float4(matrix.TransformPos(point), 1.f));
		}

		void AddTriangle(float4 a, float4 b, float4 c)
		{
			Gizmos::Batch& batch = Current();
			for (float4 v : {a, b, c})
			{
				batch.vertices.push_back({{v.x, v.y, v.z}, {color.x, color.y, color.z}, {color.w, v.w}});
			}
		}

		void Draw(Batch& batch, bool depth, bool blend)
		{
			if (batch.Empty())
				return;
			Graphics::DrawOptions options;
			options.state = {blend ? Graphics::BlendMode::Alpha : Graphics::BlendMode::Opaque, Graphics::CullMode::Off, !blend};
			options.depthTest = depth;
			auto draw = [&](Graphics::Handle mesh)
			{
				const MaterialDraw& prepared = material->Prepare();
				Graphics::Draw(mesh, prepared.program, options, prepared.binding);
			};
			material->Set("useMesh", 0.f);
			if (!batch.vertices.empty())
			{
				unsigned int& mesh = batch.meshes[Graphics::FrameSlot()];
				Graphics::StreamMesh(mesh, batch.vertices);
				draw(mesh);
			}
			material->Set("useMesh", 1.f);
			for (Gizmos::Instance& instance : batch.instances)
			{
				material->Set("clipTransform", instance.clipTransform);
				material->Set("meshColor", instance.color);
				draw(instance.geometry);
			}
			batch.Clear();
		}

		void Clear(Geometry& layer)
		{
			layer.opaque.Clear();
			layer.transparent.Clear();
			layer.overlay.Clear();
		}

		void Render(Geometry& layer)
		{
			if (layer.opaque.Empty() && layer.transparent.Empty() && layer.overlay.Empty())
				return;
			if (!Graphics::Recording())
			{
				Clear(layer);
				return;
			}
			if (!material)
				material = std::make_unique<Material>("Gizmos", Shader::gizmos);
			Draw(layer.opaque, true, false);
			Draw(layer.transparent, true, true);
			Draw(layer.overlay, false, true);
		}
	}

	void Detail::ClearGeometry(bool game)
	{
		Clear(geometry[game]);
	}

	void Detail::ClearPanel()
	{
		Clear(geometry[panel]);
	}

	void Detail::Mesh(uint32_t geometry, const float4x4& model)
	{
		Current().instances.push_back({geometry, view.projection * matrix * model, color});
	}

	void Detail::Triangle(float3 a, float3 b, float3 c)
	{
		AddTriangle(Clip(a), Clip(b), Clip(c));
	}

	void DrawLine(float3 from, float3 to)
	{
		if (lineWidth <= 0 || !Detail::view.camera)
			return;
		float4 a = Clip(from), b = Clip(to);
		// Clip before dividing by w so a line crossing the camera cannot flip.
		float da = a.z + a.w, db = b.z + b.w;
		if (da <= 0 && db <= 0)
			return;
		if (da < 0)
			a += (b - a) * (da / (da - db));
		if (db < 0)
			b += (a - b) * (db / (db - da));
		if (a.w <= 0 || b.w <= 0)
			return;
		float2 size = Detail::view.size;
		float dx = (b.x / b.w - a.x / a.w) * size.x;
		float dy = (b.y / b.w - a.y / a.w) * size.y;
		float length = sqrtf(dx * dx + dy * dy);
		if (length < 0.0001f)
			return;
		float4 offset(-dy / size.x, dx / size.y, 0, 0);
		offset *= lineWidth / length;
		float4 u = offset * a.w, v = offset * b.w;
		AddTriangle(a - u, a + u, b + v);
		AddTriangle(a - u, b + v, b - v);
	}

	bool HasGeometry(bool game)
	{
		const Geometry& layer = geometry[game];
		return !layer.opaque.Empty() || !layer.transparent.Empty() || !layer.overlay.Empty();
	}

	void Render(bool game)
	{
		Render(geometry[game]);
	}

	void RenderPanel()
	{
		Render(geometry[panel]);
	}

	void Shutdown()
	{
		ClearGame();
		Detail::ReleaseAssets(false);
		material.reset();
		for (Geometry& layer : geometry)
		{
			for (Gizmos::Batch* batch : {&layer.opaque, &layer.transparent, &layer.overlay})
			{
				for (Graphics::Handle mesh : batch->meshes)
				{
					Graphics::Destroy(mesh);
				}
				*batch = {};
			}
		}
		Detail::view = {};
	}
}

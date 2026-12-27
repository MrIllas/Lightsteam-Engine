#include "Gizmos.h"
#include "../Graphics.h"
#include "../Material.h"
#include "../Camera.h"
#include "Nlohmann/json.hpp"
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
			bool Empty() const { return instances.empty() && vertices.empty(); }
			void Clear()
			{
				instances.clear();
				vertices.clear();
			}
		};
		struct Geometry
		{
			Batch opaque, transparent, overlay;
		} geometry[3];
		std::unique_ptr<Material> material;

		Batch& Current()
		{
			auto& [opaque, transparent, overlay] = geometry[Detail::view.game];
			return !depthTest ? overlay : color.w < 1.f ? transparent
														: opaque;
		}

		float4 Clip(float3 point)
		{
			return Detail::view.projection.Mul(float4(matrix.TransformPos(point), 1.f));
		}

		void AddTriangle(float4 a, float4 b, float4 c)
		{
			auto& batch = Current();
			for (auto v : {a, b, c})
			{
				batch.vertices.push_back({{v.x, v.y, v.z}, {color.x, color.y, color.z}, {color.w, v.w}});
			}
		}

		void Draw(Batch& batch, bool depth, bool blend)
		{
			if (batch.Empty()) return;
			Graphics::DrawOptions options;
			options.state = {blend ? Graphics::BlendMode::Alpha : Graphics::BlendMode::Opaque, Graphics::CullMode::Off, !blend};
			options.depthTest = depth;
			auto draw = [&](Graphics::Handle mesh)
			{
				const auto& prepared = material->Prepare();
				Graphics::Draw(mesh, prepared.program, options, prepared.binding);
			};
			material->Set("useMesh", 0.f);
			if (!batch.vertices.empty())
			{
				auto& mesh = batch.meshes[Graphics::FrameSlot()];
				Graphics::StreamMesh(mesh, batch.vertices);
				draw(mesh);
			}
			material->Set("useMesh", 1.f);
			for (auto& instance : batch.instances)
			{
				material->Set("clipTransform", instance.clipTransform);
				material->Set("meshColor", instance.color);
				draw(instance.geometry);
			}
			batch.Clear();
		}
	}

	void Detail::RenderPreview(Camera& camera, float2 size, ImDrawList& overlay, const nlohmann::ordered_json& drawings, float2 origin)
	{
		if (!drawings.is_array() || drawings.size() > 8192) throw std::runtime_error("Invalid Game drawings.");
		const auto savedView = view;
		const auto savedMatrix = matrix;
		const auto savedColor = color;
		const auto savedDepth = depthTest;
		const auto savedWidth = lineWidth;
		std::swap(geometry[1], geometry[2]);
		view = {};
		view.camera = &camera;
		view.overlay = &overlay;
		view.game = view.frozen = true;
		view.origin = origin;
		view.size = size;
		view.projection = camera.frustum.ViewProjMatrix();
		if (camera.frustum.type == OrthographicFrustum)
			view.projection.SetRow(2, view.projection.Row(2) * 2 - view.projection.Row(3));
		Reset();
		auto restore = [&]
		{
			ClearGeometry(true);
			std::swap(geometry[1], geometry[2]);
			view = savedView;
			color = savedColor;
			matrix = savedMatrix;
			depthTest = savedDepth;
			lineWidth = savedWidth;
		};
		try
		{
			for (const auto& command : drawings)
			{
				auto op = command.at(0).get<std::string>();
				if (op.ends_with("Handle") || op == "Button" || op == "Slider") continue;
				Command(command);
			}
			Render(true);
		}
		catch (...)
		{
			restore();
			throw;
		}
		restore();
	}

	void Detail::ClearGeometry(bool game)
	{
		auto& [opaque, transparent, overlay] = geometry[game];
		opaque.Clear();
		transparent.Clear();
		overlay.Clear();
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
		if (lineWidth <= 0 || !Detail::view.camera) return;
		float4 a = Clip(from), b = Clip(to);
		// Clip before dividing by w so a line crossing the camera cannot flip.
		float da = a.z + a.w, db = b.z + b.w;
		if (da <= 0 && db <= 0) return;
		if (da < 0) a += (b - a) * (da / (da - db));
		if (db < 0) b += (a - b) * (db / (db - da));
		if (a.w <= 0 || b.w <= 0) return;
		auto size = Detail::view.size;
		float dx = (b.x / b.w - a.x / a.w) * size.x;
		float dy = (b.y / b.w - a.y / a.w) * size.y;
		float length = sqrtf(dx * dx + dy * dy);
		if (length < 0.0001f) return;
		float4 offset(-dy / size.x, dx / size.y, 0, 0);
		offset *= lineWidth / length;
		float4 u = offset * a.w, v = offset * b.w;
		AddTriangle(a - u, a + u, b + v);
		AddTriangle(a - u, b + v, b - v);
	}

	bool HasGeometry(bool game)
	{
		auto& [opaque, transparent, overlay] = geometry[game];
		return !opaque.Empty() || !transparent.Empty() || !overlay.Empty();
	}

	void Render(bool game)
	{
		if (!HasGeometry(game)) return;
		if (!Graphics::Recording())
		{
			Detail::ClearGeometry(game);
			return;
		}
		auto& [opaque, transparent, overlay] = geometry[game];
		if (!material) material = std::make_unique<Material>("Gizmos", Shader::gizmos);
		Draw(opaque, true, false);
		Draw(transparent, true, true);
		Draw(overlay, false, true);
	}

	void Shutdown()
	{
		ClearGame();
		Detail::ReleaseAssets(false);
		material.reset();
		for (auto& [opaque, transparent, overlay] : geometry)
		{
			for (auto batch : {&opaque, &transparent, &overlay})
			{
				for (auto mesh : batch->meshes)
				{
					Graphics::Destroy(mesh);
				}
				*batch = {};
			}
		}
		Detail::view = {};
	}
}

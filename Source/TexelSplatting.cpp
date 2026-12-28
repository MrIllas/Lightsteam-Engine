#include "TexelSplatting.h"
#include "GraphicsDepth.h"

#include "ComponentMeshRenderer.h"
#include "BakedLighting.h"
#include "GameObject.h"
#include "ShaderManager.h"
#include "ShaderGlobals.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "TextureLease.h"
#include "Tools/MathGeoLibUtilities.h"
#include <type_traits>
#include <algorithm>
#include <cmath>

struct TexelProbe
{
	Graphics::Handle quad = 0;
	float3 origin = float3::zero;
	float spacing = 0;
	TexelSplatting::Status status = TexelSplatting::Status::Disabled;
	std::array<std::string, Graphics::framesInFlight> signatures;
	std::array<Graphics::Handle, Graphics::framesInFlight> images{};

	~TexelProbe()
	{
		Graphics::Destroy(quad);
	}

	void Update(float3 eye, float cell)
	{
		// Avoid recentering repeatedly near a cell boundary during a slow pan.
		for (int axis = 0; axis < 3; ++axis)
		{
			if (spacing != cell || fabsf(eye[axis] - origin[axis]) > cell * .55f)
				origin[axis] = float(std::floor(double(eye[axis]) / cell + .5) * cell);
		}
		spacing = cell;
		if (quad) return;
		const Graphics::VertexData corners[] = {{{-1, -1, 0}}, {{1, -1, 0}}, {{1, 1, 0}}, {{-1, 1, 0}}};
		const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
		quad = Graphics::CreateMesh(corners, 4, indices, 6);
	}
};

namespace TexelSplatting
{
	Status State(const Camera& camera)
	{
		return camera.probe && Enabled(camera) ? camera.probe->status : Status::Disabled;
	}

	bool Active(const Camera& camera)
	{
		const auto state = State(camera);
		return state == Status::Captured || state == Status::Reused;
	}

	float3 Origin(const Camera& camera)
	{
		return camera.probe && Enabled(camera) ? camera.probe->origin : float3::zero;
	}

	// Compare actual draw inputs. Render textures and unavailable assets may change
	// independently of the resource catalog, so they bypass capture reuse.
	struct Signature
	{
		std::string bytes;

		template<class T>
		void Write(const T& value)
		{
			static_assert(std::is_trivially_copyable_v<T>);
			bytes.append(reinterpret_cast<const char*>(&value), sizeof(T));
		}

		void Write(const std::string& value)
		{
			Write(value.size());
			bytes += value;
		}

		bool Properties(const std::map<std::string, ShaderValue>& values)
		{
			Write(values.size());
			for (const auto& [name, value] : values)
			{
				Write(name);
				Write(value.index());
				if (const auto* ref = std::get_if<TextureReference>(&value))
				{
					Write(ref->id);
					if (TextureLease::IsBuiltin(ref->id) || ref->id.empty()) continue;
					auto* resource = ResourceProperties::Instance()->Find<ResourceTexture>(ref->id.c_str());
					if (!resource || !resource->texture || !resource->texture->texture.id) return false;
					Write(resource->texture->texture.id);
					Write(resource->linear);
				}
				else if (auto* vector = std::get_if<float4>(&value)) bytes.append(reinterpret_cast<const char*>(vector->ptr()), 4 * sizeof(float));
				else if (auto* matrix = std::get_if<float4x4>(&value)) bytes.append(reinterpret_cast<const char*>(matrix->ptr()), 16 * sizeof(float));
				else if (auto* scalar = std::get_if<float>(&value)) Write(*scalar);
				else if (auto* integer = std::get_if<int>(&value)) Write(*integer);
				else return false;
			}
			return true;
		}

		bool Record(const Camera& face, const RenderScene& scene)
		{
			Write(ShaderGlobals::Revision());
			Write(Resource::Changes());
			Write(scene.lightProbes ? scene.lightProbes->Revision() : 0ull);
			Write(face.options.polyx.probeResolution);
			Write(face.frustum.nearPlaneDistance);
			Write(face.frustum.farPlaneDistance);
			for (int axis = 0; axis < 3; ++axis)
			{
				Write(face.frustum.pos[axis]);
				Write(scene.ambient[axis]);
			}
			Write(scene.lights.size());
			for (const auto& light : scene.lights) Write(light);
			for (const auto& item : scene.items)
			{
				auto* mesh = item.component;
				auto material = mesh->GetSharedMaterial();
				auto* shader = material->GetShader();
				// A game shader may animate coverage or vertex positions with time.
				if (std::ranges::none_of(ShaderManager::Builtins(), [&](const auto& entry)
				{
					return shader->Id() == entry.name;
				})) return false;
				Write(mesh->uuid);
				Write(item.Geometry());
				Write(mesh->profile);
				Write(mesh->castShadows);
				Write(mesh->receiveShadows);
				Write(mesh->lightmap ? mesh->lightmap->Revision() : 0ull);
				Write(shader->Handle());
				Write(shader->Revision());
				Write(material->State().cull);
				bytes.append(reinterpret_cast<const char*>(item.pose.ptr()), 16 * sizeof(float));
				if (!Properties(material->Values()) || !Properties(mesh->properties.values)) return false;
			}
			return true;
		}
	};

	bool Enabled(const Camera& camera)
	{
		return camera.Profile() == RenderProfile::Polyx && camera.drawMode == DrawMode::Shaded &&
			camera.options.polyx.texelSplatting;
	}

	bool Eligible(const RenderItem& item)
	{
		auto* renderer = item.component;
		const auto& settings = renderer->polyx;
		if (item.revealBlocker || item.visualPose || renderer->skinIndex >= 0) return false;
		if (!settings.isStatic) return false;
		for (auto* object = renderer->owner; object; object = object->parent)
		{
			if (object->GetComponent(ANIMATOR) || object->GetComponent(RIGIDBODY) || object->GetComponent(CHARACTER_CONTROLLER)) return false;
		}
		auto material = renderer->GetSharedMaterial();
		if (!material || !material->GetShader() || material->Transparent() || !material->State().depthWrite) return false;
		return material->GetShader()->HasPass(ShaderPass::Forward);
	}

	static void Capture(Camera& face, const RenderScene& scene, int resolution)
	{
		// Match FaceDirection in TexelSplattingShader.h. Atlas row zero is the bottom row.
		const float3 directions[] = {float3::unitX, -float3::unitX, float3::unitY, -float3::unitY, float3::unitZ, -float3::unitZ};
		auto& f = face.frustum;
		f.verticalFov = f.horizontalFov = math::DegToRad(90.f);
		std::vector<size_t> visible;
		const float empty[4]{};
		for (int i = 0; i < 6; ++i)
		{
			f.front = directions[i];
			f.up = float3::unitY;
			if (i == 2) f.up = -float3::unitZ;
			if (i == 3) f.up = float3::unitZ;
			Graphics::Viewport(i % 3 * resolution, (1 - i / 3) * resolution, resolution, resolution, empty, true);
			Renderer::Cull(face, scene.items, visible);
			if (!visible.empty()) Renderer::Draw(face, {float(resolution), float(resolution)}, scene, visible);
		}
	}

	void Reproject(const Projection& projection, Shader& shader, const Graphics::ViewData& view)
	{
		const int resolution = int(projection.uniforms[3]);
		std::vector<uint8_t> bytes(sizeof(projection.uniforms));
		memcpy(bytes.data(), projection.uniforms, bytes.size());
		std::vector<Graphics::TextureBinding> textures;
		for (const auto& texture : shader.Program().textures)
		{
			bool eye = texture.name == "eyeDepth" || texture.name == "eyeColor";
			auto target = eye && projection.eye ? projection.eye : projection.atlas;
			bool depth = texture.name == "eyeDepth" || texture.name == "atlasDepth";
			textures.push_back({target, false, depth});
		}
		auto material = Graphics::BindMaterial(shader.Handle(), bytes, textures);
		Graphics::DrawOptions options;
		options.state.cull = Graphics::CullMode::Off;
		options.instances = uint32_t(6 * resolution * resolution);
		Graphics::SetView(view);
		Graphics::Draw(projection.quad, shader.Handle(), options, material);
	}

	static Graphics::Handle Atlas(Camera& owner, Camera& face, const RenderScene& scene, int resolution)
	{
		// The backend owns one atlas per frame slot. A different view using that slot
		// invalidates its old contents even when its dimensions and handle are unchanged.
		static std::weak_ptr<TexelProbe> writers[Graphics::framesInFlight];
		auto slot = Graphics::FrameSlot();
		auto& probe = *owner.probe;
		auto& image = probe.images[slot];
		auto& previous = probe.signatures[slot];
		Signature signature;
		signature.bytes.reserve(previous.size());
		bool reusable = scene.shadows.empty() && scene.reflections.empty() && !face.environment &&
			face.options.skybox.empty() && signature.Record(face, scene);
		if (reusable && image && writers[slot].lock() == owner.probe && image == Graphics::PreviousProbe() && previous == signature.bytes)
		{
			probe.status = Status::Reused;
			return image;
		}

		writers[slot].reset();
		auto atlas = Graphics::BeginProbe(3 * resolution, 2 * resolution);
		if (!atlas) return 0;
		try
		{
			Capture(face, scene, resolution);
		}
		catch (...)
		{
			Graphics::EndProbe();
			throw;
		}
		Graphics::EndProbe();
		if (reusable)
		{
			writers[slot] = owner.probe;
			image = atlas;
			previous = std::move(signature.bytes);
		}
		probe.status = Status::Captured;
		return atlas;
	}

	Projection Prepare(Camera& owner, Camera& raster, const RenderScene& source, const RenderScene& scene, bool depth)
	{
		if (!owner.probe) owner.probe = std::make_shared<TexelProbe>();
		auto& probe = *owner.probe;
		probe.status = depth ? Status::Unsupported : Status::NoDepth;
		if (!depth) return {};

		// A face can see surfaces outside the display frustum. Keep the two
		// visibility sets separate, including their depth and material ownership.
		// Orthographic snapping includes depth and stays fixed during a pan. Capture
		// those poses so the probe matches eye depth. Perspective corrections depend
		// on the eye position, so keep its probe in the original world space.
		const bool orthographic = raster.frustum.type == OrthographicFrustum;
		const auto& world = orthographic ? scene : source;
		RenderScene captured;
		captured.lights = world.lights;
		captured.shadows = world.shadows;
		captured.ambient = world.ambient;
		captured.lightProbes = world.lightProbes;
		for (size_t i = 0; i < scene.items.size(); ++i)
		{
			const auto& item = scene.items[i];
			auto* object = item.component->owner;
			if (object && !(uint32_t(raster.options.mask) & (1u << object->layer))) continue;
			if (!Eligible(item)) continue;
			auto& surface = captured.items.emplace_back(world.items.at(i));
			if (!orthographic && item.lod)
			{
				surface.lod = item.lod;
				surface.bounds.Enclose(MathGeoLibUtilities::AffineBounds(surface.PaddedBounds(surface.lod->mesh.localAABB), surface.pose.Transposed()));
			}
		}
		if (captured.items.empty())
		{
			probe.status = Status::NoStaticMeshes;
			return {};
		}
		probe.Update(raster.frustum.pos, raster.options.polyx.probeSpacing);
		int resolution = raster.options.polyx.probeResolution;
		Camera face;
		face.CopyView(raster);
		// Atlas texels always represent rays from the probe, even for an
		// orthographic display. AxisDepth reconstructs a perspective face.
		face.frustum.type = PerspectiveFrustum;
		face.frustum.pos = face.position = probe.origin;
		// The display camera clips the reprojected patches. Include surfaces
		// closer to the probe than the display near plane and allow for eye offset.
		face.frustum.nearPlaneDistance = (std::min)(.01f, raster.frustum.nearPlaneDistance);
		if (orthographic)
		{
			// An off-axis corner of a wide, shallow view can lie beyond the
			// display far distance along a cube face's axis.
			const auto& f = raster.frustum;
			face.frustum.farPlaneDistance = std::hypot(f.orthographicWidth * .5f, f.orthographicHeight * .5f, f.farPlaneDistance);
		}
		face.frustum.farPlaneDistance += raster.options.polyx.probeSpacing;
		auto atlas = Atlas(owner, face, captured, resolution);
		if (!atlas) return {};
		return {atlas, probe.quad, {probe.origin.x, probe.origin.y, probe.origin.z, float(resolution),
			face.frustum.nearPlaneDistance, face.frustum.farPlaneDistance, probe.origin.Distance(raster.frustum.pos), 0}};
	}

	// Shade through the display camera so derivatives, lighting, vertex movement
	// and cutouts all come from the material's actual forward program. Keep the
	// entire scene available to shadows, including dynamic casters.
	static Graphics::Handle CaptureEye(Camera& camera, float2 size, const RenderScene& scene,
		const std::vector<size_t>& visible)
	{
		std::vector<size_t> participating;
		participating.reserve(visible.size());
		for (auto index : visible)
		{
			if (Eligible(scene.items[index])) participating.push_back(index);
		}
		auto image = Graphics::BeginEyeCapture(int(size.x), int(size.y));
		if (!image) return 0;
		try
		{
			Graphics::Viewport(0, 0, int(size.x), int(size.y), nullptr, true);
			Renderer::Draw(camera, size, scene, participating, true, false);
		}
		catch (...)
		{
			Graphics::EndEyeCapture();
			throw;
		}
		Graphics::EndEyeCapture();
		return image;
	}

	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth)
	{
		if (!Enabled(raster))
		{
			owner.probe.reset();
			return;
		}
		auto* shader = ShaderManager::Find(Shader::splat);
		auto projection = Prepare(owner, raster, source, scene, depth && shader);
		if (!shader)
		{
			owner.probe->status = Status::Unsupported;
			return;
		}
		if (!projection.atlas) return;
		auto view = Renderer::DescribeView(raster, size, scene);
		projection.eye = CaptureEye(raster, size, scene, visible);
		if (!projection.eye)
		{
			owner.probe->status = Status::Unsupported;
			return;
		}
		projection.uniforms[7] = 1;
		Reproject(projection, *shader, view);
	}
}

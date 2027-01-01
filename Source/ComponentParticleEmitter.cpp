#include "ComponentParticleEmitter.h"
#include "NumberField.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "Camera.h"
#include "Material.h"
#include "RenderPipeline.h"
#include "ImGui/imgui.h"
#include <algorithm>

ComponentParticleEmitter::ComponentParticleEmitter(GameObject* owner, std::string id) : Component(owner, std::move(id))
{
	type = PARTICLE_EMITTER;
	random.seed(uint32_t(std::hash<std::string>{}(uuid)));
}

ComponentParticleEmitter::~ComponentParticleEmitter()
{
	Graphics::Destroy(quad);
	Graphics::Destroy(octahedron);
}

std::shared_ptr<Material> ComponentParticleEmitter::GetSharedMaterial()
{
	return materialSlot.GetSharedMaterial();
}

Animation::Json ComponentParticleEmitter::SaveUnique(nlohmann::JsonData data)
{
	data.data["Burst"] = {{"count", count}, {"lifetime", lifetime}, {"size", size}, {"spread", spread}, {"material", materialSlot.MaterialId()},
		{"renderMode", int(mode)}, {"softDistance", softDistance}, {"sortingLayer", sortingLayer}, {"sortingOrder", sortingOrder},
		{"gravity", gravity}, {"velocity", {velocity.x, velocity.y, velocity.z}}, {"color", {color.x, color.y, color.z, color.w}}};
	return data.data;
}

void ComponentParticleEmitter::LoadUnique(nlohmann::JsonData data)
{
	nlohmann::ordered_json& burst = data.data.at("Burst");
	const std::string id = burst.value("material", "");
	if (id != materialSlot.MaterialId())
		materialSlot.AssignMaterial(id);
	for (const char* key : {"renderMode", "sortingLayer", "sortingOrder", "softDistance"})
		RenderSetting(key, burst.value(key, Animation::Json(0)));
	count = std::clamp(burst.value("count", 12), 1, 4096);
	lifetime = std::clamp(burst.value("lifetime", .7f), .01f, 600.f);
	size = std::clamp(burst.value("size", .05f), .001f, 100.f);
	spread = burst.value("spread", 1.f);
	gravity = burst.value("gravity", 2.f);
	for (int i = 0; i < 3; ++i)
		velocity[i] = burst.at("velocity").at(i);
	for (int i = 0; i < 4; ++i)
		color[i] = burst.at("color").at(i);
}

void ComponentParticleEmitter::UpdateGUI()
{
	int index = int(mode);
	const char* modes[] = {"Solid", "Alpha billboard", "Additive billboard"};
	if (ImGui::Combo("Rendering", &index, modes, IM_ARRAYSIZE(modes)))
		mode = Mode(index);
	if (mode != Mode::Solid)
	{
		ImGui::DragNumber("Soft distance", &softDistance, .01f, 0, 10, " m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Fade at opaque surfaces when scene depth is available. Zero disables the depth copy.");
		ImGui::DragInt("Sorting Layer", &sortingLayer, 1, -32768, 32767, "%d", ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragInt("Sorting Order", &sortingOrder, 1, -32768, 32767, "%d", ImGuiSliderFlags_AlwaysClamp);
	}
	ImGui::DragInt("Burst", &count, 1, 1, 4096);
	ImGui::DragNumber("Lifetime", &lifetime, .01f, .01f, 600);
	ImGui::DragNumber("Size", &size, .001f, .001f, 10);
	ImGui::DragNumbers("Velocity", &velocity.x, 3, .01f);
	ImGui::DragNumber("Spread", &spread, .01f, 0, 100);
	ImGui::DragNumber("Gravity", &gravity, .01f);
	ImGui::ColorEdit4("Color", &color.x);
	if (ImGui::Button("Emit"))
		Burst();
}

void ComponentParticleEmitter::Burst(int amount)
{
	ComponentTransform* t = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!active || !t)
		return;
	float3 origin = t->GetWorldMatrix().Transposed().TranslatePart();
	Quat orientation = t->GetWorldRotation();
	std::uniform_real_distribution<float> unit(-1.f, 1.f);
	if (amount <= 0)
		amount = count;
	for (int i = 0; i < amount && particles.size() < 16384; ++i)
	{
		float3 jitter(unit(random), unit(random), unit(random));
		particles.push_back({origin, orientation * (velocity + jitter * spread), lifetime});
	}
}

void ComponentParticleEmitter::Simulate(float delta)
{
	if (particles.empty() || delta <= 0)
		return;
	for (ComponentParticleEmitter::Particle& p : particles)
	{
		p.remaining -= delta;
		p.position += p.velocity * delta;
		p.position.y -= .5f * gravity * delta * delta;
		p.velocity.y -= gravity * delta;
	}
	std::erase_if(particles, [](ComponentParticleEmitter::Particle& p)
	{
		return p.remaining <= 0;
	});
}

Animation::Json ComponentParticleEmitter::RenderSetting(const std::string& key, const Animation::Json& value)
{
	if (key == "softDistance")
	{
		if (value.is_null())
			return softDistance;
		if (!value.is_number() || !(value >= 0 && value <= 10))
			throw std::runtime_error("Particle soft distance must be between 0 and 10");
		softDistance = value.get<float>();
		return softDistance;
	}
	if (key == "renderMode")
	{
		if (value.is_null())
			return int(mode);
		if (!value.is_number_integer() || value < 0 || value > 2)
			throw std::runtime_error("Choose solid, alpha billboard or additive billboard");
		mode = Mode(value.get<int>());
		return int(mode);
	}
	if (key != "sortingLayer" && key != "sortingOrder")
		throw std::runtime_error("Unknown particle setting");
	int& field = key == "sortingLayer" ? sortingLayer : sortingOrder;
	if (value.is_null())
		return field;
	if (!value.is_number_integer() || value < -32768 || value > 32767)
		throw std::runtime_error("Particle sorting values must be integers between -32768 and 32767");
	field = value.get<int>();
	return field;
}

size_t ComponentParticleEmitter::ParticleCount() const
{
	return particles.size();
}

const float3& ComponentParticleEmitter::ParticlePosition(size_t index) const
{
	return particles.at(index).position;
}

Graphics::Handle ComponentParticleEmitter::Geometry()
{
	if (mode == Mode::Solid)
	{
		if (!octahedron)
		{
			const Graphics::VertexData corners[] = {{{.5f, 0, 0}, {1, 0, 0}, {.75f, .5f}}, {{0, .5f, 0}, {0, 1, 0}, {.5f, 1}},
				{{-.5f, 0, 0}, {-1, 0, 0}, {.25f, .5f}}, {{0, -.5f, 0}, {0, -1, 0}, {.5f, 0}}, {{0, 0, .5f}, {0, 0, 1}, {.5f, .5f}},
				{{0, 0, -.5f}, {0, 0, -1}, {0, .5f}}};
			const uint32_t indices[] = {0, 1, 4, 0, 1, 5, 1, 2, 4, 1, 2, 5, 2, 3, 4, 2, 3, 5, 3, 0, 4, 3, 0, 5};
			octahedron = Graphics::CreateMesh(corners, 6, indices, 24);
		}
		return octahedron;
	}
	if (!quad)
	{
		const Graphics::VertexData corners[] = {{{-.5f, -.5f, 0}, {0, 0, 1}, {0, 0}, {1, 0, 0, 1}},
			{{.5f, -.5f, 0}, {0, 0, 1}, {1, 0}, {1, 0, 0, 1}}, {{.5f, .5f, 0}, {0, 0, 1}, {1, 1}, {1, 0, 0, 1}},
			{{-.5f, .5f, 0}, {0, 0, 1}, {0, 1}, {1, 0, 0, 1}}};
		const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
		quad = Graphics::CreateMesh(corners, 4, indices, 6);
	}
	return quad;
}

void ComponentParticleEmitter::Draw(const Camera& camera, bool depth, std::span<const size_t> indices, bool motionMask)
{
	if (particles.empty() || !(uint32_t(camera.options.mask) & (1u << owner->layer)))
		return;
	// Each camera records its own instances. A later view must never overwrite
	// a previous view's particle positions in a shared streaming vertex buffer.
	const Graphics::Handle geometry = Geometry();
	std::shared_ptr<Material> assigned = GetSharedMaterial();
	Shader* shader = assigned ? assigned->GetShader() : nullptr;
	// Unassigned emitters retain a plain color. Handwritten shaders without
	// an instance stage use individual draws and a conservative motion mask.
	static Material fallback("Particle default", Shader::unlit);
	const bool useAssigned = shader && shader->Program().usesObject && !assigned->HasFeature(ShaderFeature::Decal) &&
		(!motionMask || shader->HasPass(ShaderPass::Instanced));
	Material& effect = useAssigned ? *assigned : fallback;
	const bool instanced = effect.GetShader()->HasPass(ShaderPass::Instanced);
	const ShaderPass pass = instanced ? ShaderPass::Instanced : ShaderPass::Forward;
	MaterialProperties tint;
	if (const ShaderProperty* base = effect.FindSemantic("color"))
	{
		float4 source = std::get<float4>(effect.Get(base->name).value_or(base->initial));
		float4 linear = ShaderValues::ToLinear(source).Mul(ShaderValues::ToLinear(color));
		tint.Set(base->name, ShaderValues::ToGamma(linear), base->semantic);
	}
	const MaterialDraw prepared = effect.PreparePass(pass, tint);
	Graphics::DrawOptions options;
	options.state.cull = Graphics::CullMode::Off;
	options.depthTest = depth;
	const bool billboard = mode != Mode::Solid;
	if (motionMask)
	{
		// Invalidate motion only where a visible particle covers the background.
		options.writeAlpha = true;
		options.state.depthWrite = false;
	}
	else if (billboard)
	{
		options.state.depthWrite = false;
		options.state.blend = mode == Mode::AlphaBillboard ? Graphics::BlendMode::Alpha : Graphics::BlendMode::AlphaAdditive;
	}
	const float3 right = billboard ? camera.frustum.WorldRight() : float3::unitX;
	const float3 up = billboard ? camera.frustum.up : float3::unitY;
	const float3 normal = billboard ? -camera.frustum.front : float3::unitZ;
	const RenderPipeline& pipeline = RenderPipeline::For(camera.Pipeline());
	Graphics::InstanceData batch[Graphics::maxInstances]{};
	const size_t total = indices.empty() ? particles.size() : indices.size();
	for (size_t first = 0; first < total; first += Graphics::maxInstances)
	{
		const uint32_t batchSize = uint32_t(std::min<size_t>(Graphics::maxInstances, total - first));
		options.instances = instanced ? batchSize : 1;
		for (size_t i = 0; i < batchSize; ++i)
		{
			const size_t index = indices.empty() ? first + i : indices[first + i];
			const ComponentParticleEmitter::Particle& particle = particles.at(index);
			const float width = size * std::min(1.f, 4.f * particle.remaining / lifetime);
			float3 center = particle.position;
			if (camera.rasterMapping)
				center = pipeline.VisualPoint(*camera.rasterMapping, center);
			Graphics::ObjectData& object = batch[i].object;
			object.settings[0] = motionMask ? -1.f : 0.f;
			if (billboard)
				object.settings[2] = softDistance;
			float (&transform)[16] = object.objectToWorld;
			float (&inverse)[16] = object.worldToObject;
			const float reciprocal = 1.f / std::max(width, .000001f);
			for (int axis = 0; axis < 3; ++axis)
			{
				transform[axis] = right[axis] * width;
				transform[4 + axis] = up[axis] * width;
				transform[8 + axis] = normal[axis] * width;
				transform[12 + axis] = center[axis];
				inverse[4 * axis] = right[axis] * reciprocal;
				inverse[4 * axis + 1] = up[axis] * reciprocal;
				inverse[4 * axis + 2] = normal[axis] * reciprocal;
			}
			transform[15] = 1;
			inverse[12] = -right.Dot(center) * reciprocal;
			inverse[13] = -up.Dot(center) * reciprocal;
			inverse[14] = -normal.Dot(center) * reciprocal;
			inverse[15] = 1;
			if (!instanced)
				Graphics::Draw(geometry, prepared.program, options, prepared.binding, &object);
		}
		if (instanced)
			Graphics::Draw(geometry, prepared.program, options, prepared.binding, nullptr, batch);
	}
}

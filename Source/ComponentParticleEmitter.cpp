#include "ComponentParticleEmitter.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "Camera.h"
#include "Material.h"
#include "ImGui/imgui.h"
#include <algorithm>

ComponentParticleEmitter::ComponentParticleEmitter(GameObject* owner, std::string id) : Component(owner, std::move(id))
{
	type = PARTICLE_EMITTER;
	random.seed(uint32_t(std::hash<std::string>{}(uuid)));
}

ComponentParticleEmitter::~ComponentParticleEmitter()
{
	for (auto handle : geometry) Graphics::Destroy(handle);
}

Animation::Json ComponentParticleEmitter::SaveUnique(nlohmann::JsonData data)
{
	data.data["Burst"] = {{"count", count}, {"lifetime", lifetime}, {"size", size}, {"spread", spread},
		{"gravity", gravity}, {"velocity", {velocity.x, velocity.y, velocity.z}}, {"color", {color.x, color.y, color.z, color.w}}};
	return data.data;
}

void ComponentParticleEmitter::LoadUnique(nlohmann::JsonData data)
{
	auto& burst = data.data.at("Burst");
	count = std::clamp(burst.value("count", 12), 1, 4096);
	lifetime = std::clamp(burst.value("lifetime", .7f), .01f, 600.f);
	size = std::clamp(burst.value("size", .05f), .001f, 100.f);
	spread = burst.value("spread", 1.f);
	gravity = burst.value("gravity", 2.f);
	for (int i = 0; i < 3; ++i) velocity[i] = burst.at("velocity").at(i);
	for (int i = 0; i < 4; ++i) color[i] = burst.at("color").at(i);
}

void ComponentParticleEmitter::UpdateGUI()
{
	ImGui::DragInt("Burst", &count, 1, 1, 4096);
	ImGui::DragFloat("Lifetime", &lifetime, .01f, .01f, 600);
	ImGui::DragFloat("Size", &size, .001f, .001f, 10);
	ImGui::DragFloat3("Velocity", &velocity.x, .01f);
	ImGui::DragFloat("Spread", &spread, .01f, 0, 100);
	ImGui::DragFloat("Gravity", &gravity, .01f);
	ImGui::ColorEdit4("Color", &color.x);
	if (ImGui::Button("Emit")) Burst();
}

void ComponentParticleEmitter::Burst(int amount)
{
	auto* t = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!active || !t) return;
	float3 origin = t->GetWorldMatrix().Transposed().TranslatePart();
	auto orientation = t->GetWorldRotation();
	std::uniform_real_distribution<float> unit(-1.f, 1.f);
	if (amount <= 0) amount = count;
	for (int i = 0; i < amount && particles.size() < 16384; ++i)
	{
		float3 jitter(unit(random), unit(random), unit(random));
		particles.push_back({origin, orientation * (velocity + jitter * spread), lifetime});
	}
	++revision;
}

void ComponentParticleEmitter::Simulate(float delta)
{
	if (particles.empty() || delta <= 0) return;
	for (auto& p : particles)
	{
		p.remaining -= delta;
		p.position += p.velocity * delta;
		p.position.y -= .5f * gravity * delta * delta;
		p.velocity.y -= gravity * delta;
	}
	std::erase_if(particles, [](auto& p) { return p.remaining <= 0; });
	++revision;
}

void ComponentParticleEmitter::Draw(const Camera& camera, bool depth)
{
	if (particles.empty() || !(uint32_t(camera.options.mask) & (1u << owner->layer))) return;
	auto slot = Graphics::FrameSlot();
	if (uploaded[slot] != revision)
	{
		vertices.clear();
		for (auto& p : particles)
		{
			float radius = size * .5f * std::min(1.f, 4.f * p.remaining / lifetime);
			float3 axes[] = {float3::unitX * radius, float3::unitY * radius, -float3::unitX * radius, -float3::unitY * radius};
			auto point = [&](float3 delta)
			{
				auto v = p.position + delta;
				vertices.push_back({{v.x, v.y, v.z}, {0, 1, 0}, {0, 0}});
			};
			for (int i = 0; i < 4; ++i)
			{
				for (float side : {1.f, -1.f})
				{
					point(axes[i]);
					point(axes[(i + 1) % 4]);
					point(float3::unitZ * (side * radius));
				}
			}
		}
		Graphics::StreamMesh(geometry[slot], vertices);
		uploaded[slot] = revision;
	}
	static Material effect("Burst", Shader::unlit);
	effect.Set("color", color);
	auto& prepared = effect.Prepare();
	Graphics::ObjectData object{};
	std::copy_n(float4x4::identity.ptr(), 16, object.objectToWorld);
	std::copy_n(float4x4::identity.ptr(), 16, object.worldToObject);
	Graphics::DrawOptions options;
	options.state = prepared.state;
	options.state.cull = Graphics::CullMode::Off;
	options.depthTest = depth;
	Graphics::Draw(geometry[slot], prepared.program, options, prepared.binding, &object);
}

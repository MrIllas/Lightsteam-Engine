#pragma once
#include "Animation.h"
#include "Component.h"
#include "Graphics.h"
#include "Material.h"
#include <random>
#include <span>

class Camera;

class ComponentParticleEmitter final : public Component
{
public:
	ComponentParticleEmitter(GameObject* owner, std::string id);
	~ComponentParticleEmitter() override;
	void UpdateGUI() override;
	Animation::Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	std::shared_ptr<Material> GetSharedMaterial();
	MaterialSlot materialSlot;
	void Burst(int amount = 0);
	void Simulate(float delta);
	void Draw(const Camera& camera, bool depth, std::span<const size_t> indices = {}, bool motionMask = false);
	enum class Mode
	{
		Solid,
		AlphaBillboard,
		AdditiveBillboard
	};
	Mode mode = Mode::Solid;
	int sortingLayer = 0;
	int sortingOrder = 0;
	size_t ParticleCount() const;
	const float3& ParticlePosition(size_t index) const;
	Animation::Json RenderSetting(const std::string& key, const Animation::Json& value);
	int count = 12;
	float softDistance = 0;
	float lifetime = .7f, size = .05f, spread = 1.f, gravity = 2.f;
	float3 velocity = {0, 1, 0};
	float4 color = {1, .6f, .2f, 1};

private:
	Graphics::Handle Geometry();
	Graphics::Handle quad = 0, octahedron = 0;
	struct Particle
	{
		float3 position, velocity;
		float remaining;
	};
	std::mt19937 random;
	std::vector<Particle> particles;
};

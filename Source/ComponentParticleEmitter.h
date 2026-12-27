#pragma once
#include "Animation.h"
#include "Component.h"
#include "Graphics.h"
#include <random>

class Camera;

class ComponentParticleEmitter final : public Component
{
public:
	ComponentParticleEmitter(GameObject* owner, std::string id);
	~ComponentParticleEmitter() override;
	void UpdateGUI() override;
	Animation::Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	void Burst(int amount = 0);
	void Simulate(float delta);
	void Draw(const Camera& camera, bool depth);
	enum class Mode { Solid, AlphaBillboard, AdditiveBillboard };
	Mode mode = Mode::Solid;
	int sortingLayer = 0;
	int sortingOrder = 0;
	bool TransparentCenter(float3& center) const;
	Animation::Json RenderSetting(const std::string& key, const Animation::Json& value);
	int count = 12;
	float lifetime = .7f, size = .05f, spread = 1.f, gravity = 2.f;
	float3 velocity = {0, 1, 0};
	float4 color = {1, .6f, .2f, 1};

private:
	void DrawBillboards(const Camera& camera, bool depth);
	Graphics::Handle quad = 0;
	struct Particle
	{
		float3 position, velocity;
		float remaining;
	};
	std::mt19937 random;
	std::vector<Particle> particles;
	std::vector<Graphics::VertexData> vertices;
	Graphics::Handle geometry[Graphics::framesInFlight]{};
	uint64_t revision = 1, uploaded[Graphics::framesInFlight]{};
};

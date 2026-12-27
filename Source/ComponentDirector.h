#pragma once
#include "Animation.h"
#include "Component.h"
#include "Graphics.h"
#include <random>

namespace Scripts
{
	void SpawnEffect(const std::string& prefab, const float4x4& world);
}

class ModuleAudio;
class Camera;

class ComponentDirector final : public Component
{
public:
	using Json = Animation::Json;
	ComponentDirector(GameObject* owner, std::string id);
	void Init() override;
	void UpdateGUI() override;
	Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	void Sample(GameObject* root, float previous, float now, ModuleAudio* audio, int depth = 0);
	void Advance(GameObject* root, ModuleAudio& audio);
	static void Step(GameObject* root, ModuleAudio& audio);
	Json Command(const std::string& key, const Json& value);
	Json settings;
	std::vector<Json> events;
	float time = 0;
	bool playing = false;
};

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
	int count = 12;
	float lifetime = .7f, size = .05f, spread = 1.f, gravity = 2.f;
	float3 velocity = {0, 1, 0};
	float4 color = {1, .6f, .2f, 1};
private:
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

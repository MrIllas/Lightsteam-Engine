#pragma once

#include "Graphics.h"
#include "JsonUtils.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "TextureLease.h"
#include <map>
#include <memory>

class MeshRenderer;
struct Meshe;
struct RenderItem;

// A regular grid of indirect irradiance divided by pi, in world space.
// Empty cells and samples outside the grid fall back to the environment.
class LightProbeGrid
{
public:
	explicit LightProbeGrid(const nlohmann::ordered_json& data);
	~LightProbeGrid();
	LightProbeGrid(const LightProbeGrid&) = delete;
	LightProbeGrid& operator=(const LightProbeGrid&) = delete;
	nlohmann::ordered_json Save() const;
	bool Sample(float3 world, float3& result) const;
	Graphics::LightmapBinding Bind(Graphics::ObjectData& object) const;
	void CheckInputs(const std::string& id);
	bool Stale() const { return stale; }
	const std::string& BakeId() const { return bakeId; }
	size_t Count() const { return samples.size(); }
	uint64_t Revision() const { return revision; }

private:
	uint64_t revision = 0;
	float3 origin, spacing;
	int dimensions[3]{};
	std::vector<float3> samples;
	std::string bakeId;
	bool stale = false;
	mutable Graphics::Handle atlas = 0;
	mutable float gain = 1.f;
};

class BakedSurface
{
public:
	explicit BakedSurface(const nlohmann::ordered_json& data);
	~BakedSurface();
	nlohmann::ordered_json Save(bool includeCoordinates = true) const;
	void Stamp(const MeshRenderer& mesh, const float4x4& world);
	Graphics::LightmapBinding Prepare(const MeshRenderer& mesh, const float4x4& world);
	void Apply(Graphics::ObjectData& object) const;
	bool SplitVertices() const { return corners; }
	void CheckInputs(const std::string& id);
	bool Stale() const { return stale; }
	const std::string& BakeId() const { return bakeId; }
	static std::string Signature(const MeshRenderer& mesh);
	static Graphics::LightmapBinding Bind(const LightProbeGrid* probes, const RenderItem& item,
		Graphics::ObjectData& object, Graphics::Handle* geometry = nullptr);
	const std::string& Problem() const { return problem; }
	uint64_t Revision() const { return revision; }
	static void ValidateCharts(const Meshe& mesh, int uv, std::span<const float> coordinates,
		float width, float height);

private:
	uint64_t revision = 0;
	TextureLease atlas;
	std::array<float, 4> transform{1, 1, 0, 0};
	float gain = 1;
	int uv = 0;
	std::vector<float> coordinates;
	float4x4 pose = float4x4::identity;
	std::string signature;
	std::string bakeId;
	bool corners = false;
	bool stale = false;
	std::map<std::string, std::unique_ptr<BakedSurface>> levels;

	Graphics::Handle geometry = 0;
	Graphics::Handle expanded = 0;
	Graphics::Handle image = 0;
	Graphics::Handle stream = 0;
	std::string problem;
	void Validate(const MeshRenderer& mesh, Graphics::Handle handle, int width, int height);
};

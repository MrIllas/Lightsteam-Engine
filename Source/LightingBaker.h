#pragma once

#include <memory>
#include <string>
#include <map>
#include <cstdint>

class Camera;
class GameObject;

// Owned by the editor's Lighting window. Worker threads only see CPU snapshots.
class LightingBaker
{
public:
	LightingBaker();
	~LightingBaker();

	void Draw(GameObject& root, const Camera& environment);

private:
	struct Job;
	std::unique_ptr<Job> job;
	bool surfaces = true;
	bool probes = true;
	bool selectionOnly = false;
	int resolution = 512;
	int rays = 32;
	float spacing = 2.f;
	std::string report;
	double nextCheck = 0;
	bool stale = false;
	bool generated = false;
	std::map<uint32_t, std::pair<std::string, std::string>> geometry;

	void Start(GameObject& root, const Camera& environment);
	void Apply(GameObject& root, const Camera& environment);
};

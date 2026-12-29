#pragma once

struct RayQuality
{
	bool rayShadows = true, rayReflections = true, rayGI = true;
	bool rayHalfResolution = true;
	int raySamples = 1;
	float rayDistance = 80, raySunAngle = .53f;

	void Validate() const;
};

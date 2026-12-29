#pragma once

#include "MathGeoLib/include/Math/float3.h"
#include <filesystem>

struct ImDrawList;
struct ImVec2;

namespace AssetVault
{
	struct ViewportSettings
	{
		float height = 0;
		bool floor = true, grid = true, skybox = true;

		void Load(const std::filesystem::path& root);
		void Save(const std::filesystem::path& root) const;
	};

	// The selected model, skeleton and ground share the same normalized space.
	struct ViewportCamera
	{
		static constexpr float defaultYaw = .55f;
		static constexpr float defaultPitch = .23f;
		int width = 0, height = 0;
		float zoom = 1;
		float focal = 2.41421356f; // cot(45 degrees / 2)
		float distance = 0, nearPlane = .01f, farPlane = 100.f;
		float3 right, up, back;
		float ground = 0;
		float3 shadowCenter, shadowRadius;

		void Frame(float yaw, float pitch, float3 halfSize);
	};

	void DrawViewportBackground(ImDrawList& draw, ImVec2 origin, ImVec2 size,
		const ViewportCamera& camera, const ViewportSettings& settings);
}

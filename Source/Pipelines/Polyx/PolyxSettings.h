#pragma once

#include "Nlohmann/json_fwd.hpp"
#include <string_view>

// Grid and capture budgets are shared by all cameras in a graphics profile.
struct PolyxQuality
{
	enum class Fit
	{
		Adaptive,
		Locked,
		Fill
	};

	int pixelRows = 270, pixelColumns = 480;
	Fit pixelFit = Fit::Adaptive;
	int probeResolution = 128;
	float probeSpacing = 1;

	void Validate() const;
};

struct PolyxViewSettings
{
	using Fit = PolyxQuality::Fit;

	float pixelZoom = 1;
	bool pixelSnapping = true, smoothPan = true, snapDuringTurns = false;
	int poseRate = 0;
	float wallFade = 0;
	int revealMask = -1, wallMask = -1;
	bool texelSplatting = true;

	void Save(nlohmann::ordered_json& fields) const;
	void Load(const nlohmann::ordered_json& fields);
	static bool IsField(std::string_view key);
	static void Strip(nlohmann::ordered_json& fields);
};

// Mesh Renderer options that only the Polyx pipeline reads.
struct PolyxMeshSettings
{
	// Zero was the serialized default before automatic motion snapping.
	enum class Snap
	{
		Automatic,
		Self,
		Parent,
		Root,
		Off
	};
	enum class Reveal
	{
		Off,
		Target,
		Blocker
	};

	Snap snap = Snap::Automatic;
	Reveal reveal = Reveal::Off;
	// Degrees between facing directions. Zero keeps smooth rotation.
	float yaw = 0;
	// Allows texel splatting to capture this mesh.
	bool isStatic = true;

	void Save(nlohmann::ordered_json& fields) const;
	void Load(const nlohmann::ordered_json& fields);
	static void Strip(nlohmann::ordered_json& fields);
};

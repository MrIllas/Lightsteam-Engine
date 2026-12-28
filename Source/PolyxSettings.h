#pragma once

// Camera options that only the Polyx pipeline reads.
struct PolyxViewSettings
{
	enum class Fit { Adaptive, Locked, Fill };

	int pixelRows = 270, pixelColumns = 480;
	Fit pixelFit = Fit::Adaptive;
	float pixelZoom = 1;
	bool pixelSnapping = true, smoothPan = true, snapDuringTurns = false;
	int poseRate = 0;
	float wallFade = 0;
	int revealMask = -1, wallMask = -1;
	bool texelSplatting = true;
	int probeResolution = 128;
	float probeSpacing = 1;
};

// Mesh Renderer options that only the Polyx pipeline reads.
struct PolyxMeshSettings
{
	// Zero was the serialized default before automatic motion snapping.
	enum class Snap { Automatic, Self, Parent, Root, Off };
	enum class Reveal { Off, Target, Blocker };

	Snap snap = Snap::Automatic;
	Reveal reveal = Reveal::Off;
	// Degrees between facing directions. Zero keeps smooth rotation.
	float yaw = 0;
	// Allows texel splatting to capture this mesh.
	bool isStatic = true;
};

#include "PolyxSettings.h"
#include "Nlohmann/json.hpp"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr const char* cameraFields[] = {
		"pixelZoom", "pixelSnapping", "smoothPan", "snapDuringTurns", "wallFade", "revealMask", "wallMask", "poseRate", "texelSplatting"};
}

void PolyxQuality::Validate() const
{
	if (pixelFit < Fit::Adaptive || pixelFit > Fit::Fill || pixelRows < 1 || pixelRows > 4320 || pixelColumns < 1 || pixelColumns > 8192)
		throw std::runtime_error("Invalid pixel grid. Use 1-4320 rows, 1-8192 columns and fit mode 0-2");
	if (probeResolution < 16 || probeResolution > 512 || !(probeSpacing >= .01f && probeSpacing <= 100))
		throw std::runtime_error("Texel splatting requires 16-512 texels per face and 0.01-100 world units per grid cell");
}

void PolyxViewSettings::Save(nlohmann::ordered_json& fields) const
{
	fields["pixelZoom"] = pixelZoom;
	fields["pixelSnapping"] = pixelSnapping;
	fields["smoothPan"] = smoothPan;
	fields["snapDuringTurns"] = snapDuringTurns;
	fields["wallFade"] = wallFade;
	fields["revealMask"] = revealMask;
	fields["wallMask"] = wallMask;
	fields["poseRate"] = poseRate;
	fields["texelSplatting"] = texelSplatting;
}

void PolyxViewSettings::Load(const nlohmann::ordered_json& fields)
{
	pixelZoom = fields.at("pixelZoom");
	pixelSnapping = fields.at("pixelSnapping");
	smoothPan = fields.at("smoothPan");
	snapDuringTurns = fields.at("snapDuringTurns");
	wallFade = fields.at("wallFade");
	revealMask = fields.at("revealMask");
	wallMask = fields.at("wallMask");
	poseRate = fields.at("poseRate");
	texelSplatting = fields.at("texelSplatting");
	if (pixelZoom < 1 || pixelZoom > 16 || poseRate < 0 || poseRate > 120)
		throw std::runtime_error("Invalid pixel zoom (1-16) or pose rate (0-120 Hz)");
	if (wallFade < 0 || wallFade > 1)
		throw std::runtime_error("Camera wallFade must be between 0 and 1");
}

bool PolyxViewSettings::IsField(std::string_view key)
{
	return std::ranges::find(cameraFields, key) != std::end(cameraFields);
}

void PolyxViewSettings::Strip(nlohmann::ordered_json& fields)
{
	for (const char* key : cameraFields)
		fields.erase(key);
}

void PolyxMeshSettings::Save(nlohmann::ordered_json& fields) const
{
	fields["polyxSnap"] = int(snap);
	fields["polyxReveal"] = int(reveal);
	fields["polyxYaw"] = yaw;
	fields["polyxStatic"] = isStatic;
}

void PolyxMeshSettings::Load(const nlohmann::ordered_json& fields)
{
	const int mode = fields.value("polyxSnap", 0);
	const int role = fields.value("polyxReveal", 0);
	const float angle = fields.value("polyxYaw", 0.f);
	if (role < 0 || role > int(Reveal::Blocker))
		throw std::runtime_error("Invalid Polyx reveal role");
	if (mode < 0 || mode > int(Snap::Off) || !std::isfinite(angle) || angle < 0 || angle > 360)
		throw std::runtime_error("Invalid Polyx snap settings");
	isStatic = fields.value("polyxStatic", true);
	snap = Snap(mode);
	reveal = Reveal(role);
	yaw = angle;
}

void PolyxMeshSettings::Strip(nlohmann::ordered_json& fields)
{
	for (const char* key : {"polyxSnap", "polyxReveal", "polyxYaw", "polyxStatic"})
		fields.erase(key);
}

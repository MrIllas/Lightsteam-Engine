#include "Camera.h"
#include "Tools/NlohmannUtilities.h"
#include "Graphics.h"
#include "GameTime.h"
#include "Nlohmann/json.hpp"
#include <algorithm>
#include <cmath>

void StandardQuality::Validate() const
{
	if (!(renderScale >= .5f && renderScale <= 1.f))
		throw std::runtime_error("Render scale must be between 0.5 and 1");
	if (!(minRenderScale >= .5f && minRenderScale <= 1.f && frameBudget >= 1 && frameBudget <= 100))
		throw std::runtime_error("Dynamic resolution requires minimum scale 0.5 to 1 and frame budget 1 to 100 ms");
	if (shadowResolution && shadowResolution != 128 && shadowResolution != 256 && shadowResolution != 512 && shadowResolution != 1024)
		throw std::runtime_error("Shadow limit must be 0, 128, 256, 512 or 1024");
	if (!(shadowDistance == 0 || (shadowDistance >= .1f && shadowDistance <= 1e6f)))
		throw std::runtime_error("Shadow distance must be zero or between 0.1 and 1000000");
	if (antiAliasing < 0 || antiAliasing > 4 || antiAliasing == 3)
		throw std::runtime_error("Unknown anti-aliasing setting");
	if (!(ambientOcclusion >= 0 && ambientOcclusion <= 2 && occlusionRadius >= .01f && occlusionRadius <= 10 && occlusionSamples >= 4 &&
			occlusionSamples <= 16))
		throw std::runtime_error("Ambient occlusion requires strength 0–2, radius 0.01–10 and 4–16 samples");
	if (!(contactShadows >= 0 && contactShadows <= 2 && softShadows >= 0 && softShadows <= 12 && screenReflections >= 0 &&
			screenReflections <= 1))
		throw std::runtime_error("Invalid contact length, soft shadow radius or screen reflection strength");
}

float CameraOptions::EV100() const
{
	return std::log2(aperture * aperture * 100.f / (shutterSeconds * iso));
}

CameraRect CameraOptions::Viewport(int width, int height) const
{
	width = (std::max)(1, width);
	height = (std::max)(1, height);
	int x = (std::min)(width - 1, int(std::round(rect.x * width)));
	int y = (std::min)(height - 1, int(std::round(rect.y * height)));
	int w = std::clamp(int(std::round((rect.x + rect.z) * width)) - x, 1, width - x);
	int h = std::clamp(int(std::round((rect.y + rect.w) * height)) - y, 1, height - y);
	const float ratios[] = {0, 16.f / 9, 1.6f, 4.f / 3, 21.f / 9, 1, ratio};
	if (aspect)
	{
		float r = ratios[aspect];
		int fitWidth = std::clamp(int(std::round((std::min)(float(w), h * r))), 1, w);
		int fitHeight = std::clamp(int(std::round((std::min)(float(h), w / r))), 1, h);
		x += (w - fitWidth) / 2;
		y += (h - fitHeight) / 2;
		w = fitWidth;
		h = fitHeight;
	}
	return {x, y, w, h};
}

CameraRect Camera::Fit(int width, int height)
{
	CameraRect area = options.Viewport(width, height);
	SetAspectRatio(float(area.width) / area.height);
	return area;
}

void Camera::CopyView(const Camera& source)
{
	rasterMapping.reset();
	jitter = float2::zero;
	preExposure = 1;
	environment = source.environment;
	effects = source.effects;
	sunDirection = source.sunDirection;
	sunColor = source.sunColor;
	showFog = source.showFog;
	options = source.options;
	frustum = source.frustum;
	position = source.position;
	reference = source.reference;
	drawMode = source.drawMode;
	lastFront = source.lastFront;
	lastUp = source.lastUp;
	lastViewFrame = source.lastViewFrame;
	settleFrames = source.settleFrames;
	standardStack = source.standardStack;
	sceneView = source.sceneView;
}

void Camera::ResetMotion()
{
	motion.reset();
	rayHistory.reset();
	lastScaleFrame = 0;
	dynamicScale = 1;
	smoothedTime = 0;
	stableFrames = 0;
	stats.temporalActive = false;
	stats.motionActive = false;
}

void Camera::ResetExposure()
{
	metering.Reset();
	metered = {};
	stats.autoExposureActive = false;
}

void Camera::PrepareExposure(const CameraMapping& mapping, int width, int height, float adaptationRate)
{
	const CameraLens& lens = mapping.lens;
	const Camera::MeteredView& last = metered;
	const bool stopped = GameTime::IsStopped();
	const bool orthographic = lens.type == OrthographicFrustum;
	const float aperture = orthographic ? lens.orthographicHeight : tanf(lens.verticalFov * .5f);
	const float reach = orthographic ? aperture : 5.f;
	const uint64_t frame = Graphics::FrameCount() + 1;
	const float time = GameTime::RenderTime();
	// Metering stores a single adapted exposure. Changing the internal raster does not
	// change the field of view, and resetting adaptation on each scale step causes flashes.
	const bool rasterChanged = last.rasterWidth != mapping.width || last.rasterHeight != mapping.height;
	const bool resize = last.width != width || last.height != height || (rasterChanged && !Quality().dynamicResolution);
	const bool cut = orthographic != last.orthographic || aperture > 2 * last.aperture || last.aperture > 2 * aperture ||
		lens.front.Dot(last.front) < .7071f || lens.up.Dot(last.up) < .7071f || lens.pos.DistanceSq(last.eye) > reach * reach;
	// A temporary raster camera never owns exposure. Rebinding the same game
	// camera each frame must leave this history and the current value intact.
	if (resize || cut || stopped != last.stopped)
		metering.Reset();
	float delta = stopped ? time - last.time : GameTime::GetDeltaTime();
	metering.rate = adaptationRate;
	metering.delta = last.frame && last.frame != frame ? (std::max)(0.f, delta) : 0.f;
	metered = {frame, width, height, mapping.width, mapping.height, stopped, orthographic, aperture, time, lens.pos, lens.front, lens.up};
}

nlohmann::ordered_json Camera::Settings() const
{
	const CameraOptions& o = options;
	const float4& c = o.background;
	const float4& r = o.rect;
	nlohmann::ordered_json fields = {{"projection", int(frustum.type == OrthographicFrustum)}, {"fov", o.fov},
		{"orthographicSize", o.orthoSize}, {"near", frustum.nearPlaneDistance}, {"far", frustum.farPlaneDistance}, {"aspectMode", o.aspect},
		{"customAspect", o.ratio}, {"clearFlags", int(o.clear)}, {"background", {c.x, c.y, c.z, c.w}}, {"skybox", o.skybox},
		{"renderMode", int(o.mode)}, {"depth", o.depth}, {"cullingMask", o.mask}, {"frustumCulling", o.culling}, {"targetTexture", o.target},
		{"postProcessing", o.postProcessing}, {"physicalCamera", o.physicalCamera}, {"aperture", o.aperture},
		{"shutterSeconds", o.shutterSeconds}, {"iso", o.iso}, {"daylight", o.daylight}, {"overrideEnvironment", o.overrideEnvironment},
		{"debugView", o.debugView}, {"viewport", {r.x, r.y, r.z, r.w}}};
#if LIGHTSTEAM_HAS_POLYX
	o.polyx.Save(fields);
#endif
	return fields;
}

void Camera::Configure(const nlohmann::ordered_json& data)
{
	nlohmann::ordered_json fields = Settings();
	if (!data.is_object())
		throw std::runtime_error("Expected camera settings");
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : data.items())
	{
		const std::string& key = keyEntry.key();
		const nlohmann::ordered_json& value = keyEntry.value();
		if (!fields.contains(key))
			throw std::runtime_error("Unknown camera setting " + key);
		nlohmann::ordered_json& field = fields.at(key);
		if (field.is_number_integer() && (!value.is_number_integer() || value < INT_MIN || value > INT_MAX))
			throw std::runtime_error("Invalid camera integer " + key);
		if (field.is_number() && (!value.is_number() || !std::isfinite(value.get<float>())))
			throw std::runtime_error("Invalid camera number " + key);
		field = value;
	}
	auto vector = [&](const char* key)
	{
		const nlohmann::ordered_json& a = fields.at(key);
		if (!a.is_array() || a.size() != 4)
			throw std::runtime_error("Expected four camera values");
		for (const nlohmann::ordered_json& v : a)
			if (!v.is_number() || !(v >= 0 && v <= 1))
				throw std::runtime_error("Expected camera values in [0,1]");
		return float4(a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>());
	};
	CameraOptions next;
	next.rect = vector("viewport");
	next.background = vector("background");
	const float4& r = next.rect;
	if (r.z <= 0 || r.w <= 0 || r.x + r.z > 1 || r.y + r.w > 1)
		throw std::runtime_error("Viewport must fit inside the target and have positive size");
	next.aspect = fields.at("aspectMode");
	next.ratio = fields.at("customAspect");
	next.orthoSize = fields.at("orthographicSize");
	next.fov = fields.at("fov");
	float zNear = fields.at("near"), zFar = fields.at("far");
	if (next.aspect < 0 || next.aspect > 6 || next.ratio <= 0 || next.orthoSize <= 0 || next.fov < 1 || next.fov > 179 || zNear <= 0 ||
		zNear >= zFar)
		throw std::runtime_error("Camera requires FOV 1-179, positive aspect and size, and 0 < near < far");
	int projection = fields.at("projection"), mode = fields.at("renderMode"), clear = fields.at("clearFlags");
	if (projection < 0 || projection > 1 || mode < 0 || mode > 2 || clear < 0 || clear > 3)
		throw std::runtime_error("Unknown camera mode");
	next.mode = CameraOptions::Mode(mode);
	next.clear = CameraOptions::Clear(clear);
	next.depth = fields.at("depth");
	next.culling = fields.at("frustumCulling");
	next.mask = fields.at("cullingMask");
	next.skybox = fields.at("skybox").get<std::string>();
	next.target = fields.at("targetTexture").get<std::string>();
	next.postProcessing = fields.at("postProcessing");
	next.overrideEnvironment = fields.at("overrideEnvironment");
	next.physicalCamera = fields.at("physicalCamera");
	next.aperture = fields.at("aperture");
	next.shutterSeconds = fields.at("shutterSeconds");
	next.iso = fields.at("iso");
	if (next.aperture < .5f || next.aperture > 128 || next.shutterSeconds < 1.f / 32000 || next.shutterSeconds > 60 || next.iso < 1 ||
		next.iso > 409600)
		throw std::runtime_error("Physical camera requires f/0.5 to f/128, 1/32000 to 60 seconds and ISO 1 to 409600");
	next.debugView = fields.at("debugView");
	if (next.debugView < 0 || next.debugView > 6)
		throw std::runtime_error("Unknown camera debug view");
	next.daylight = fields.at("daylight");
	if (next.daylight < 0 || next.daylight > 8)
		throw std::runtime_error("Camera daylight must be between 0 and 8");
#if LIGHTSTEAM_HAS_POLYX
	next.polyx.Load(fields);
#endif
	float aspect = frustum.type == OrthographicFrustum ? frustum.orthographicWidth / frustum.orthographicHeight
													   : tanf(frustum.horizontalFov * .5f) / tanf(frustum.verticalFov * .5f);
	const bool retarget = next.mode != options.mode || next.target != options.target || next.postProcessing != options.postProcessing;
	if (retarget || next.clear != options.clear || next.mask != options.mask)
		ResetMotion();
	if (retarget)
		ResetExposure();
	options = std::move(next);
	frustum.type = projection ? OrthographicFrustum : PerspectiveFrustum;
	frustum.nearPlaneDistance = zNear;
	frustum.farPlaneDistance = zFar;
	if (projection)
		frustum.orthographicHeight = options.orthoSize * 2;
	else
		frustum.verticalFov = math::DegToRad(options.fov);
	SetAspectRatio(aspect);
}

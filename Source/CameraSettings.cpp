#include "Camera.h"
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
	if (shadowResolution && shadowResolution != 128 && shadowResolution != 256 &&
		shadowResolution != 512 && shadowResolution != 1024)
		throw std::runtime_error("Shadow limit must be 0, 128, 256, 512 or 1024");
	if (!(shadowDistance == 0 || (shadowDistance >= .1f && shadowDistance <= 1e6f)))
		throw std::runtime_error("Shadow distance must be zero or between 0.1 and 1000000");
	if (antiAliasing < -1 || antiAliasing > 4 || antiAliasing == 3)
		throw std::runtime_error("Unknown anti-aliasing setting");
	if (!(ambientOcclusion >= 0 && ambientOcclusion <= 2 && occlusionRadius >= .01f &&
		occlusionRadius <= 10 && occlusionSamples >= 4 && occlusionSamples <= 16))
		throw std::runtime_error("Ambient occlusion requires strength 0–2, radius 0.01–10 and 4–16 samples");
	if (!(contactShadows >= 0 && contactShadows <= 2 && softShadows >= 0 && softShadows <= 12 &&
		screenReflections >= 0 && screenReflections <= 1))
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
	auto area = options.Viewport(width, height);
	SetAspectRatio(float(area.width) / area.height);
	return area;
}

void Camera::CopyView(const Camera& source)
{
	rasterMapping.reset();
	jitter = float2::zero;
	preExposure = 1;
	environment = source.environment;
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

void Camera::PrepareExposure(const CameraMapping& mapping, int width, int height)
{
	const auto& lens = mapping.lens;
	const auto& last = metered;
	const bool stopped = GameTime::IsStopped();
	const bool orthographic = lens.type == OrthographicFrustum;
	const float aperture = orthographic ? lens.orthographicHeight : tanf(lens.verticalFov * .5f);
	const float reach = orthographic ? aperture : 5.f;
	const auto profile = Profile();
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
	if (last.profile != profile || resize || cut || stopped != last.stopped) metering.Reset();
	float delta = stopped ? time - last.time : GameTime::GetDeltaTime();
	metering.rate = options.adaptationRate;
	metering.delta = last.frame && last.frame != frame ? (std::max)(0.f, delta) : 0.f;
	metered = {frame, width, height, mapping.width, mapping.height, profile, stopped, orthographic,
		aperture, time, lens.pos, lens.front, lens.up};
}

nlohmann::ordered_json Camera::Settings() const
{
	const auto& o = options;
	const auto& c = o.background;
	const auto& r = o.rect;
	const auto& grid = o.polyx;
	auto volumes = nlohmann::ordered_json::array();
	for (const auto& v : o.post.gradingVolumes)
	{
		volumes.push_back({{"center", v.center}, {"radius", v.radius}, {"blendDistance", v.blendDistance},
			{"weight", v.weight}, {"exposure", v.exposure}, {"temperature", v.temperature}, {"tint", v.tint},
			{"contrast", v.contrast}, {"saturation", v.saturation}, {"localExposure", v.localExposure}});
	}
	auto palette = nlohmann::ordered_json::array();
	for (int i = 0; i < o.post.paletteSize; ++i) palette.push_back(o.post.palette[i]);
	return {
		{"projection", int(frustum.type == OrthographicFrustum)}, {"fov", o.fov}, {"orthographicSize", o.orthoSize},
		{"near", frustum.nearPlaneDistance}, {"far", frustum.farPlaneDistance},
		{"aspectMode", o.aspect}, {"customAspect", o.ratio},
		{"clearFlags", int(o.clear)}, {"background", {c.x, c.y, c.z, c.w}}, {"skybox", o.skybox},
		{"renderMode", int(o.mode)}, {"depth", o.depth}, {"cullingMask", o.mask}, {"frustumCulling", o.culling},
		{"targetTexture", o.target}, {"postMaterial", o.postMaterial},
		{"profile", o.profile}, {"profileAsset", o.profileAsset}, {"exposure", o.exposure}, {"autoExposure", o.autoExposure}, {"adaptationRate", o.adaptationRate},
		{"physicalCamera", o.physicalCamera}, {"aperture", o.aperture}, {"shutterSeconds", o.shutterSeconds}, {"iso", o.iso},
		{"overridePost", o.overridePost}, {"daylight", o.daylight}, {"overrideEnvironment", o.overrideEnvironment},
		{"toneMap", o.toneMap}, {"fxaa", o.fxaa}, {"samples", o.samples},
		{"overrideQuality", o.overrideQuality}, {"renderScale", o.standardQuality.renderScale},
		{"dynamicResolution", o.standardQuality.dynamicResolution}, {"minRenderScale", o.standardQuality.minRenderScale},
		{"frameBudget", o.standardQuality.frameBudget}, {"temporalUpscaling", o.standardQuality.temporalUpscaling},
		{"shadowLimit", o.standardQuality.shadowResolution}, {"shadowRange", o.standardQuality.shadowDistance},
		{"ambientOcclusion", o.standardQuality.ambientOcclusion}, {"occlusionRadius", o.standardQuality.occlusionRadius},
		{"occlusionSamples", o.standardQuality.occlusionSamples},
		{"gtao", o.standardQuality.gtao},
		{"contactShadows", o.standardQuality.contactShadows},
		{"softShadows", o.standardQuality.softShadows},
		{"screenReflections", o.standardQuality.screenReflections},
		{"cacheShadows", o.standardQuality.cacheShadows}, {"debugView", o.debugView},
		{"temperature", o.post.temperature}, {"tint", o.post.tint},
		{"fogDensity", o.post.fogDensity}, {"fogHeight", o.post.fogHeight},
		{"fogFalloff", o.post.fogFalloff}, {"fogColor", o.post.fogColor},
		{"bloom", o.post.bloom}, {"bloomThreshold", o.post.bloomThreshold}, {"saturation", o.post.saturation},
		{"lift", o.post.lift}, {"gamma", o.post.gamma}, {"gain", o.post.gain},
		{"gradingLut", o.post.gradingLut}, {"lutStrength", o.post.lutStrength}, {"localExposure", o.post.localExposure},
		{"gradingVolumes", volumes}, {"depthOfField", o.post.depthOfField}, {"focusDistance", o.post.focusDistance},
		{"motionBlur", o.post.motionBlur}, {"grain", o.post.grain}, {"lensDistortion", o.post.lensDistortion},
		{"chromaticAberration", o.post.chromaticAberration},
		{"contrast", o.post.contrast}, {"vignette", o.post.vignette}, {"outline", o.post.outline}, {"crease", o.post.crease},
		{"outlineWidth", o.post.outlineWidth}, {"inkColor", o.post.inkColor}, {"colorLevels", o.post.colorLevels},
		{"palette", palette}, {"dither", o.post.dither},
		{"pixelRows", grid.pixelRows}, {"pixelFit", int(grid.pixelFit)}, {"pixelColumns", grid.pixelColumns},
		{"pixelZoom", grid.pixelZoom}, {"pixelSnapping", grid.pixelSnapping},
		{"smoothPan", grid.smoothPan}, {"snapDuringTurns", grid.snapDuringTurns},
		{"wallFade", grid.wallFade}, {"revealMask", grid.revealMask}, {"wallMask", grid.wallMask},
		{"poseRate", grid.poseRate}, {"texelSplatting", grid.texelSplatting}, {"probeResolution", grid.probeResolution},
		{"probeSpacing", grid.probeSpacing}, {"viewport", {r.x, r.y, r.z, r.w}}};
}

static std::array<float, 3> CameraColor(const nlohmann::ordered_json& value, float low = 0, float high = 1)
{
	if (!value.is_array() || value.size() != 3) throw std::runtime_error("Expected an RGB camera color");
	for (const auto& channel : value)
	{
		if (!channel.is_number() || !(channel.get<float>() >= low && channel.get<float>() <= high))
			throw std::runtime_error("Camera vector channel out of range");
	}
	return value.get<std::array<float, 3>>();
}

static GradingVolume ReadVolume(const nlohmann::ordered_json& fields)
{
	if (!fields.is_object()) throw std::runtime_error("Expected a grading volume");
	GradingVolume result;
	for (const auto& [key, value] : fields.items())
	{
		if (key == "center")
		{
			result.center = CameraColor(value, -1e8f, 1e8f);
			continue;
		}
		auto read = [&](float low, float high)
		{
			if (!value.is_number() || !(value >= low && value <= high))
				throw std::runtime_error("Invalid grading volume " + key);
			return value.get<float>();
		};
		if (key == "radius") result.radius = read(0, 1e6f);
		else if (key == "blendDistance") result.blendDistance = read(0, 1e6f);
		else if (key == "weight") result.weight = read(0, 1);
		else if (key == "exposure") result.exposure = read(-16, 16);
		else if (key == "temperature") result.temperature = read(-1, 1);
		else if (key == "tint") result.tint = read(-1, 1);
		else if (key == "contrast") result.contrast = read(0, 2);
		else if (key == "saturation") result.saturation = read(0, 2);
		else if (key == "localExposure") result.localExposure = read(0, 1);
		else throw std::runtime_error("Unknown grading volume field " + key);
	}
	return result;
}

void Camera::Configure(const nlohmann::ordered_json& data)
{
	auto fields = Settings();
	if (!data.is_object()) throw std::runtime_error("Expected camera settings");
	for (const auto& [key, value] : data.items())
	{
		auto& field = fields.at(key);
		if (field.is_number_integer() && (!value.is_number_integer() || value < INT_MIN || value > INT_MAX))
			throw std::runtime_error("Invalid camera integer " + key);
		if (field.is_number() && (!value.is_number() || !std::isfinite(value.get<float>())))
			throw std::runtime_error("Invalid camera number " + key);
		field = value;
	}
	auto vector = [&](const char* key)
	{
		const auto& a = fields.at(key);
		if (!a.is_array() || a.size() != 4) throw std::runtime_error("Expected four camera values");
		for (auto& v : a)
			if (!v.is_number() || !(v >= 0 && v <= 1)) throw std::runtime_error("Expected camera values in [0,1]");
		return float4(a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>());
	};
	CameraOptions next;
	next.rect = vector("viewport");
	next.background = vector("background");
	const auto& r = next.rect;
	if (r.z <= 0 || r.w <= 0 || r.x + r.z > 1 || r.y + r.w > 1)
		throw std::runtime_error("Viewport must fit inside the target and have positive size");
	next.aspect = fields.at("aspectMode");
	next.ratio = fields.at("customAspect");
	next.orthoSize = fields.at("orthographicSize");
	next.fov = fields.at("fov");
	float zNear = fields.at("near"), zFar = fields.at("far");
	if (next.aspect < 0 || next.aspect > 6 || next.ratio <= 0 || next.orthoSize <= 0 ||
		next.fov < 1 || next.fov > 179 || zNear <= 0 || zNear >= zFar)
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
	next.postMaterial = fields.at("postMaterial").get<std::string>();
	next.profile = fields.at("profile").get<RenderProfile>();
	next.profileAsset = fields.at("profileAsset").get<std::string>();
	next.overridePost = fields.at("overridePost");
	next.overrideEnvironment = fields.at("overrideEnvironment");
	next.exposure = fields.at("exposure");
	next.autoExposure = fields.at("autoExposure");
	next.physicalCamera = fields.at("physicalCamera");
	next.aperture = fields.at("aperture");
	next.shutterSeconds = fields.at("shutterSeconds");
	next.iso = fields.at("iso");
	if (next.aperture < .5f || next.aperture > 128 || next.shutterSeconds < 1.f / 32000 ||
		next.shutterSeconds > 60 || next.iso < 1 || next.iso > 409600)
		throw std::runtime_error("Physical camera requires f/0.5 to f/128, 1/32000 to 60 seconds and ISO 1 to 409600");
	next.adaptationRate = fields.at("adaptationRate");
	if (next.adaptationRate < .1f || next.adaptationRate > 20.f)
		throw std::runtime_error("Camera adaptation rate must be between 0.1 and 20");
	next.toneMap = fields.at("toneMap");
	next.fxaa = fields.at("fxaa");
	next.samples = fields.at("samples");
	if (next.samples != 1 && next.samples != 2 && next.samples != 4)
		throw std::runtime_error("Camera samples must be 1, 2 or 4");
	if (next.fxaa && next.samples > 1)
	{
		if (data.contains("fxaa") && !data.contains("samples")) next.samples = 1;
		else next.fxaa = false;
	}
	auto post = [&](const char* key, float maximum)
	{
		float value = fields.at(key);
		if (value < 0 || value > maximum)
			throw std::runtime_error(std::string("Camera ") + key + " must be between 0 and " + std::to_string(int(maximum)));
		return value;
	};
	next.overrideQuality = fields.at("overrideQuality");
	next.standardQuality.renderScale = fields.at("renderScale");
	next.standardQuality.dynamicResolution = fields.at("dynamicResolution");
	next.standardQuality.minRenderScale = fields.at("minRenderScale");
	next.standardQuality.frameBudget = fields.at("frameBudget");
	next.standardQuality.temporalUpscaling = fields.at("temporalUpscaling");
	next.standardQuality.shadowResolution = fields.at("shadowLimit");
	next.standardQuality.shadowDistance = fields.at("shadowRange");
	next.standardQuality.ambientOcclusion = fields.at("ambientOcclusion");
	next.standardQuality.occlusionRadius = fields.at("occlusionRadius");
	next.standardQuality.occlusionSamples = fields.at("occlusionSamples");
	next.standardQuality.gtao = fields.at("gtao");
	next.standardQuality.contactShadows = fields.at("contactShadows");
	next.standardQuality.softShadows = fields.at("softShadows");
	next.standardQuality.screenReflections = fields.at("screenReflections");
	next.standardQuality.cacheShadows = fields.at("cacheShadows");
	next.standardQuality.Validate();
	next.debugView = fields.at("debugView");
	if (next.debugView < 0 || next.debugView > 6) throw std::runtime_error("Unknown camera debug view");
	next.post.temperature = fields.at("temperature");
	next.post.tint = fields.at("tint");
	if (std::abs(next.post.temperature) > 1 || std::abs(next.post.tint) > 1)
		throw std::runtime_error("White balance controls must be between -1 and 1");
	next.post.fogDensity = post("fogDensity", 2);
	next.post.fogHeight = fields.at("fogHeight");
	if (std::abs(next.post.fogHeight) > 1e6f) throw std::runtime_error("Invalid fog height");
	next.post.fogFalloff = post("fogFalloff", 10);
	next.post.fogColor = CameraColor(fields.at("fogColor"));
	next.daylight = post("daylight", 8);
	next.post.bloom = post("bloom", 5);
	next.post.bloomThreshold = post("bloomThreshold", 100);
	next.post.saturation = post("saturation", 2);
	next.post.lift = CameraColor(fields.at("lift"), -1, 1);
	next.post.gamma = CameraColor(fields.at("gamma"), .1f, 4);
	next.post.gain = CameraColor(fields.at("gain"), 0, 4);
	next.post.gradingLut = fields.at("gradingLut").get<std::string>();
	next.post.lutStrength = post("lutStrength", 1);
	next.post.localExposure = post("localExposure", 1);
	const auto& volumes = fields.at("gradingVolumes");
	if (!volumes.is_array() || volumes.size() > 64) throw std::runtime_error("Expected up to 64 grading volumes");
	for (const auto& entry : volumes) next.post.gradingVolumes.push_back(ReadVolume(entry));
	next.post.depthOfField = post("depthOfField", 1);
	next.post.focusDistance = post("focusDistance", 1e6f);
	if (next.post.focusDistance < .01f) throw std::runtime_error("Minimum focus distance is 0.01 m");
	next.post.motionBlur = post("motionBlur", 1);
	next.post.grain = post("grain", 1);
	next.post.lensDistortion = fields.at("lensDistortion");
	if (std::abs(next.post.lensDistortion) > 1) throw std::runtime_error("Lens distortion must be between -1 and 1");
	next.post.chromaticAberration = post("chromaticAberration", 1);
	next.post.contrast = post("contrast", 2);
	next.post.vignette = post("vignette", 1);
	next.post.outline = post("outline", 1);
	next.post.crease = post("crease", 180);
	if (next.post.crease > 0 && next.post.crease < 1)
		throw std::runtime_error("Crease must be off (0) or an angle from 1 to 180 degrees");
	next.post.outlineWidth = fields.at("outlineWidth");
	if (next.post.outlineWidth < 1 || next.post.outlineWidth > 4)
		throw std::runtime_error("Outline width must be 1 to 4 pixels");
	next.post.inkColor = CameraColor(fields.at("inkColor"));
	next.post.colorLevels = fields.at("colorLevels");
	if (next.post.colorLevels < 0 || next.post.colorLevels == 1 || next.post.colorLevels > 256)
		throw std::runtime_error("Camera color levels must be off (0) or 2 to 256 per channel");
	const auto& palette = fields.at("palette");
	if (!palette.is_array() || palette.size() > next.post.palette.size())
		throw std::runtime_error("Expected a palette of up to 16 RGB colors");
	for (const auto& entry : palette) next.post.palette[next.post.paletteSize++] = CameraColor(entry);
	next.post.dither = post("dither", 1);
	auto& grid = next.polyx;
	grid.pixelRows = fields.at("pixelRows");
	grid.pixelColumns = fields.at("pixelColumns");
	int fit = fields.at("pixelFit");
	grid.pixelZoom = fields.at("pixelZoom");
	grid.pixelSnapping = fields.at("pixelSnapping");
	grid.smoothPan = fields.at("smoothPan");
	grid.snapDuringTurns = fields.at("snapDuringTurns");
	grid.wallFade = post("wallFade", 1);
	grid.revealMask = fields.at("revealMask");
	grid.wallMask = fields.at("wallMask");
	grid.poseRate = fields.at("poseRate");
	grid.texelSplatting = fields.at("texelSplatting");
	grid.probeResolution = fields.at("probeResolution");
	grid.probeSpacing = fields.at("probeSpacing");
	if (grid.probeResolution < 16 || grid.probeResolution > 512 || grid.probeSpacing < .01f || grid.probeSpacing > 100)
		throw std::runtime_error("Texel splatting requires 16-512 texels per face and 0.01-100 world units per grid cell");
	if (next.exposure < -16 || next.exposure > 16)
		throw std::runtime_error("Camera requires exposure -16 to 16 stops");
	if (fit < 0 || fit > 2 || grid.pixelRows < 1 || grid.pixelRows > 4320 || grid.pixelColumns < 1 || grid.pixelColumns > 8192)
		throw std::runtime_error("Invalid pixel grid. Use 1-4320 rows, 1-8192 columns and fit mode 0-2");
	if (grid.pixelZoom < 1 || grid.pixelZoom > 16 || grid.poseRate < 0 || grid.poseRate > 120)
		throw std::runtime_error("Invalid pixel zoom (1-16) or pose rate (0-120 Hz)");
	grid.pixelFit = PolyxViewSettings::Fit(fit);
	float aspect = frustum.type == OrthographicFrustum ? frustum.orthographicWidth / frustum.orthographicHeight :
		tanf(frustum.horizontalFov * .5f) / tanf(frustum.verticalFov * .5f);
	if (next.mode != options.mode || next.target != options.target || next.profile != options.profile ||
		next.profileAsset != options.profileAsset || next.clear != options.clear || next.mask != options.mask ||
		next.postMaterial != options.postMaterial) ResetMotion();
	if (options.autoExposure && (!next.autoExposure || options.profile != next.profile || options.profileAsset != next.profileAsset ||
		options.mode != next.mode || options.target != next.target)) ResetExposure();
	options = std::move(next);
	frustum.type = projection ? OrthographicFrustum : PerspectiveFrustum;
	frustum.nearPlaneDistance = zNear;
	frustum.farPlaneDistance = zFar;
	if (projection) frustum.orthographicHeight = options.orthoSize * 2;
	else frustum.verticalFov = math::DegToRad(options.fov);
	SetAspectRatio(aspect);
}

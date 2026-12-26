#include "Camera.h"
#include "Nlohmann/json.hpp"
#include <algorithm>
#include <cmath>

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
	options = source.options;
	frustum = source.frustum;
	position = source.position;
	reference = source.reference;
	drawMode = source.drawMode;
}

nlohmann::ordered_json Camera::Settings() const
{
	const auto& o = options;
	const auto& c = o.background;
	const auto& r = o.rect;
	return {
		{"projection", int(frustum.type == OrthographicFrustum)}, {"fov", o.fov}, {"orthographicSize", o.orthoSize},
		{"near", frustum.nearPlaneDistance}, {"far", frustum.farPlaneDistance},
		{"aspectMode", o.aspect}, {"customAspect", o.ratio},
		{"clearFlags", int(o.clear)}, {"background", {c.x, c.y, c.z, c.w}}, {"skybox", o.skybox},
		{"renderMode", int(o.mode)}, {"depth", o.depth}, {"cullingMask", o.mask}, {"frustumCulling", o.culling},
		{"targetTexture", o.target}, {"viewport", {r.x, r.y, r.z, r.w}}};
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
	float aspect = frustum.type == OrthographicFrustum ? frustum.orthographicWidth / frustum.orthographicHeight :
		tanf(frustum.horizontalFov * .5f) / tanf(frustum.verticalFov * .5f);
	options = std::move(next);
	frustum.type = projection ? OrthographicFrustum : PerspectiveFrustum;
	frustum.nearPlaneDistance = zNear;
	frustum.farPlaneDistance = zFar;
	if (projection) frustum.orthographicHeight = options.orthoSize * 2;
	else frustum.verticalFov = math::DegToRad(options.fov);
	SetAspectRatio(aspect);
}

#define NOMINMAX
#include "VaultViewport.h"
#include "AssetVault.h"
#include "GameConfig.h"
#include <fstream>
#include <ImGui/imgui.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace AssetVault
{
	void ViewportSettings::Load(const fs::path& root)
	{
		*this = {};
		try
		{
			const std::filesystem::path path = CacheFile(root, "Viewport.json");
			if (!fs::exists(path) || fs::file_size(path) > 4096)
				return;
			std::ifstream stream(path, std::ios::binary);
			nlohmann::json data = Json::parse(stream, nullptr, false);
			if (!data.is_object())
				return;
			if (data["height"].is_number())
			{
				const float saved = data["height"].get<float>();
				if (std::isfinite(saved) && saved > 0)
					height = saved;
			}
			if (data["floor"].is_boolean())
				floor = data["floor"];
			if (data["grid"].is_boolean())
				grid = data["grid"];
			if (data["skybox"].is_boolean())
				skybox = data["skybox"];
		}
		catch (const std::exception&)
		{
			// A damaged preference file must not prevent opening the Vault.
		}
	}

	void ViewportSettings::Save(const fs::path& root) const
	{
		const Json data = {{"height", height}, {"floor", floor}, {"grid", grid}, {"skybox", skybox}};
		GameFiles::Replace(CacheFile(root, "Viewport.json"), data.dump());
	}

	void ViewportCamera::Frame(float yaw, float pitch, float3 halfSize)
	{
		const float ca = cosf(yaw), sa = sinf(yaw), cb = cosf(pitch), sb = sinf(pitch);
		// Like a Scene camera, keep +X on the right when looking along +Z.
		right = {-ca, 0, -sa};
		up = {sa * sb, cb, -ca * sb};
		back = {-sa * cb, sb, ca * cb};
		ground = -halfSize.y;

		// Fit the reference pose at the default angle so orbiting never changes the zoom.
		const float wide = cosf(defaultYaw) * halfSize.x + sinf(defaultYaw) * halfSize.z;
		const float deep = sinf(defaultYaw) * halfSize.x + cosf(defaultYaw) * halfSize.z;
		const float tall = cosf(defaultPitch) * halfSize.y + sinf(defaultPitch) * deep;
		const float front = sinf(defaultPitch) * halfSize.y + cosf(defaultPitch) * deep;
		const float extent = std::max(tall, wide * height / width);
		distance = std::max(1.6f, front + 1.12f * focal * extent) / zoom;
		farPlane = std::max(100.f, distance + 1.f);
	}

	namespace
	{
		struct GroundPlane
		{
			const ViewportCamera& camera;
			ImVec2 center;
			float focal, altitude;

			ImVec2 Project(float3 point) const
			{
				const float scale = focal / (camera.distance - point.Dot(camera.back));
				return {center.x + point.Dot(camera.right) * scale, center.y - point.Dot(camera.up) * scale};
			}

			float InverseDepth(float y) const
			{
				return (camera.back.y + (y - center.y) * camera.up.y / focal) / altitude;
			}

			float3 OnFloor(float x, float y) const
			{
				float3 ray = camera.right * ((x - center.x) / focal) - camera.up * ((y - center.y) / focal) - camera.back;
				return camera.back * camera.distance + ray / InverseDepth(y);
			}
		};

		void DrawGrid(ImDrawList& draw, ImVec2 origin, ImVec2 end, const GroundPlane& plane, float spacing, bool major, bool light)
		{
			// Stop each grid scale before neighboring lines converge to a few pixels.
			const AssetVault::ViewportCamera& camera = plane.camera;
			const float limit = sqrtf(plane.focal * plane.altitude * spacing / 2.f);
			const float top =
				std::max(origin.y, plane.center.y + plane.focal * (plane.altitude / limit - camera.back.y) / std::max(camera.up.y, .0001f));
			if (top >= end.y)
				return;

			const float3 corners[] = {
				plane.OnFloor(origin.x, top), plane.OnFloor(end.x, top), plane.OnFloor(end.x, end.y), plane.OnFloor(origin.x, end.y)};
			const int first = draw.VtxBuffer.Size;
			const int alpha = major ? 76 : 47;
			const ImU32 color = light ? IM_COL32(210, 218, 228, alpha) : IM_COL32(66, 78, 94, alpha);
			for (int axis : {0, 2})
			{
				const std::pair<float, float> lowPair = std::minmax({corners[0][axis], corners[1][axis], corners[2][axis], corners[3][axis]});
				const float& low = lowPair.first;
				const float& high = lowPair.second;
				for (int line = int(ceilf(low / spacing)); line * spacing <= high; ++line)
				{
					if (!major && line % 5 == 0)
						continue;
					const float position = line * spacing;
					ImVec2 segment[2];
					int count = 0;
					for (int i = 0; i < 4 && count < 2; ++i)
					{
						const float3& a = corners[i];
						const float3& b = corners[(i + 1) % 4];
						if ((a[axis] < position) == (b[axis] < position))
							continue;
						const float t = (position - a[axis]) / (b[axis] - a[axis]);
						segment[count++] = plane.Project(a + (b - a) * t);
					}
					if (count == 2)
						draw.AddLine(segment[0], segment[1], color);
				}
			}

			// Preserve the antialiased edge alpha while fading toward the horizon.
			for (int i = first; i < draw.VtxBuffer.Size; ++i)
			{
				ImDrawVert& vertex = draw.VtxBuffer[i];
				const float fade = std::clamp(limit * plane.InverseDepth(vertex.pos.y) - 1.f, 0.f, 1.f);
				const unsigned int opacity = (vertex.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT;
				vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (ImU32(opacity * fade) << IM_COL32_A_SHIFT);
			}
		}

		void DrawContactShadow(ImDrawList& draw, const GroundPlane& plane)
		{
			const AssetVault::ViewportCamera& camera = plane.camera;
			float3 center = camera.shadowCenter;
			const float3 radius = camera.shadowRadius;
			const float lift = std::max(0.f, center.y - radius.y - camera.ground);
			center.y = camera.ground;
			const float depth = camera.distance - center.Dot(camera.back);
			if (depth <= camera.nearPlane)
				return;
			const float spread = .07f + lift * .3f;
			const float strength = 1.f / (1 + lift * 6);
			constexpr int sides = 32;
			float3 rim[sides];
			for (int i = 0; i < sides; ++i)
			{
				const float angle = 2 * std::numbers::pi_v<float> * i / sides;
				rim[i] = {(radius.x + spread) * cosf(angle), 0, (radius.z + spread) * sinf(angle)};
			}

			// Interpolate opacity across concentric rings for a continuous penumbra.
			constexpr int rings = 10;
			const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
			draw.PrimReserve(rings * sides * 6, (rings + 1) * sides);
			for (int ring = 0; ring <= rings; ++ring)
			{
				const float scale = 1.5f * ring / rings;
				const int alpha = ring == rings ? 0 : int(48 * strength * expf(-2.f * scale * scale) + .5f);
				const unsigned int first = draw._VtxCurrentIdx;
				for (int i = 0; i < sides; ++i)
				{
					float3 offset = rim[i] * scale;
					const float approach = offset.Dot(camera.back);
					if (approach > depth - camera.nearPlane)
						offset *= (depth - camera.nearPlane) / approach;
					draw.PrimWriteVtx(plane.Project(center + offset), uv, IM_COL32(31, 40, 58, alpha));
					if (ring == 0)
						continue;
					const unsigned int a = first + i;
					const unsigned int b = first + (i + 1) % sides;
					draw.PrimWriteIdx(ImDrawIdx(a - sides));
					draw.PrimWriteIdx(ImDrawIdx(a));
					draw.PrimWriteIdx(ImDrawIdx(b));
					draw.PrimWriteIdx(ImDrawIdx(b));
					draw.PrimWriteIdx(ImDrawIdx(b - sides));
					draw.PrimWriteIdx(ImDrawIdx(a - sides));
				}
			}
		}
	}

	void DrawViewportBackground(ImDrawList& draw, ImVec2 origin, ImVec2 size, const ViewportCamera& camera, const ViewportSettings& settings)
	{
		if (size.x <= 0 || size.y <= 0)
			return;
		const ImVec2 end(origin.x + size.x, origin.y + size.y);
		const ImVec2 center(origin.x + size.x * .5f, origin.y + size.y * .5f);
		const float focal = size.y * .5f * camera.focal;
		const float altitude = camera.distance * camera.back.y - camera.ground;
		const float horizon = center.y - focal * camera.back.y / std::max(camera.up.y, .0001f);
		if (settings.skybox)
		{
			const ImU32 sky = IM_COL32(115, 168, 222, 255);
			const ImU32 mist = IM_COL32(246, 250, 254, 255);
			draw.AddRectFilled(origin, end, mist);
			const float blue = horizon - focal * .3f;
			if (blue > origin.y)
				draw.AddRectFilled(origin, {end.x, std::min(blue, end.y)}, sky);
			if (blue < end.y && horizon > origin.y)
				draw.AddRectFilledMultiColor({origin.x, blue}, {end.x, horizon}, sky, sky, mist, mist);
		}

		if (altitude <= camera.nearPlane || horizon >= end.y)
			return;
		const GroundPlane plane{camera, center, focal, altitude};
		if (settings.floor)
			draw.AddRectFilled({origin.x, std::max(origin.y, horizon)}, end, IM_COL32_WHITE);
		if (settings.grid)
		{
			float spacing = .2f;
			while (spacing * focal < 10 * camera.distance)
				spacing *= 5;
			const bool light = !settings.floor && !settings.skybox;
			DrawGrid(draw, origin, end, plane, spacing, false, light);
			DrawGrid(draw, origin, end, plane, spacing * 5, true, light);
		}
		if (settings.floor)
			DrawContactShadow(draw, plane);
	}
}

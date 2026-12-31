#pragma once
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Math/MathFunc.h"
#include "MathGeoLib/include/Math/Quat.h"
#include "MathGeoLib/include/Math/float2.h"
#include "Nlohmann/json_fwd.hpp"
#include <cstdint>
#include <string>

class Camera;
class ResourceMesh;
class ResourceTexture;

namespace Gizmos
{
	extern float4 color;
	extern float4x4 matrix;
	extern bool depthTest;
	extern float lineWidth;

	void DrawLine(float3 from, float3 to);
	void DrawRay(float3 origin, float3 direction);
	void DrawSphere(float3 center, float radius);
	void DrawCube(float3 center, float3 size);
	void DrawWireSphere(float3 center, float radius);
	void DrawWireCube(float3 center, float3 size);
	void DrawFrustum(float3 position, Quat rotation, float verticalFov, float nearPlane, float farPlane, float aspect);
	void DrawArc(float3 center, float3 normal, float3 from, float degrees, float radius);
	void DrawBezier(float3 start, float3 control1, float3 control2, float3 end);
	void DrawMesh(ResourceMesh* mesh, float3 position, Quat rotation, float3 scale);
	void DrawIcon(float3 position, ResourceTexture* texture, float pixels = 24);
	void DrawText(float2 pixels, const std::string& text);
	void DrawLabel(float3 position, const std::string& text);

	float3 PositionHandle(float3 position, Quat rotation = Quat::identity, const char* id = nullptr);
	Quat RotationHandle(Quat rotation, float3 position, const char* id = nullptr);
	float3 ScaleHandle(float3 scale, float3 position, Quat rotation, const char* id = nullptr);
	float RadiusHandle(float3 center, float radius, const char* id = nullptr);
	float3 Slider(float3 position, float3 direction, const char* id = nullptr);
	bool Button(float3 position, float pixels = 8, const char* id = nullptr);
	float3 FreeMoveHandle(float3 position, const char* id = nullptr);

	struct SnapSettings
	{
		bool move = false, rotate = false, scale = false, absolute = false;
		float distance = .25f, angle = 15.f, amount = .1f, cell = 1.f;
		float3 origin = float3::zero;
		Quat grid = Quat::identity;
	};

	void Begin(Camera& camera, float2 origin, float2 size, bool hovered, bool game = false, bool frozen = false);
	// A view inside an editor window. Its shapes and handles stay apart from those of the Scene and the Game.
	void BeginPanel(Camera& camera, float2 origin, float2 size, bool hovered);
	void End();
	bool CapturesMouse();
	void ClearGame();
	bool HasGeometry(bool game = false);
	void Render(bool game = false);
	// Draws the shapes of the panel into the target that is open.
	void RenderPanel();
	void Shutdown();
	void Reset();

	namespace Detail
	{
		struct Viewport
		{
			SnapSettings snaps;
			Camera* camera = nullptr;
			float4x4 projection;
			float2 origin, size;
			bool hovered = false, claimed = false, game = false, panel = false, frozen = false;
			unsigned active = 0, sequence = 0;
			bool submitted = false;
		};
		extern Viewport view;
		unsigned ControlID(const char* id);
		uint64_t IconTexture(ResourceTexture* texture);
		bool Project(float3 world, float2& pixel);
		void Triangle(float3 a, float3 b, float3 c);
		void Mesh(uint32_t geometry, const float4x4& model);
		void ClearGeometry(bool game);
		void ClearPanel();
		void ReleaseAssets(bool game, bool all = true);
		nlohmann::ordered_json Command(const nlohmann::ordered_json& command);
	}
}

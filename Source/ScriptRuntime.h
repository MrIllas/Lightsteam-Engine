#pragma once
#include "GameConfig.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include <functional>
#include <span>

class Application;
class Camera;
class ModuleAudio;
class GameObject;
namespace Scripts
{
	using Json = nlohmann::ordered_json;
	// UTF-8 request borrowed for one call. Each side copies the reply before releasing it.
	Json Invoke(const Json& request);
	GameObject* Find(GameObject* root, const std::string& id);
	Json Snapshot(GameObject* root);
	void Start(Application& app, const std::filesystem::path& assembly);
	using GizmoFields = std::function<void(const std::string&, const Json&)>;
	void DrawGizmos(Application&, const std::string& assembly, const std::string& selected, const GizmoFields&, const Json& filters);
	bool HasGameGizmos();
	void ReadSyntheticInput(std::span<uint8_t> keys, std::span<uint8_t> mouse, float& wheel);
	void BeginGameFrame();
	void DrawGameGizmos(Camera&, float x, float y, float width, float height, bool hovered);
	void ClosePreview();
	void Bind();
	void RegisterUI(GameObject* root);
	void Leave();
	void Stop();
	void Step(ModuleAudio& audio);
	void SpawnEffect(const std::string& prefab, const float4x4& world);
	bool Running();
	size_t ErrorCount();
	extern const Json* syntheticInput;
	extern bool gameFocused;
	extern Json messages;
}

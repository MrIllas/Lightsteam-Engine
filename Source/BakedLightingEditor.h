#pragma once

#include <array>
#include <string>
#include "Graphics.h"

class GameObject;
class ComponentMeshRenderer;
class CameraAsset;
class ComponentReflectionProbe;

namespace BakedLightingEditor
{
	void Probes(GameObject& root);
	void Surface(ComponentMeshRenderer& renderer);

	// Editor-owned. Record six views on demand and read them back between frames.
	class ProbeCapture
	{
	public:
		~ProbeCapture();
		void Draw(CameraAsset& sky, int slot);
		void Draw(ComponentReflectionProbe& probe);
		void Record(CameraAsset& sky, int slot);
		void Finish();
		void Reset();

	private:
		void RecordAt(const std::array<float, 3>& center);
		void Store(CameraAsset& sky, ComponentReflectionProbe* probe);

		std::array<Graphics::Handle, 6> targets{};
		std::string assetId, field, message, probeId, rootId;
		uint64_t serial = 0;
	};
}

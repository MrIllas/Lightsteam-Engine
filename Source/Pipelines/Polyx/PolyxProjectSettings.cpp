#include "../../Globals.h"
#include "../../WindowProjectSettings.h"

void WindowProjectSettings::DrawPolyxQuality(PolyxQuality& polyx)
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	if (ImGui::CollapsingHeader("Pixel grid", ImGuiTreeNodeFlags_DefaultOpen))
	{
		int fit = int(polyx.pixelFit);
		if (ImGui::Combo("Grid fit", &fit, "Adaptive columns\0Locked framing\0Fill\0"))
		{
			polyx.pixelFit = PolyxQuality::Fit(fit);
			dirty = true;
		}
		dirty |= ImGui::DragInt("Pixel rows", &polyx.pixelRows, 1, 1, 4320, "%d", clamp);
		if (polyx.pixelFit == PolyxQuality::Fit::Locked)
		{
			dirty |= ImGui::DragInt("Pixel columns", &polyx.pixelColumns, 1, 1, 8192, "%d", clamp);
		}
	}
	if (ImGui::CollapsingHeader("Texel splatting", ImGuiTreeNodeFlags_DefaultOpen))
	{
		dirty |= ImGui::DragInt("Probe resolution", &polyx.probeResolution, 1, 16, 512, "%d px", clamp);
		dirty |= ImGui::DragFloat("Probe spacing", &polyx.probeSpacing, .01f, .01f, 100, "%.2f m", clamp);
		ImGui::TextWrapped("Configure snapping, smoothing and texel splatting on each camera. Only Game views use pixel rendering.");
	}
}

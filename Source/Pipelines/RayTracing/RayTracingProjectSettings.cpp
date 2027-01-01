#include "../../Globals.h"
#include "../../WindowProjectSettings.h"
#include "../../Graphics.h"

void WindowProjectSettings::DrawRayQuality(RayQuality& rays)
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	if (!Graphics::RayQueriesSupported())
	{
		ImGui::TextWrapped("Ray queries are unavailable on this device. Forward+ lighting remains active.");
	}
	if (!ImGui::CollapsingHeader("Hardware ray tracing", ImGuiTreeNodeFlags_DefaultOpen))
		return;
	dirty |= ImGui::Checkbox("Ray-traced shadows", &rays.rayShadows);
	dirty |= ImGui::Checkbox("Ray-traced reflections", &rays.rayReflections);
	dirty |= ImGui::Checkbox("Ray-traced diffuse bounce", &rays.rayGI);
	if (!rays.rayShadows && !rays.rayReflections && !rays.rayGI)
		return;
	dirty |= ImGui::Checkbox("Half resolution", &rays.rayHalfResolution);
	dirty |= ImGui::SliderInt("Samples per pixel", &rays.raySamples, 1, 8, "%d", clamp);
	dirty |= ImGui::DragFloat("Ray distance", &rays.rayDistance, .2f, .1f, 10000, "%.1f m", clamp);
	if (rays.rayShadows)
	{
		dirty |= ImGui::DragFloat("Sun diameter", &rays.raySunAngle, .01f, 0, 30, "%.2f degrees", clamp);
		ImGui::SetItemTooltip("Up to four shadow-casting lights use ray queries. Remaining lights use the shadow atlas.");
	}
}

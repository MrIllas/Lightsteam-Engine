#include "../../Globals.h"
#include "../../WindowProjectSettings.h"
#include <algorithm>

void WindowProjectSettings::DrawForwardQuality(StandardQuality& quality)
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	if (ImGui::CollapsingHeader("Resolution and anti-aliasing", ImGuiTreeNodeFlags_DefaultOpen))
	{
		if (ImGui::SliderFloat("Render scale", &quality.renderScale, .5f, 1.f, "%.2f", clamp))
		{
			quality.minRenderScale = (std::min)(quality.minRenderScale, quality.renderScale);
			dirty = true;
		}
		dirty |= ImGui::Checkbox("Dynamic resolution", &quality.dynamicResolution);
		if (quality.dynamicResolution)
		{
			dirty |= ImGui::SliderFloat("Minimum scale", &quality.minRenderScale, .5f, quality.renderScale, "%.2f", clamp);
			dirty |= ImGui::SliderFloat("GPU budget", &quality.frameBudget, 1, 100, "%.2f ms", clamp);
		}
		dirty |= ImGui::Checkbox("Temporal upscaling", &quality.temporalUpscaling);
		ImGui::SetItemTooltip("Uses temporal anti-aliasing at full scale. Replaces MSAA and FXAA where supported.");
		const char* aa[] = {"Off", "FXAA", "MSAA 2x", "MSAA 4x"};
		int index = quality.antiAliasing == 4 ? 3 : quality.antiAliasing;
		if (ImGui::Combo("Anti-aliasing", &index, aa, IM_ARRAYSIZE(aa)))
		{
			quality.antiAliasing = index == 3 ? 4 : index;
			dirty = true;
		}
	}
	if (ImGui::CollapsingHeader("Shadows", ImGuiTreeNodeFlags_DefaultOpen))
	{
		const char* caps[] = {"Per light", "128", "256", "512", "1024"};
		int limit = 0;
		while (limit < 4 && quality.shadowResolution > (64 << limit))
			++limit;
		if (ImGui::Combo("Shadow limit", &limit, caps, IM_ARRAYSIZE(caps)))
		{
			quality.shadowResolution = limit ? 64 << limit : 0;
			dirty = true;
		}
		if (ImGui::DragFloat("Shadow range", &quality.shadowDistance, .5f, 0, 1e6f, "%.1f m", clamp))
		{
			if (quality.shadowDistance < .1f)
				quality.shadowDistance = 0;
			dirty = true;
		}
		ImGui::SetItemTooltip("Zero keeps each light's shadow distance.");
		dirty |= ImGui::Checkbox("Cache static shadows", &quality.cacheShadows);
		dirty |= ImGui::SliderFloat("Soft shadows (PCSS)", &quality.softShadows, 0, 12, "%.1f texels", clamp);
		dirty |= ImGui::SliderFloat("Sun contact shadows", &quality.contactShadows, 0, 2, "%.2f m", clamp);
	}
	if (ImGui::CollapsingHeader("Reflections and occlusion", ImGuiTreeNodeFlags_DefaultOpen))
	{
		dirty |= ImGui::SliderFloat("Screen reflections", &quality.screenReflections, 0, 1, "%.2f", clamp);
		dirty |= ImGui::Checkbox("Ground-truth AO (GTAO)", &quality.gtao);
		dirty |= ImGui::SliderFloat("Ambient occlusion", &quality.ambientOcclusion, 0, 2, "%.2f", clamp);
		if (quality.ambientOcclusion > 0)
		{
			dirty |= ImGui::DragFloat("Occlusion radius", &quality.occlusionRadius, .01f, .01f, 10.f, "%.2f m", clamp);
			dirty |= ImGui::SliderInt("Occlusion samples", &quality.occlusionSamples, 4, 16, "%d", clamp);
		}
	}
}

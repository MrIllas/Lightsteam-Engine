#include "InspectorComponents.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "ComponentReflectionProbe.h"
#include "WindowCodeEditor.h"
#include "ComponentScript.h"
#include "ComponentCamera.h"
#include "CameraAsset.h"
#include "ModuleCamera3D.h"
#include "TexelSplatting.h"
#include "ComponentMeshRenderer.h"
#include "ResourceMesh.h"
#include "GameObject.h"
#include "Physics.h"
#include "GameConfig.h"
#include <algorithm>
#include <stdexcept>

namespace Inspector
{
	namespace
	{
		void CameraDiagnostics(const ComponentCamera& component)
		{
			auto* cameras = CameraProperties::Instance();
			const auto& view = cameras->OwnsGameView(component) ? cameras->gameView : component.camera;
			if (view.stats.rendered && view.Quality().temporalUpscaling && !view.stats.temporalActive)
				ImGui::TextWrapped("Temporal reconstruction requires an independent Standard 3D view with readable depth and HDR.");
			if (view.options.autoExposure && view.stats.rendered && !view.stats.autoExposureActive)
				ImGui::TextWrapped("Using manual exposure. Auto exposure needs HDR, compute support and a compatible stack.");
			const auto aa = view.Quality().antiAliasing;
			const int requested = aa < 0 ? view.options.samples : (std::max)(aa, 1);
			if (requested > 1 && !view.stats.temporalActive)
			{
				if (view.Profile() == RenderProfile::Polyx)
					ImGui::TextWrapped("Polyx uses one sample per pixel. The MSAA setting applies to Standard 3D.");
				else if (view.stats.rendered && view.stats.effectiveSamples != requested)
					ImGui::TextWrapped("MSAA requests %dx. This device or camera stack uses %dx.", requested, view.stats.effectiveSamples);
			}
			if (view.standardStack)
			{
				ImGui::TextWrapped("This stack uses Standard to preserve shared depth or multiply blending. Match the grids and effects of Preserve views, or isolate multiply materials in a separate full-resolution pass.");
				return;
			}
			if (TexelSplatting::Enabled(view))
			{
				ImGui::TextWrapped("Experimental splatting uses each static opaque mesh's shader in the camera view. Depth checks reject hidden samples and ordinary geometry fills gaps.");
				using Status = TexelSplatting::Status;
				auto state = TexelSplatting::State(view);
				if (state == Status::NoDepth) ImGui::TextWrapped("Using ordinary geometry. Enable depth on the Render Texture.");
				if (state == Status::Unsupported) ImGui::TextWrapped("Using ordinary geometry. The device or shader cannot sample probe and camera depth.");
				if (state == Status::NoStaticMeshes) ImGui::TextWrapped("No eligible static opaque meshes in this culling mask.");
				if (state == Status::Captured || state == Status::Reused)
				{
					auto center = TexelSplatting::Origin(view);
					ImGui::Text("Probe %s at (%.2f, %.2f, %.2f)", state == Status::Captured ? "captured" : "reused", center.x, center.y, center.z);
				}
			}
			if (view.Profile() == RenderProfile::Polyx && view.options.polyx.pixelSnapping && view.frustum.type == PerspectiveFrustum)
				ImGui::TextWrapped("Perspective Polyx snaps motion at each pivot's depth. Select Orthographic for a uniform world grid and Smooth Pan.");
			if (!view.stats.height || view.Profile() != RenderProfile::Polyx) return;
			// Statistics already contain the fitted output dimensions.
			Camera fitted;
			fitted.CopyView(view);
			fitted.options.rect = float4(0, 0, 1, 1);
			fitted.options.aspect = 0;
			auto mapping = fitted.Mapping(view.stats.width, view.stats.height);
			if (!mapping.pixelated) return;
			float scale = float(mapping.content.height) / (mapping.crop.w * mapping.height);
			ImGui::Text("Grid %d x %d   Raster %d x %d   %.2fx", mapping.columns, mapping.rows, mapping.width, mapping.height, scale);
			if (mapping.reduced) ImGui::TextWrapped("The output is smaller than the grid. Reduce pixel rows to retain detail.");
			else if (view.options.polyx.pixelFit == PolyxViewSettings::Fit::Fill && fabsf(scale - roundf(scale)) > .0001f)
				ImGui::TextWrapped("Fill distributes fractional pixels unevenly. Adaptive or locked framing keeps integer scale.");
			if (view.frustum.type == OrthographicFrustum && mapping.snapMotion && !mapping.snap)
				ImGui::TextWrapped("Camera snapping pauses while turning. Objects still snap to the grid.");
			else if (mapping.snap && view.options.polyx.smoothPan && fabsf(scale - 1.f) < .0001f)
				ImGui::TextWrapped("At 1x, Smooth Pan moves in whole grid steps. Enlarge the view or lower Pixel Rows to reach 2x.");
		}

		bool HiddenKey(const std::string& key)
		{
			return key == "UUID" || key == "Type" || key == "Active" || key == "Entries" || key == "instanceId" || key == "shape" ||
				   key == "enabled" || key == "Model Uuid";
		}
		std::string Title(const std::string& key)
		{
			if (key == "Mesh Uuid") return "Mesh";
			if (key == "Material Uuid") return "Material";
			if (key == "connected") return "Connected to";
			if (key == "trigger") return "Is Trigger";
			if (key == "fov") return "Field of View";
			if (key == "profile") return "Render Profile";
			if (key == "profileAsset") return "Profile Asset";
			if (key == "overrideEnvironment") return "Override Scene Lighting";
			if (key == "overridePost") return "Override Post Effects";
			if (key == "fxaa") return "FXAA";
			if (key == "samples") return "MSAA";
			if (key == "polyxYaw") return "Polyx Yaw Step";
			if (key == "texelSplatting") return "Texel Splatting (Experimental)";
			if (key == "crease") return "Crease (degrees)";
			if (key == "polyxStatic") return "Static for Texel Splatting";
			if (key == "polyxReveal") return "Polyx Reveal Role";
			if (key == "poseRate") return "Polyx Pose Rate";
			if (key == "aspectMode") return "Aspect Ratio";
			if (key == "near") return "Near Clip";
			if (key == "far") return "Far Clip";
			if (key == "viewport") return "X / Y / W / H";
			return Label(key);
		}
		bool IsCameraFinish(const std::string& key)
		{
			return key == "lift" || key == "gamma" || key == "gain" || key == "gradingLut" || key == "lutStrength" ||
				key == "localExposure" || key == "gradingVolumes" || key == "depthOfField" || key == "focusDistance" ||
				key == "motionBlur" || key == "grain" || key == "lensDistortion" || key == "chromaticAberration";
		}

		bool IsPostField(const std::string& key)
		{
			return IsCameraFinish(key) || key == "temperature" || key == "tint" || key.starts_with("fog") ||
				key == "bloom" || key == "bloomThreshold" || key == "saturation" || key == "contrast" ||
				key == "vignette" || key == "outline" || key == "crease" || key == "outlineWidth" ||
				key == "inkColor" || key == "colorLevels" || key == "palette" || key == "dither";
		}

		bool EditVolumes(Json& value, bool mixed)
		{
			std::string title = mixed ? "Mixed" : std::to_string(value.size()) + " volumes";
			if (!ImGui::BeginCombo("##Volumes", title.c_str(), ImGuiComboFlags_HeightLarge)) return false;
			bool changed = false;
			ImGui::TextWrapped("World-space spheres. Blend Distance fades the grade outside the radius.");
			for (size_t i = 0; i < value.size(); ++i)
			{
				ImGui::PushID(int(i));
				bool remove = false;
				if (ImGui::TreeNode("##Volume", "Volume %d", int(i + 1)))
				{
					auto& volume = value.at(i);
					auto center = volume.value("center", std::array<float, 3>{});
					if (ImGui::DragFloat3("Center", center.data(), .1f))
					{
						volume["center"] = center;
						changed = true;
					}
					auto edit = [&](const char* key, float initial, float low, float high)
					{
						float field = volume.value(key, initial);
						if (ImGui::DragFloat(Label(key).c_str(), &field, .01f, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp))
						{
							volume[key] = field;
							changed = true;
						}
					};
					edit("radius", 5, 0, 1e6f);
					edit("blendDistance", 2, 0, 1e6f);
					edit("weight", 1, 0, 1);
					edit("exposure", 0, -16, 16);
					edit("temperature", 0, -1, 1);
					edit("tint", 0, -1, 1);
					edit("contrast", 1, 0, 2);
					edit("saturation", 1, 0, 2);
					edit("localExposure", 0, 0, 1);
					remove = ImGui::Button("Remove volume");
					ImGui::TreePop();
				}
				ImGui::PopID();
				if (remove)
				{
					value.erase(i);
					changed = true;
					break;
				}
			}
			if (value.size() < 64 && ImGui::Button("Add volume"))
			{
				value.push_back(Json::object());
				changed = true;
			}
			ImGui::EndCombo();
			return changed;
		}

		bool EditPalette(Json& value, bool mixed)
		{
			std::string label = "None";
			if (!value.empty()) label = std::to_string(value.size()) + (value.size() == 1 ? " color" : " colors");
			if (mixed) label = "Mixed palettes";
			if (!ImGui::BeginCombo("##Palette", label.c_str(), ImGuiComboFlags_HeightLarge)) return false;
			bool changed = false;
			if (mixed) ImGui::TextWrapped("Editing replaces the full palette on each selected camera.");
			for (size_t i = 0; i < value.size(); ++i)
			{
				ImGui::PushID(int(i));
				auto color = value.at(i).get<std::array<float, 3>>();
				ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
				if (ImGui::ColorEdit3("##Color", color.data(), ImGuiColorEditFlags_Float))
				{
					value[i] = color;
					changed = true;
				}
				ImGui::SameLine();
				bool remove = ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0));
				ImGui::SetItemTooltip("Remove this color");
				ImGui::PopID();
				if (remove)
				{
					value.erase(i);
					changed = true;
					break;
				}
			}
			if (value.empty())
			{
				if (ImGui::Button("Start with black and white"))
				{
					value = Json::array({{0.f, 0.f, 0.f}, {1.f, 1.f, 1.f}});
					changed = true;
				}
			}
			else
			{
				if (value.size() < 16 && ImGui::Button("Add color"))
				{
					value.push_back(Json::array({.5f, .5f, .5f}));
					changed = true;
				}
				if (ImGui::Button("Clear palette"))
				{
					value.clear();
					changed = true;
				}
			}
			ImGui::EndCombo();
			return changed;
		}

		bool Reference(ReferencePicker& picker, const std::string& key, Json& value, bool mixed)
		{
			auto id = value.get<std::string>();
			auto type = key == "Mesh Uuid" ? RESOURCE_TYPE::MESH : RESOURCE_TYPE::MATERIAL;
			if (key == "skybox") type = RESOURCE_TYPE::SKYBOX;
			if (key == "profileAsset") type = RESOURCE_TYPE::RENDER_PROFILE;
			if (key == "targetTexture") type = RESOURCE_TYPE::RENDER_TEXTURE;
			if (key == "gradingLut") type = RESOURCE_TYPE::TEXTURE;
			bool changed = false;
			if (key == "connected")
				changed = picker.Scene("##Reference", id, {}, "object", "", mixed);
			else
				changed = picker.Asset("##Reference", id, type, mixed);
			if (changed) value = id;
			if (key == "profileAsset")
			{
				auto* profile = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_PROFILE);
				if (profile && !profile->problem.empty()) ImGui::TextWrapped("%s", profile->problem.c_str());
			}
			if (key == "targetTexture")
			{
				auto* target = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
				if (target && target->problem.empty() && !target->GetProjectFile().empty() && target->Settings().at("generator") != "")
					ImGui::TextWrapped("A generator owns this Render Texture. Choose another target for the camera.");
			}
			return changed;
		}
	} // namespace

	bool Objects::Control(const std::string& key, const Json& shape, const std::vector<Json*>& cells, float delta)
	{
		Json before = *cells.front(), value = before;
		const bool mixed = std::ranges::any_of(cells, [&](auto* v) { return *v != before; });
		bool changed = false;
		const bool script = shape.is_object();
		auto kind = script ? shape.value("kind", "") : "";
		if (value.is_boolean())
		{
			bool on = value;
			changed = Toggle("##Value", on, mixed);
			value = on;
		}
		else if (!script && (key == "Mesh Uuid" || key == "Material Uuid" || key == "connected" ||
			key == "skybox" || key == "targetTexture" || key == "postMaterial" || key == "profileAsset" || key == "gradingLut"))
			changed = Reference(panel.references, key, value, mixed);
		else if (!script && key == "constraints")
		{
			int bits = value;
			for (int i = 0; i < 6; ++i)
			{
				if (i % 3)
					ImGui::SameLine();
				else
				{
					ImGui::TextUnformatted(i ? "Rotation" : "Position");
					ImGui::SameLine();
				}
				ImGui::PushID(i);
				int flag = 1 << i;
				bool enabled = bits & flag;
				const char* axes[] = {"X", "Y", "Z"};
				const bool differs = std::ranges::any_of(cells, [&](auto* v) { return ((v->template get<int>() ^ bits) & flag) != 0; });
				if (Toggle(axes[i % 3], enabled, differs))
				{
					for (auto* v : cells)
						*v = (v->template get<int>() & ~flag) | (enabled ? flag : 0);
					changed = true;
				}
				ImGui::PopID();
			}
			return changed;
		}
		else if (!script && (key == "Normals" || key == "type" || key == "direction"))
		{
			static const char* normals[] = {"Off", "Vertex", "Face", "Both"};
			static const char* light[] = {"Directional", "Point", "Spot", "Area"};
			static const char* axis[] = {"X", "Y", "Z"};
			auto choices = light;
			int count = IM_ARRAYSIZE(light);
			if (key == "Normals")
			{
				choices = normals;
				count = IM_ARRAYSIZE(normals);
			}
			else if (key == "direction")
			{
				choices = axis;
				count = IM_ARRAYSIZE(axis);
			}
			int index = 0;
			if (key == "type")
			{
				for (int j = 0; j < count; ++j)
					if (value == choices[j]) index = j;
			}
			else
				index = value;
			if (mixed) index = -1;
			changed = ImGui::Combo("##Choice", &index, choices, count);
			if (changed) value = key == "type" ? Json(choices[index]) : Json(index);
		}
		else if (!script && key == "profile")
		{
			auto profile = value.get<RenderProfile>();
			changed = ImGui::RenderProfileCombo("##Choice", profile, true, mixed);
			if (changed) value = profile;
		}
		else if (!script && (key == "polyxSnap" || key == "pixelFit" || key == "polyxReveal" || key == "ink"))
		{
			const char* choices = "Automatic\0Self and children\0Parent group\0Root group\0Off\0";
			if (key == "ink") choices = "Camera\0Off\0Black\0White\0";
			if (key == "polyxReveal") choices = "Off\0Target\0Blocker\0";
			if (key == "pixelFit") choices = "Adaptive columns\0Locked framing\0Fill\0";
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, choices);
			if (changed) value = index;
		}
		else if (!script && (key == "projection" || key == "aspectMode" || key == "clearFlags" || key == "renderMode"))
		{
			const char* choices = "Perspective\0Orthographic\0";
			if (key == "aspectMode") choices = "Automatic\0" "16:9\0" "16:10\0" "4:3\0" "21:9\0" "1:1\0Custom\0";
			if (key == "clearFlags") choices = "Solid Color\0Skybox\0Depth Only\0Don't Clear\0";
			if (key == "renderMode") choices = "Main Only\0Always\0Render Texture\0";
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, choices);
			if (changed) value = index;
		}
		else if (!script && key == "samples")
		{
			int index = mixed ? -1 : int(std::log2(value.get<int>()));
			const char* choices[] = {"Off", "2x", "4x"};
			changed = ImGui::Combo("##Samples", &index, choices, IM_ARRAYSIZE(choices));
			if (changed) value = 1 << index;
		}
		else if (!script && key == "debugView")
		{
			const char* choices[] = {"Shaded", "Depth", "Normals", "Light clusters", "Shadow tiles", "Occlusion", "Indirect diffuse"};
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##DebugView", &index, choices, IM_ARRAYSIZE(choices));
			if (changed) value = index;
		}
		else if (!script && key == "shadowLimit")
		{
			int index = mixed ? -1 : 0;
			while (!mixed && index < 4 && value.get<int>() > (64 << index)) ++index;
			const char* choices[] = {"Per light", "128", "256", "512", "1024"};
			changed = ImGui::Combo("##ShadowLimit", &index, choices, IM_ARRAYSIZE(choices));
			if (changed) value = index ? 64 << index : 0;
		}
		else if (!script && key == "captureMode")
		{
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Capture", &index, "Baked\0Realtime\0Planar (local Y)\0");
			if (changed) value = index;
		}
		else if (!script && key == "captureSize")
		{
			int index = mixed ? -1 : int(std::log2(value.get<int>())) - 6;
			changed = ImGui::Combo("##CaptureSize", &index, "64\0" "128\0" "256\0" "512\0" "1024\0");
			if (changed) value = 64 << index;
		}
		else if (!script && key == "shadowResolution")
		{
			int index = mixed ? -1 : int(std::log2(value.get<int>())) - 7;
			const char* choices[] = {"128", "256", "512", "1024"};
			changed = ImGui::Combo("##ShadowTile", &index, choices, IM_ARRAYSIZE(choices));
			if (changed) value = 128 << index;
		}
		else if (!script && (key == "cullingMask" || key == "wallMask" || key == "revealMask" || key == "shadowMask"))
		{
			unsigned bits = value.get<int>();
			const char* preview = "Custom";
			if (mixed) preview = "-";
			else if (bits == 0) preview = "Nothing";
			else if (bits == ~0u) preview = "Everything";
			if (ImGui::BeginCombo("##Mask", preview))
			{
				if (ImGui::Selectable("Everything"))
				{
					bits = ~0u;
					changed = true;
				}
				if (ImGui::Selectable("Nothing"))
				{
					bits = 0;
					changed = true;
				}
				for (int i = 0; i < 32; ++i)
				{
					auto label = std::to_string(i);
					if (cameraLayers) label += "  " + cameraLayers->layers[i];
					if (ImGui::Selectable(label.c_str(), (bits & (1u << i)) != 0, ImGuiSelectableFlags_NoAutoClosePopups))
					{
						bits ^= 1u << i;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			value = int(bits);
		}
		else if (!script && (key == "background" || key == "viewport"))
		{
			float v[4] = {value.at(0), value.at(1), value.at(2), value.at(3)};
			if (key == "background") changed = ImGui::ColorEdit4("##Color", v);
			else changed = ImGui::DragFloat4("##Rect", v, .005f, 0, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			for (int i = 0; i < 4; ++i) value[i] = v[i];
		}
		else if (!script && key == "gradingVolumes")
		{
			if (!EditVolumes(value, mixed)) return false;
			for (auto* target : cells) *target = value;
			return true;
		}
		else if (!script && (key == "lift" || key == "gamma" || key == "gain"))
		{
			auto rgb = value.get<std::array<float, 3>>();
			float low = key == "lift" ? -1.f : (key == "gamma" ? .1f : 0.f);
			float high = key == "lift" ? 1.f : 4.f;
			if (!ImGui::DragFloat3("##RGB", rgb.data(), .005f, low, high, "%.3f", ImGuiSliderFlags_AlwaysClamp)) return false;
			for (auto* target : cells) *target = rgb;
			return true;
		}
		else if (!script && key == "palette")
		{
			if (!EditPalette(value, mixed)) return false;
			for (auto* target : cells) *target = value;
			return true;
		}
		else if (!script && (key == "color" || key == "inkColor" || key == "fogColor"))
		{
			float rgb[] = {value.at(0), value.at(1), value.at(2)};
			changed = ImGui::ColorEdit3("##Value", rgb, ImGuiColorEditFlags_Float);
			for (int i = 0; i < 3; ++i)
				value[i] = rgb[i];
		}
		else if ((!script && (value.is_array() || value.is_object())) || (kind == "vector" && shape.value("name", "") != "Color"))
		{
			std::vector<std::string> axes = {"X", "Y", "Z"};
			if (script) axes = shape.at("axes").get<std::vector<std::string>>();
			bool integer = script && shape.value("integral", false);
			double minimum = integer ? -2147483648. : -1e30;
			if (key == "size") minimum = .0001;
			return Vector(cells, axes, delta, integer, minimum);
		}
		else if (value.is_number() && (!script || (!shape.value("range", false) && shape.value("name", "") != "Int64" &&
												   shape.value("name", "") != "UInt64")))
		{
			double lo = -1e30, hi = 1e30;
			std::string unit;
			if (script)
			{
				if (shape.contains("min") && shape.at("min").is_number()) lo = shape.at("min");
				if (shape.contains("max") && shape.at("max").is_number()) hi = shape.at("max");
			}
			else
			{
				lo = 0;
				hi = 1e9;
				if (key == "depth") lo = -1e9;
				if (key == "sortingLayer" || key == "sortingOrder")
					return Number(cells, delta, -32768, 32767, 1, "", true);
				if (key == "pixelRows" || key == "pixelColumns")
					return Number(cells, delta, 1, key == "pixelRows" ? 4320 : 8192, 1, "", true);
				if (key == "refreshFrames") return Number(cells, delta, 1, 1024, 1, " frames", true);
				if (key == "planeTolerance") return Number(cells, delta, .001, 10, .001, " m", false);
				if (key == "probeResolution") return Number(cells, delta, 16, 512, 1, " px", true);
				if (key == "shadowStrength") return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "shadowBias") return Number(cells, delta, 0, .1, .00001, "", false);
				if (key == "shadowNormalBias") return Number(cells, delta, 0, 1, .001, " m", false);
				if (key == "shadowDistance") return Number(cells, delta, .1, 1e6, .1, " m", false);
				if (key == "daylight") return Number(cells, delta, 0, 8, .01, "", false);
				if (key == "focusDistance") return Number(cells, delta, .01, 1e6, .05, " m", false);
				if (key == "frameBudget") return Number(cells, delta, 1, 100, .1, " ms", false);
				if (key == "lensDistortion") return Number(cells, delta, -1, 1, .01, "", false);
				if (IsCameraFinish(key)) return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "minRenderScale" || key == "renderScale") return Number(cells, delta, .5, 1, .01, "x", false);
				if (key == "shadowRange") return Number(cells, delta, 0, 1e6, .1, " m", false);
				if (key == "ambientOcclusion" || key == "fogDensity") return Number(cells, delta, 0, 2, .005, "", false);
				if (key == "contactShadows") return Number(cells, delta, 0, 2, .01, " m", false);
				if (key == "softShadows") return Number(cells, delta, 0, 12, .1, " texels", false);
				if (key == "screenReflections") return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "occlusionRadius") return Number(cells, delta, .01, 10, .01, " m", false);
				if (key == "occlusionSamples") return Number(cells, delta, 4, 16, 1, "", true);
				if (key == "temperature" || key == "tint") return Number(cells, delta, -1, 1, .01, "", false);
				if (key == "fogHeight") return Number(cells, delta, -1e6, 1e6, .1, " m", false);
				if (key == "fogFalloff") return Number(cells, delta, 0, 10, .01, "", false);
				if (key == "probeSpacing") return Number(cells, delta, .01, 100, .01, "", false);
				if (key == "pixelZoom") return Number(cells, delta, 1, 16, .01, "x", false);
				if (key == "poseRate") return Number(cells, delta, 0, 120, 1, " Hz", true);
				if (key == "polyxYaw") return Number(cells, delta, 0, 360, 1, " deg", false);
				if (key == "bloom") return Number(cells, delta, 0, 5, .01, "", false);
				if (key == "bloomThreshold") return Number(cells, delta, 0, 100, .02, "", false);
				if (key == "saturation" || key == "contrast") return Number(cells, delta, 0, 2, .01, "", false);
				if (key == "outlineWidth") return Number(cells, delta, 1, 4, 1, " px", true);
				if (key == "colorLevels")
				{
					if (!Number(cells, delta, 0, 256, 1, "", true)) return false;
					for (auto* cell : cells)
					{
						if (*cell == 1) *cell = before == 0 ? 2 : 0;
					}
					return true;
				}
				if (key == "dither") return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "crease") return Number(cells, delta, 0, 180, 1, "", false);
				if (key == "vignette" || key == "outline" || key == "wallFade") return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "adaptationRate") return Number(cells, delta, .1, 20, .1, "", false);
				if (key == "exposure") return Number(cells, delta, -16, 16, .02, " EV", false);
				if (key == "customAspect" || key == "orthographicSize" || key == "near" || key == "far") lo = .0001;
				if (key == "fov")
				{
					lo = 1;
					hi = 179;
					unit = " deg";
				}
				if (key == "mass")
				{
					lo = .0001;
					unit = " kg";
				}
				if (key == "radius" || key == "height")
				{
					lo = .0001;
					unit = " m";
				}
				if (key == "spotAngle" || key == "innerSpotAngle")
				{
					lo = key == "spotAngle" ? 1 : 0;
					hi = 179;
					unit = " deg";
				}
				if (key == "range") lo = .001;
				if (key == "kelvin")
				{
					if (!Number(cells, delta, 0, 40000, 50, " K", false)) return false;
					for (auto* cell : cells)
					{
						if (*cell > 0 && *cell < 1000) *cell = before == 0 ? 1000 : 0;
					}
					return true;
				}
				if (key == "linearDamping" || key == "angularDamping") hi = 1000;
				if (key == "bounciness") hi = 1;
				if (key == "friction") hi = 100;
				if (key == "slopeLimit") hi = 89;
				if (key == "minLimit" || key == "motorSpeed") lo = -1e9;
			}
			bool integral = script && shape.value("integral", false);
			if (integral)
			{
				lo = (std::max)(lo, -2147483648.);
				hi = (std::min)(hi, 4294967295.);
			}
			return Number(cells, delta, lo, hi, integral ? 1 : .02, unit, integral);
		}
		else if (script)
		{
			if (snapshot.is_null() && (kind == "object" || kind == "component" || kind == "script" || kind == "collection"))
				snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
			try
			{
				changed = ScriptUI::Property(shape, value, snapshot, panel.references);
			}
			catch (...)
			{
				ImGui::PopItemFlag();
				throw;
			}
			ImGui::PopItemFlag();
		}
		else
			ImGui::TextUnformatted(value.dump().c_str());

		if (!changed) return false;
		for (auto* target : cells)
			if (before.is_structured())
				Merge(*target, before, value);
			else
				*target = value;
		return true;
	}

	void Objects::WriteScript(Section& part, size_t i, const std::string& key, const Json& value, bool reset)
	{
		auto id = part.Id(i);
		if (playing)
		{
			auto& shape = Types().at(part.kind).at("fields").at(key);
			if (snapshot.is_null()) snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			Authoring::Project::CheckField(shape, value, snapshot, Types());
			Scripts::Invoke({{"op", "editInspector"}, {"id", id}, {"field", key}, {"type", shape.at("type")}, {"value", value}});
			Physics::Invalidate();
		}
		else
		{
			if (reset && !part.data[i].at("fields").contains(key)) return;
			auto result = reset ? project.ResetField(scene, id, key) : project.SetField(scene, id, key, value);
			if (!result.ok) throw std::runtime_error(result.Message());
		}
	}

	void Objects::Fields(Section& part, bool all)
	{
		const bool script = part.type == SCRIPT;
		auto& first = part.data[0];
		if (script && (!Types().contains(part.kind) || Types().at(part.kind).at("assetId") != first.at("assetId")))
		{
			ImGui::TextWrapped("Missing script %s. Reassign or compile it to edit its fields.", part.kind.c_str());
			return;
		}
		if (part.type == REFLECTION_PROBE)
		{
			if (nodes.size() == 1 && !playing)
				EditorProperties::Instance()->reflectionCapture.Draw(*nodes.front()->GetComponent<ComponentReflectionProbe>(REFLECTION_PROBE));
			else ImGui::TextDisabled("Select a single probe in Edit mode.");
			return;
		}
		if (part.type == ANIMATOR || part.type == DIRECTOR || part.type == PARTICLE_EMITTER)
		{
			if (nodes.size() == 1) nodes.front()->GetComponent(part.type)->UpdateGUI();
			else ImGui::TextDisabled("Select one object to edit its animation");
			return;
		}
		if (part.type == TESTING)
		{
			if (nodes.size() == 1 && !playing) nodes.front()->GetComponent(TESTING)->UpdateGUI();
			return;
		}
		if (script && playing && !live.contains(part.Id(0)))
		{
			ImGui::TextDisabled("No live instance");
			return;
		}
		auto* camera = part.type == CAMERA && nodes.size() == 1 ? nodes.front()->GetComponent<ComponentCamera>(CAMERA) : nullptr;
		if (camera && (all || Match("Main Camera", panel.filter)))
		{
			bool main = camera->isMainCamera;
			ImGui::BeginDisabled(main || !camera->Eligible());
			if (ImGui::Checkbox("Main Camera", &main)) camera->MakeMain();
			ImGui::EndDisabled();
			if (ImGui::Button("Apply isometric Polyx preset")) camera->ApplyIsometricPreset();
			ImGui::SetItemTooltip("Set orthographic projection and isometric rotation at the current position. Use a smooth 270-row pixel grid.");
			CameraDiagnostics(*camera);
		}
		const bool polyx = camera && camera->camera.Profile() == RenderProfile::Polyx;
		const bool hasStyle = camera && camera->camera.Style();
		bool expanded = true;
		auto container = part.Container();
		auto fields = [&](Json& data) -> Json& { return container.empty() ? data : data.at(container); };
		auto initial = part.Defaults();
		const auto& schema = script ? Types().at(part.kind).at("fields") : fields(first);
		for (auto& [key, record] : schema.items())
		{
			if (part.type == MESH_RENDERER && (key == "Skin" || key == "lods" || key == "MaterialOverrides" || key == "Lightmap")) continue;
			if (script ? record.at("hidden").get<bool>() : HiddenKey(key)) continue;
			if (part.type == LIGHT)
			{
				if ((key == "width" || key == "height") && schema.at("type") != "Area") continue;
				if ((key == "spotAngle" || key == "innerSpotAngle") && schema.at("type") != "Spot") continue;
				if (key == "range" && schema.at("type") == "Directional") continue;
			}
			if (part.type == CAMERA)
			{
				if (all)
				{
					const char* section = nullptr;
					if (key == "projection") section = "Projection";
					if (key == "clearFlags") section = "Environment";
					if (key == "renderMode") section = "Rendering";
					if (key == "profile") section = "Shading and effects";
					if (key == "pixelRows")
					{
						if (polyx || !camera)
							section = polyx && schema.at("projection") == 0 ? "Perspective Polyx" : "Pixel grid";
					}
					if (key == "viewport") section = "Viewport Rect";
					if (section) expanded = ImGui::CollapsingHeader(section, ImGuiTreeNodeFlags_DefaultOpen);
					if (!expanded) continue;
				}
				if (key == "captureSize" && schema.value("captureMode", 0) == 0) continue;
				if (key == "refreshFrames" && schema.value("captureMode", 0) != 1) continue;
				if (key == "planeTolerance" && schema.value("captureMode", 0) != 2) continue;
				if (key == "fov" && schema.at("projection") != 0) continue;
				if (key == "orthographicSize" && schema.at("projection") == 0) continue;
				if (key == "customAspect" && schema.at("aspectMode") != 6) continue;
				if (key == "pixelColumns" && schema.at("pixelFit") != 1) continue;
				if (key == "bloomThreshold" && schema.at("bloom") == 0) continue;
				if (key == "focusDistance" && schema.value("depthOfField", 0.f) == 0) continue;
				if (key == "lutStrength" && schema.value("gradingLut", "") == "") continue;
				if ((key == "minRenderScale" || key == "frameBudget") && !schema.value("dynamicResolution", false)) continue;
				if (camera && all)
				{
					const auto* root = SceneProperties::Instance()->root;
					const bool linked = root && !root->lighting.empty();
					if (key == "overrideEnvironment" && !linked) continue;
					if (linked && !schema.value("overrideEnvironment", false) &&
						(key == "skybox" || key == "daylight" || key.starts_with("fog"))) continue;
					if (key == "daylight" && (polyx || schema.value("skybox", "") != "")) continue;
					if (polyx && IsCameraFinish(key)) continue;
					if (polyx && (key == "overrideQuality" || key == "debugView" || key.starts_with("fog"))) continue;
					if (polyx || !schema.value("overrideQuality", false))
					{
						if (key == "dynamicResolution" || key == "frameBudget" || key == "minRenderScale" || key == "temporalUpscaling") continue;
						if (key == "renderScale" || key == "shadowLimit" || key == "shadowRange" ||
							key == "gtao" || key == "cacheShadows" || key == "contactShadows" ||
							key == "softShadows" || key == "screenReflections" ||
							key == "ambientOcclusion" || key == "occlusionRadius" || key == "occlusionSamples") continue;
					}
					if (!schema.value("overridePost", false))
					{
						if (hasStyle && IsPostField(key)) continue;
						if (!hasStyle && key == "overridePost") continue;
					}
					bool perspective = polyx && schema.at("projection") == 0;
					bool orthographic = polyx && !perspective;
					bool splatting = polyx && schema.at("texelSplatting").get<bool>();
					bool grid = orthographic || (perspective && !splatting);
					if (!polyx && (key == "texelSplatting" || key == "pixelSnapping")) continue;
					if (!splatting && key.starts_with("probe")) continue;
					if (!grid && key.starts_with("pixel") && key != "pixelSnapping") continue;
					bool snapCamera = orthographic && schema.at("pixelSnapping").get<bool>();
					if (!snapCamera && (key == "smoothPan" || key == "snapDuringTurns")) continue;
					if (!polyx && (key == "wallFade" || key == "wallMask" || key == "revealMask")) continue;
					if (!polyx && key == "poseRate") continue;
					if (schema.value("outline", 0.f) <= 0 && (key == "crease" || key == "outlineWidth" || key == "inkColor")) continue;
				}
				if (key.starts_with("shadow") && key != "shadows" && !schema.value("shadows", false)) continue;
				if (key == "background" && schema.at("clearFlags") > 1) continue;
				if (key == "targetTexture" && schema.at("renderMode") != 2) continue;
				if (key == "adaptationRate" && !schema.value("autoExposure", false)) continue;
				if (part.type == CAMERA && (key == "aperture" || key == "shutterSeconds" || key == "iso") &&
					!schema.value("physicalCamera", false)) continue;
			}
			auto label = script ? Label(key) : Title(key);
			if (part.type == CAMERA && key == "aperture") label = "Aperture (f-number)";
			if (part.type == CAMERA && key == "iso") label = "ISO";
			if (part.type == LIGHT && key == "intensity" && schema.value("physicalUnits", false))
				label = schema.at("type") == "Directional" ? "Illuminance (lux)" : "Flux (lm)";
			if (part.type == LIGHT && key == "kelvin") label = "Temperature (0 off)";
			auto header = script ? record.value("header", "") : "";
			if (!all && !Match(label, panel.filter) && !Match(header, panel.filter) && !Match(key, panel.filter)) continue;
			if (!header.empty()) ImGui::SeparatorText(header.c_str());
			auto defaultValue = script ? record.at("default") : fields(initial).at(key);
			std::vector<Json> values;
			for (auto& data : part.data)
			{
				auto& props = fields(data);
				if (!script)
					values.push_back(props.at(key));
				else if (props.contains(key) && props.at(key).at("type") == record.at("type"))
					values.push_back(props.at(key).at("value"));
				else
					values.push_back(defaultValue);
			}
			std::vector<Json*> cells;
			for (auto& value : values)
				cells.push_back(&value);
			std::vector<std::string> path{nodes.front()->uuid, "Components", std::to_string(part.type)};
			if (part.Entry())
			{
				path.push_back("Entries");
				path.push_back(part.Id(0));
			}
			if (!container.empty()) path.push_back(container);
			path.push_back(key);
			bool overridden = PrefabEditor::Property(sources, path, false);
			ImGui::PushID(key.c_str());
			{
				Row row(label, column, overridden,
						values.front().is_number() ||
							(script ? record.value("kind", "") == "vector" : values.front().is_structured()));
				bool changed = false, reset = false;
				try
				{
					changed = Control(script ? "" : key, script ? record : Json{}, cells, row.drag);
					if (!script && key == "profile")
					{
						if (part.type == MESH_RENDERER)
							ImGui::SetItemTooltip("Override the value read by shaders that use GetSurfaceStyle(). The camera controls the grid and splatting.");
						else
							ImGui::SetItemTooltip("Polyx controls snapping and texel splatting. Choose Cel, Flat, PBR or custom shaders on materials in either mode.");
					}
					if (!script && key == "profileAsset") ImGui::SetItemTooltip("Use this asset for the inherited profile and post effects. A specific Render Profile overrides its Standard 3D or Polyx setting.");
					if (!script && key == "overridePost") ImGui::SetItemTooltip("Use the camera's grading, ink and palette instead of the asset's settings and effect stack. The camera Post Material still runs.");
					if (!script && key == "gradingLut") ImGui::SetItemTooltip("Horizontal N squared by N linear RGB strip, N = 2 to 128. Red varies fastest, blue selects the tile.");
					if (!script && key == "temporalUpscaling") ImGui::SetItemTooltip("Reconstruct at output resolution with motion history. Replaces MSAA and FXAA on independent Standard views.");
					if (!script && key == "dynamicResolution") ImGui::SetItemTooltip("Use GPU timing to reduce raster size when above the frame budget. Render Scale is the ceiling.");
					if (!script && key == "autoExposure") ImGui::SetItemTooltip("Adjust exposure to scene brightness. Exposure adds compensation in stops.");
					if (!script && key == "physicalCamera") ImGui::SetItemTooltip("Standard 3D uses aperture, shutter time and ISO for manual exposure. Auto Exposure takes priority.");
					if (!script && key == "samples") ImGui::SetItemTooltip("Multisample anti-aliasing for Standard 3D. Selecting 2x or 4x turns off FXAA.");
					if (!script && key == "fxaa") ImGui::SetItemTooltip("Smooth pixel edges after rendering. Enabling FXAA turns off MSAA.");
					if (!script && key == "pixelSnapping") ImGui::SetItemTooltip("Snap object motion and the orthographic camera to the pixel grid in this view. Turning this off keeps texel splatting and the grid resolution unchanged.");
					if (!script && key == "smoothPan") ImGui::SetItemTooltip("Keep the scene snapped to the grid and pan one display pixel at a time. At 2x or larger, turn this off for whole grid steps.");
					if (!script && key == "texelSplatting") ImGui::SetItemTooltip("On by default. Orthographic views keep their pixel grid and Smooth Pan. Perspective views use full resolution. Adds a camera color and depth pass.");
					if (!script && key == "ink") ImGui::SetItemTooltip("Set Outline on the camera. Choose Camera to inherit its ink, Off to skip this mesh, or a color override.");
					if (!script && key == "outlineWidth") ImGui::SetItemTooltip("Line width on the camera grid before enlargement.");
					if (!script && key == "inkColor") ImGui::SetItemTooltip("Used by meshes set to Camera ink. An enabled palette also maps this color.");
					if (!script && key == "colorLevels") ImGui::SetItemTooltip("Zero keeps full color. Choose 2 to 256 levels per channel, or 16 for the original Polyx reduction.");
					if (!script && key == "palette") ImGui::SetItemTooltip("Optionally map to up to 16 sRGB colors. Overrides Color Levels.");
					if (!script && key == "dither") ImGui::SetItemTooltip("Ordered dithering for Color Levels or Palette. Zero keeps the closest color.");
					if (!script && key == "crease") ImGui::SetItemTooltip("Draw edges where adjacent normals differ by at least this angle. Zero disables crease lines.");
					if (!script && key == "polyxReveal") ImGui::SetItemTooltip("Target protects this mesh on Polyx cameras. Blocker enables an ordered fade on generated surface shaders.");
					if (!script && key == "wallFade") ImGui::SetItemTooltip("Reveal up to eight target meshes through flagged blockers. Set both roles on Mesh Renderers.");
					if (!script && key == "polyxStatic") ImGui::SetItemTooltip("Disable on moving props. Skinned, animated and physics objects use the original geometry.");
					if (!script && key == "poseRate") ImGui::SetItemTooltip("Zero uses the current pose. A positive rate holds bones and attachments in this view only.");
					if (!script && key == "polyxSnap") ImGui::SetItemTooltip("Automatic snaps motion on every Polyx camera and keeps a character and its accessories together. Select a group to share one pivot.");
					if (!script && key == "polyxYaw") ImGui::SetItemTooltip("Degrees between facing directions for the snapped group. Zero keeps smooth rotation.");
					if (script)
					{
						auto tip = record.value("tooltip", "");
						if (!tip.empty()) ImGui::SetItemTooltip("%s", tip.c_str());
					}
				}
				catch (const std::exception& e)
				{
					ImGui::TextWrapped("%s", e.what());
				}
				auto& clip = panel.property;
				std::string tag = script ? record.value("type", "") : std::to_string(part.type) + "/" + key;
				if (row.context || (ImGui::IsItemHovered() && ImGui::IsMouseReleased(1))) ImGui::OpenPopup("Property");
				if (ImGui::BeginPopup("Property"))
				{
					if (ImGui::MenuItem("Reset"))
					{
						reset = true;
						changed = true;
						std::ranges::fill(values, defaultValue);
					}
					if (ImGui::MenuItem("Copy Value")) clip = Clip(part, *nodes[0], values.front(), tag);
					if (ImGui::MenuItem("Paste Value", nullptr, false, clip.property == tag))
					{
						try
						{
							const bool remap = script && Authoring::Project::IsReferenceField(record);
							for (size_t i = 0; i < values.size(); ++i)
							{
								values[i] = clip.value;
								if (remap)
									clip.Remap(values[i], *nodes[i], part.Id(i));
							}
							changed = true;
						}
						catch (const std::exception& e)
						{
							Error(e.what());
							changed = false;
						}
					}
					PrefabEditor::Property(sources, path, true);
					ImGui::EndPopup();
				}
				if (changed)
				{
					for (size_t i = 0; i < values.size(); ++i)
						try
						{
							if (script)
								WriteScript(part, i, key, values[i], reset);
							else
							{
								auto next = part.data[i];
								fields(next)[key] = values[i];
								if (part.type == CAMERA && key == "fxaa" && values[i] == true) fields(next)["samples"] = 1;
								if (part.type == CAMERA && key == "samples" && values[i] > 1) fields(next)["fxaa"] = false;
								Assign(part, i, next);
								fields(part.data[i])[key] = values[i];
								if (part.type == CAMERA && key == "fxaa") fields(part.data[i])["samples"] = fields(next)["samples"];
								if (part.type == CAMERA && key == "samples") fields(part.data[i])["fxaa"] = fields(next)["fxaa"];
							}
						}
						catch (const std::exception& e)
						{
							Error(e.what());
							break;
						}
				}
			}
			ImGui::PopID();
		}
		if (camera && all && ImGui::CollapsingHeader("Statistics"))
		{
			const auto& view = camera->camera;
			const auto& stats = view.stats;
			ImGui::TextDisabled("%s", stats.rendered ? "Rendering" : "Idle");
			if (stats.height)
			{
				ImGui::Text("Output %d x %d   Aspect %.3f", stats.width, stats.height, float(stats.width) / stats.height);
				if (view.frustum.type == PerspectiveFrustum)
					ImGui::Text("FOV %.2f H / %.2f V", math::RadToDeg(view.frustum.horizontalFov), view.options.fov);
				ImGui::Text("Meshes %d visible / %d culled", stats.visible, stats.culled);
				ImGui::Text("%zu draw calls / %zu triangles", stats.calls, stats.triangles);
				ImGui::Text("Raster %d x %d   Samples %d%s", stats.rasterWidth, stats.rasterHeight,
					stats.effectiveSamples, stats.effectiveFxaa ? " + FXAA" : "");
				ImGui::Text("Ambient occlusion %s", stats.occlusionActive ? "active" : "off");
				ImGui::Text("Exposure %s", stats.autoExposureActive ? "automatic" : "manual");
				if (view.Quality().dynamicResolution) ImGui::Text("Dynamic resolution %s", stats.dynamicActive ? "active" : "unavailable");
				if (view.Quality().temporalUpscaling) ImGui::Text("Temporal reconstruction %s", stats.temporalActive ? "active" : "unavailable");
				const auto& post = view.EffectivePost();
				if (post.motionBlur > 0) ImGui::Text("Motion vectors %s", stats.motionActive ? "active" : "unavailable");
				if (post.depthOfField > 0) ImGui::Text("Depth of field %s", stats.depthOfFieldActive ? "active" : "unavailable");
				if (post.lutStrength > 0 && !post.gradingLut.empty()) ImGui::Text("Grading LUT %s", stats.lutActive ? "active" : "missing or invalid");
			}
		}
		if (script && !playing)
			for (auto& [key, saved] : first.at("fields").items())
				if (!schema.contains(key) || saved.at("type") != schema.at(key).at("type"))
				{
					ImGui::TextWrapped("Saved field '%s' is missing or has changed type.", key.c_str());
					if (ImGui::SmallButton(("Reset override##" + key).c_str()))
						ScriptUI::Report(project.ResetField(scene, part.Id(0), key));
				}
		if (nodes.size() == 1 && part.type == MESH_RENDERER && all)
		{
			auto* component = nodes[0]->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			auto* resource = component->Resource();
			if (resource && component->skinIndex < 0 && ImGui::CollapsingHeader("Level of detail"))
			{
				ImGui::TextWrapped("Choose alternatives below each projected height. Polyx uses logical pixels.");
				auto levels = component->Lods();
				bool changed = false;
				for (size_t i = 0; i < levels.size(); ++i)
				{
					ImGui::PushID(int(i));
					auto& level = levels[i];
					ImGui::Text("LOD %zu", i + 1);
					ImGui::SameLine();
					bool remove = ImGui::SmallButton("Remove");
					{
						Row row("Below (px)", column);
						float pixels = level.at("pixels");
						float low = i + 1 < levels.size() ? levels[i + 1].at("pixels").get<float>() + .01f : .01f;
						float high = i ? levels[i - 1].at("pixels").get<float>() - .01f : 65536.f;
						if (ImGui::DragFloat("##Height", &pixels, .5f, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp))
						{
							level["pixels"] = pixels;
							changed = true;
						}
					}
					{
						Row row("Mesh", column);
						changed |= Reference(panel.references, "Mesh Uuid", level.at("mesh"), false);
					}
					ImGui::PopID();
					if (remove || level.at("mesh") == "")
					{
						levels.erase(i);
						changed = true;
						break;
					}
				}
				Json mesh = "";
				{
					Row row("Add LOD", column);
					if (Reference(panel.references, "Mesh Uuid", mesh, false) && mesh != "")
					{
						float height = levels.empty() ? 128.f : levels.back().at("pixels").get<float>() * .5f;
						levels.push_back({{"mesh", mesh}, {"pixels", height}});
						changed = true;
					}
				}
				if (changed)
				{
					try
					{
						component->SetLods(levels);
					}
					catch (const std::exception& e)
					{
						Error(e.what());
					}
				}
			}
			if (resource && resource->meshRenderer)
			{
				const auto& mesh = resource->meshRenderer->mesh;
				ImGui::TextDisabled("%zu vertices   %zu indices   %u faces", mesh.vertices.size(), mesh.indices.size(),
									unsigned(mesh.numFaces));
			}
		}
	}
} // namespace Inspector

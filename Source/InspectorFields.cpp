#include "InspectorComponents.h"
#include "Tools/NlohmannUtilities.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "ComponentReflectionProbe.h"
#include "WindowCodeEditor.h"
#include "ComponentAnimator.h"
#include "ComponentScript.h"
#include "ComponentCamera.h"
#include "CameraAsset.h"
#include "ModuleCamera3D.h"
#include "Pipelines/Polyx/TexelSplatting.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ResourceMesh.h"
#include "GameObject.h"
#include "Physics.h"
#include "GameConfig.h"
#include "PlayerAPI.h"
#include "PostProfile.h"
#include "NumberField.h"
#include <algorithm>
#include <stdexcept>

namespace Inspector
{
	namespace
	{
		void CameraDiagnostics(const ComponentCamera& component)
		{
			CameraProperties* cameras = CameraProperties::Instance();
			const Camera& view = cameras->OwnsGameView(component) ? cameras->gameView : component.camera;
			if (view.stats.rendered && view.Quality().temporalUpscaling && !view.stats.temporalActive)
				ImGui::TextWrapped("Temporal reconstruction requires an independent view with readable depth and HDR.");
			const bool automatic = view.options.postProcessing && view.effects && view.effects->settings.autoExposure;
			if (automatic && view.stats.rendered && !view.stats.autoExposureActive)
				ImGui::TextWrapped("Using manual exposure. Auto exposure needs HDR, compute support and a compatible stack.");
			const int requested = view.Quality().antiAliasing;
			if (requested > 1 && !view.stats.temporalActive && view.stats.rendered && view.stats.effectiveSamples != requested)
			{
				ImGui::TextWrapped("MSAA requests %dx. This device or camera stack uses %dx.", requested, view.stats.effectiveSamples);
			}
			if (view.standardStack)
			{
				ImGui::TextWrapped("This stack requires native resolution to preserve depth or multiply blending.");
			}
			if (view.Pipeline() != GraphicsPipeline::Polyx)
				return;
			if (TexelSplatting::Enabled(view))
			{
				ImGui::TextWrapped(
					"Experimental splatting uses each static opaque mesh's shader in the camera view. Depth checks reject hidden samples and ordinary geometry fills gaps.");
				using Status = TexelSplatting::Status;
				TexelSplatting::Status state = TexelSplatting::State(view);
				if (state == Status::NoDepth)
					ImGui::TextWrapped("Using ordinary geometry. Enable depth on the Render Texture.");
				if (state == Status::Unsupported)
					ImGui::TextWrapped("Using ordinary geometry. The device or shader cannot sample probe and camera depth.");
				if (state == Status::NoStaticMeshes)
					ImGui::TextWrapped("No eligible static opaque meshes in this culling mask.");
				if (state == Status::Captured || state == Status::Reused)
				{
					float3 center = TexelSplatting::Origin(view);
					ImGui::Text(
						"Probe %s at (%.2f, %.2f, %.2f)", state == Status::Captured ? "captured" : "reused", center.x, center.y, center.z);
				}
			}
			if (view.options.polyx.pixelSnapping && view.frustum.type == PerspectiveFrustum)
				ImGui::TextWrapped(
					"Perspective Polyx snaps motion at each pivot's depth. Select Orthographic for a uniform world grid and Smooth Pan.");
			if (!view.stats.height)
				return;
			// Statistics already contain the fitted output dimensions.
			Camera fitted;
			fitted.CopyView(view);
			fitted.options.rect = float4(0, 0, 1, 1);
			fitted.options.aspect = 0;
			CameraMapping mapping = fitted.Mapping(view.stats.width, view.stats.height);
			if (!mapping.pixelated)
				return;
			float scale = float(mapping.content.height) / (mapping.crop.w * mapping.height);
			ImGui::Text("Grid %d x %d   Raster %d x %d   %.2fx", mapping.columns, mapping.rows, mapping.width, mapping.height, scale);
			if (mapping.reduced)
				ImGui::TextWrapped("The output is smaller than the grid. Reduce pixel rows to retain detail.");
			else if (PlayerAPI::GetSettings().graphics.Active().polyx.pixelFit == PolyxQuality::Fit::Fill &&
				fabsf(scale - roundf(scale)) > .0001f)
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
			if (key == "Mesh Uuid")
				return "Mesh";
			if (key == "Material Uuid")
				return "Material";
			if (key == "connected")
				return "Connected to";
			if (key == "trigger")
				return "Is Trigger";
			if (key == "fov")
				return "Field of View";
			if (key == "postProcessing")
				return "Post-Processing";
			if (key == "overrideEnvironment")
				return "Override Scene Lighting";
			if (key == "polyxSnap")
				return "Snap Pivot";
			if (key == "polyxYaw")
				return "Yaw Step";
			if (key == "texelSplatting")
				return "Texel Splatting (Experimental)";
			if (key == "polyxStatic")
				return "Static for Texel Splatting";
			if (key == "polyxReveal")
				return "Reveal Role";
			if (key == "poseRate")
				return "Pose Rate";
			if (key == "aspectMode")
				return "Aspect Ratio";
			if (key == "near")
				return "Near Clip";
			if (key == "far")
				return "Far Clip";
			if (key == "viewport")
				return "X / Y / W / H";
			return Label(key);
		}
		FieldOptions JointOptions(const std::vector<GameObject*>& nodes)
		{
			FieldOptions options;
			options.empty = "World";
			std::vector<std::string> owners;
			for (const GameObject* node : nodes)
				owners.push_back(node->uuid);
			options.items = [owners]
			{
				return JointTargets(owners);
			};
			return options;
		}

		bool Reference(const std::string& key, Json& value, bool mixed, const FieldOptions& options = {})
		{
			std::string id = value.get<std::string>();
			RESOURCE_TYPE type = key == "Mesh Uuid" ? RESOURCE_TYPE::MESH : RESOURCE_TYPE::MATERIAL;
			if (key == "skybox")
				type = RESOURCE_TYPE::SKYBOX;
			if (key == "targetTexture")
				type = RESOURCE_TYPE::RENDER_TEXTURE;
			bool changed = false;
			if (key == "connected")
				changed = SceneField("##Reference", id, {}, "object", "", mixed, options);
			else
				changed = AssetField("##Reference", id, type, mixed, options);
			if (changed)
				value = id;
			if (key == "targetTexture")
			{
				CameraAsset* target = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
				if (target && target->problem.empty() && !target->GetProjectFile().empty() && target->Settings().at("generator") != "")
					ImGui::TextWrapped("A generator owns this Render Texture. Choose another target for the camera.");
			}
			return changed;
		}
	} // namespace

	FieldScope GraphicsField(CO_TYPE type, const std::string& key)
	{
		if (type != CAMERA && type != MESH_RENDERER)
			return FieldScope::Shared;
		const bool polyx = ProjectGraphicsPipeline() == GraphicsPipeline::Polyx;
		if (type == MESH_RENDERER)
		{
			if (!key.starts_with("polyx"))
				return FieldScope::Shared;
			return polyx ? FieldScope::Pipeline : FieldScope::Hidden;
		}
		if (PolyxViewSettings::IsField(key))
		{
			return polyx ? FieldScope::Pipeline : FieldScope::Hidden;
		}
		if (key == "daylight" || key == "debugView" || key == "physicalCamera" || key == "aperture" || key == "shutterSeconds" || key == "iso")
		{
			return polyx ? FieldScope::Hidden : FieldScope::Pipeline;
		}
		return FieldScope::Shared;
	}

	std::string FieldGroup(CO_TYPE type, const std::string& key)
	{
		if (GraphicsField(type, key) == FieldScope::Pipeline)
			return GraphicsPipelineName(ProjectGraphicsPipeline());
		if (type == LIGHT)
		{
			if (key.starts_with("shadow"))
				return "Shadows";
			if (key == "range" || key == "width" || key == "height" || key.ends_with("Angle"))
				return "Shape";
			return "Light";
		}
		if (type == CAMERA)
		{
			if (key == "projection" || key == "fov" || key == "orthographicSize" || key == "near" || key == "far" || key == "aspectMode" ||
				key == "customAspect")
				return "Projection";
			if (key == "clearFlags" || key == "background" || key == "skybox")
				return "Environment";
			if (key == "renderMode" || key == "depth" || key == "cullingMask" || key == "frustumCulling" || key == "targetTexture" ||
				key == "postProcessing")
				return "Rendering";
			if (key == "viewport")
				return "Viewport Rect";
			return "Shading and effects";
		}
		if (type == MESH_RENDERER)
		{
			if (key == "Mesh Uuid" || key == "Material Uuid")
				return "Geometry";
			if (key == "castShadows" || key == "receiveShadows")
				return "Shadows";
			if (key.starts_with("Normals"))
				return "Debug";
			return "Rendering";
		}
		if (type == PARTICLE_EMITTER)
		{
			if (key == "material" || key == "renderMode" || key.starts_with("sorting") || key == "softDistance")
				return "Rendering";
			if (key == "gravity" || key == "velocity")
				return "Motion";
			if (key == "color")
				return "Appearance";
			return "Emission";
		}
		return {};
	}

	bool MatchesField(CO_TYPE type, const std::string& key, const std::string& filter)
	{
		if (GraphicsField(type, key) == FieldScope::Hidden)
			return false;
		return Match(Title(key) + " " + key + " " + FieldGroup(type, key), filter);
	}

	bool Objects::Control(const std::string& key, const Json& shape, const std::vector<Json*>& cells, float delta)
	{
		if (shape.is_object() && shape.value("kind", "") == "collection")
		{
			if (snapshot.is_null() && Authoring::Project::IsReferenceField(shape))
				snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			return Collection(shape.at("element"), cells);
		}
		Json before = *cells.front(), value = before;
		const bool mixed = std::ranges::any_of(cells, [&](nlohmann::ordered_json* v)
		{
			return *v != before;
		});
		bool changed = false;
		const bool script = shape.is_object();
		std::string kind = script ? shape.value("kind", "") : "";
		if (value.is_boolean())
		{
			bool on = value;
			changed = Toggle("##Value", on, mixed);
			value = on;
		}
		else if (!script &&
			(key == "Mesh Uuid" || key == "Material Uuid" || key == "material" || key == "connected" || key == "skybox" ||
				key == "targetTexture"))
		{
			changed = Reference(key, value, mixed, key == "connected" ? JointOptions(nodes) : FieldOptions{});
		}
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
				const bool differs = std::ranges::any_of(cells, [&](nlohmann::ordered_json* v)
				{
					return ((v->template get<int>() ^ bits) & flag) != 0;
				});
				if (Toggle(axes[i % 3], enabled, differs))
				{
					for (nlohmann::ordered_json* v : cells)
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
			const char** choices = light;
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
					if (value == choices[j])
						index = j;
			}
			else
				index = value;
			if (mixed)
				index = -1;
			changed = ImGui::Combo("##Choice", &index, choices, count);
			if (changed)
				value = key == "type" ? Json(choices[index]) : Json(index);
		}
		else if (!script && (key == "polyxSnap" || key == "polyxReveal" || key == "ink"))
		{
			const char* choices = "Automatic\0Self and children\0Parent group\0Root group\0Off\0";
			if (key == "ink")
				choices = "Camera\0Off\0Black\0White\0";
			if (key == "polyxReveal")
				choices = "Off\0Target\0Blocker\0";
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, choices);
			if (changed)
				value = index;
		}
		else if (!script && key == "particleMode")
		{
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, "Solid\0Alpha billboard\0Additive billboard\0");
			if (changed)
				value = index;
		}
		else if (!script && (key == "projection" || key == "aspectMode" || key == "clearFlags" || key == "renderMode"))
		{
			const char* choices = "Perspective\0Orthographic\0";
			if (key == "aspectMode")
				choices = "Automatic\0"
						  "16:9\0"
						  "16:10\0"
						  "4:3\0"
						  "21:9\0"
						  "1:1\0Custom\0";
			if (key == "clearFlags")
				choices = "Solid Color\0Skybox\0Depth Only\0Don't Clear\0";
			if (key == "renderMode")
				choices = "Main Only\0Always\0Render Texture\0";
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, choices);
			if (changed)
				value = index;
		}
		else if (!script && key == "debugView")
		{
			const char* choices[] = {"Shaded", "Depth", "Normals", "Light clusters", "Shadow tiles", "Occlusion", "Indirect diffuse"};
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##DebugView", &index, choices, IM_ARRAYSIZE(choices));
			if (changed)
				value = index;
		}
		else if (!script && key == "captureMode")
		{
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Capture", &index, "Baked\0Realtime\0Planar (local Y)\0");
			if (changed)
				value = index;
		}
		else if (!script && key == "captureSize")
		{
			int index = mixed ? -1 : int(std::log2(value.get<int>())) - 6;
			changed = ImGui::Combo("##CaptureSize", &index,
				"64\0"
				"128\0"
				"256\0"
				"512\0"
				"1024\0");
			if (changed)
				value = 64 << index;
		}
		else if (!script && key == "shadowResolution")
		{
			int index = mixed ? -1 : int(std::log2(value.get<int>())) - 7;
			const char* choices[] = {"128", "256", "512", "1024"};
			changed = ImGui::Combo("##ShadowTile", &index, choices, IM_ARRAYSIZE(choices));
			if (changed)
				value = 128 << index;
		}
		else if (!script && (key == "cullingMask" || key == "wallMask" || key == "revealMask" || key == "shadowMask"))
		{
			changed = LayerMask(value, cameraLayers, mixed);
		}
		else if (!script && key == "viewport")
		{
			return Vector(cells, {"X", "Y", "W", "H"}, delta, false, 0, 1, .005);
		}
		else if (!script && (key == "background" || (key == "color" && value.size() == 4)))
		{
			float v[4] = {value.at(0), value.at(1), value.at(2), value.at(3)};
			changed = ImGui::ColorEdit4("##Color", v);
			for (int i = 0; i < 4; ++i)
				value[i] = v[i];
		}
		else if (!script && key == "color")
		{
			float rgb[] = {value.at(0), value.at(1), value.at(2)};
			changed = ImGui::ColorEdit3("##Value", rgb, ImGuiColorEditFlags_Float);
			for (int i = 0; i < 3; ++i)
				value[i] = rgb[i];
		}
		else if ((!script && (value.is_array() || value.is_object())) || (kind == "vector" && shape.value("name", "") != "Color"))
		{
			std::vector<std::string> axes = {"X", "Y", "Z"};
			if (script)
				axes = shape.at("axes").get<std::vector<std::string>>();
			bool integer = script && shape.value("integral", false);
			double minimum = integer ? -2147483648. : -1e30;
			if (key == "size")
				minimum = .0001;
			return Vector(cells, axes, delta, integer, minimum);
		}
		else if (value.is_number() && (!script || (shape.value("name", "") != "Int64" && shape.value("name", "") != "UInt64")))
		{
			double lo = -1e30, hi = 1e30;
			std::string unit;
			if (script)
			{
				if (shape.contains("min") && shape.at("min").is_number())
					lo = shape.at("min");
				if (shape.contains("max") && shape.at("max").is_number())
					hi = shape.at("max");
			}
			else
			{
				lo = 0;
				hi = 1e9;
				if (key == "count")
					return Number(cells, delta, 1, 4096, 1, "", true);
				if (key == "lifetime")
					return Number(cells, delta, .01, 600, .01, " s");
				if (key == "size")
					return Number(cells, delta, .001, 100, .001, " m");
				if (key == "spread")
					return Number(cells, delta, 0, 100, .01);
				if (key == "gravity")
					return Number(cells, delta, -1.e9, 1.e9, .01);
				if (key == "softDistance")
					return Number(cells, delta, 0, 10, .01, " m");
				if (key == "depth")
					lo = -1e9;
				if (key == "sortingLayer" || key == "sortingOrder")
					return Number(cells, delta, -32768, 32767, 1, "", true);
				if (key == "refreshFrames")
					return Number(cells, delta, 1, 1024, 1, " frames", true);
				if (key == "planeTolerance")
					return Number(cells, delta, .001, 10, .001, " m", false);
				if (key == "shadowStrength")
					return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "shadowBias")
					return Number(cells, delta, 0, .1, .00001, "", false);
				if (key == "shadowNormalBias")
					return Number(cells, delta, 0, 1, .001, " m", false);
				if (key == "shadowDistance")
					return Number(cells, delta, .1, 1e6, .1, " m", false);
				if (key == "daylight")
					return Number(cells, delta, 0, 8, .01, "", false);
				if (key == "pixelZoom")
					return Number(cells, delta, 1, 16, .01, "x", false);
				if (key == "poseRate")
					return Number(cells, delta, 0, 120, 1, " Hz", true);
				if (key == "polyxYaw")
					return Number(cells, delta, 0, 360, 1, " deg", false);
				if (key == "wallFade")
					return Number(cells, delta, 0, 1, .01, "", false);
				if (key == "customAspect" || key == "orthographicSize" || key == "near" || key == "far")
					lo = .0001;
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
				if (key == "range")
					lo = .001;
				if (key == "kelvin")
				{
					if (!Number(cells, delta, 0, 40000, 50, " K", false))
						return false;
					for (nlohmann::ordered_json* cell : cells)
					{
						if (*cell > 0 && *cell < 1000)
							*cell = before == 0 ? 1000 : 0;
					}
					return true;
				}
				if (key == "linearDamping" || key == "angularDamping")
					hi = 1000;
				if (key == "bounciness")
					hi = 1;
				if (key == "friction")
					hi = 100;
				if (key == "slopeLimit")
					hi = 89;
				if (key == "minLimit" || key == "motorSpeed")
					lo = -1e9;
			}
			bool integral = script && shape.value("integral", false);
			if (integral)
			{
				lo = (std::max)(lo, -2147483648.);
				hi = (std::min)(hi, 4294967295.);
			}
			return Number(cells, delta, lo, hi, integral ? 1 : .02, unit, integral, script && shape.value("range", false));
		}
		else if (script)
		{
			if (snapshot.is_null() && (kind == "object" || kind == "component" || kind == "script"))
				snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
			try
			{
				changed = ScriptUI::Property(shape, value, snapshot);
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

		if (!changed)
			return false;
		for (nlohmann::ordered_json* target : cells)
			if (before.is_structured())
				Merge(*target, before, value);
			else
				*target = value;
		return true;
	}

	void Objects::WriteScript(Section& part, size_t i, const std::string& key, const Json& value, bool reset)
	{
		std::string id = part.Id(i);
		if (playing)
		{
			const nlohmann::ordered_json& shape = Types().at(part.kind).at("fields").at(key);
			if (snapshot.is_null())
				snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			Authoring::Project::CheckField(shape, value, snapshot, Types());
			Scripts::Invoke({{"op", "editInspector"}, {"id", id}, {"field", key}, {"type", shape.at("type")}, {"value", value}});
			Physics::Invalidate();
		}
		else
		{
			if (reset && !part.data[i].at("fields").contains(key))
				return;
			Authoring::Result result = reset ? project.ResetField(scene, id, key) : project.SetField(scene, id, key, value);
			if (!result.ok)
				throw std::runtime_error(result.Message());
		}
	}

	namespace
	{
		void ApplyField(Objects& view, Section& part, const std::string& key, const std::vector<Json>& values, bool reset)
		{
			const bool script = part.type == SCRIPT;
			const std::string container = part.Container();
			auto fields = [&](Json& data) -> Json&
			{
				return container.empty() ? data : data.at(container);
			};
			const bool cameraMode = part.type == CAMERA && key == "renderMode";
			if (values.size() > 1 && script && !reset)
			{
				const nlohmann::ordered_json& shape = view.Types().at(part.kind).at("fields").at(key);
				if (view.snapshot.is_null())
					view.snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
				for (const nlohmann::ordered_json& value : values)
				{
					Authoring::Project::CheckField(shape, value, view.snapshot, view.Types());
				}
			}
			if (part.type == JOINTS && key == "connected")
			{
				for (size_t i = 0; i < values.size(); ++i)
				{
					if (values[i] == view.nodes[i]->uuid)
						throw std::runtime_error("A joint cannot connect an object to itself.");
				}
			}

			// Keep every original entry intact until all targets have accepted the edit.
			size_t index = 0;
			try
			{
				for (; index < values.size(); ++index)
				{
					if (script)
					{
						view.WriteScript(part, index, key, values[index], reset);
					}
					else
					{
						Json next = part.data[index];
						// Let the camera choose the default for this mode, as it does for scripts.
						if (cameraMode)
							fields(next).erase("postProcessing");
						fields(next)[key] = values[index];
						view.Assign(part, index, std::move(next));
					}
				}
			}
			catch (const std::exception& failure)
			{
				std::string error = failure.what();
				while (true)
				{
					try
					{
						if (script && view.playing)
						{
							const nlohmann::ordered_json& saved = fields(part.data[index]);
							const nlohmann::ordered_json& shape = view.Types().at(part.kind).at("fields").at(key);
							const nlohmann::ordered_json& value = saved.contains(key) ? saved.at(key).at("value") : shape.at("default");
							view.WriteScript(part, index, key, value, false);
						}
						else
						{
							view.Assign(part, index, part.data[index]);
						}
					}
					catch (const std::exception& restore)
					{
						error += "\nCould not restore " + view.nodes[index]->name + " - " + restore.what();
					}
					if (index == 0)
						break;
					--index;
				}
				throw std::runtime_error(error);
			}
			if (!script)
			{
				for (size_t i = 0; i < values.size(); ++i)
				{
					Json& properties = fields(part.data[i]);
					properties[key] = values[i];
					if (cameraMode)
						properties["postProcessing"] = view.nodes[i]->GetComponent<ComponentCamera>(CAMERA)->camera.options.postProcessing;
				}
			}
		}
	}

	namespace
	{
		// A field that had no saved value goes back to following the script.
		void RestoreOverrides(Objects& view, Section& part, const std::string& key, const Json& saved)
		{
			for (size_t i = 0; i < part.data.size(); ++i)
			{
				Json next = part.data[i];
				if (saved.at(i).is_null())
					next.at("fields").erase(key);
				else
					next.at("fields")[key] = saved.at(i);
				view.Assign(part, i, next);
				part.data[i] = std::move(next);
			}
		}
	}

	void Objects::Fields(Section& part, bool all)
	{
		const bool script = part.type == SCRIPT;
		nlohmann::ordered_json& first = part.data[0];
		if (script && (!Types().contains(part.kind) || Types().at(part.kind).at("assetId") != first.at("assetId")))
		{
			ImGui::TextWrapped("Missing script %s. Reassign or compile it to edit its fields.", part.kind.c_str());
			return;
		}
		if (part.type == REFLECTION_PROBE)
		{
			if (nodes.size() == 1 && !playing)
				EditorProperties::Instance()->reflectionCapture.Draw(*nodes.front()->GetComponent<ComponentReflectionProbe>(REFLECTION_PROBE));
			else
				ImGui::TextDisabled("Select a single probe in Edit mode.");
			return;
		}
		if (part.type == ANIMATOR || part.type == DIRECTOR)
		{
			if (nodes.size() != 1)
			{
				ImGui::TextDisabled("Select one object to edit its animation");
				return;
			}
			nodes.front()->GetComponent(part.type)->UpdateGUI();
			if (part.type == ANIMATOR)
				EditorProperties::Instance()->animatorSection.Draw(*nodes.front()->GetComponent<ComponentAnimator>(ANIMATOR));
			return;
		}
		if (part.type == TESTING)
		{
			if (nodes.size() == 1 && !playing)
				nodes.front()->GetComponent(TESTING)->UpdateGUI();
			return;
		}
		if (script && playing &&
			std::ranges::any_of(part.data, [&](const Json& data)
		{
			return !live.contains(data.at("instanceId").get<std::string>());
		}))
		{
			ImGui::TextDisabled("No live instance");
			return;
		}
		ComponentCamera* camera = part.type == CAMERA && nodes.size() == 1 ? nodes.front()->GetComponent<ComponentCamera>(CAMERA) : nullptr;
		if (camera && (all || Match("Main Camera", panel.filter)))
		{
			bool main = camera->isMainCamera;
			ImGui::BeginDisabled(main || !camera->Eligible());
			if (ImGui::Checkbox("Main Camera", &main))
				camera->MakeMain();
			ImGui::EndDisabled();
			if (all)
				CameraDiagnostics(*camera);
		}
		const GraphicsPipeline pipeline = ProjectGraphicsPipeline();
		const bool polyx = pipeline == GraphicsPipeline::Polyx;
		bool expanded = true;
		std::string container = part.Container();
		auto fields = [&](Json& data) -> Json&
		{
			return container.empty() ? data : data.at(container);
		};
		nlohmann::ordered_json initial = part.Defaults();
		const nlohmann::ordered_json& schema = script ? Types().at(part.kind).at("fields") : fields(first);
		// Group only visible rows. Header attributes cover the following fields in declaration order.
		struct Field
		{
			Json::const_iterator field;
			std::string label, group, id;
		};
		std::vector<Field> rows;
		rows.reserve(schema.size());
		std::string header, groupId;
		for (nlohmann::ordered_json::const_iterator it = schema.cbegin(); it != schema.cend(); ++it)
		{
			const std::string& key = it.key();
			const nlohmann::ordered_json& record = it.value();
			if (GraphicsField(part.type, key) == FieldScope::Hidden)
				continue;
			if (part.type == MESH_RENDERER &&
				(key == "Skin" || key == "lods" || key == "MaterialOverrides" || key == "MaterialOverrideSemantics" || key == "Lightmap"))
				continue;
			if (script ? record.at("hidden").get<bool>() : HiddenKey(key))
				continue;
			if (part.type == LIGHT)
			{
				if ((key == "width" || key == "height") && schema.at("type") != "Area")
					continue;
				if ((key == "spotAngle" || key == "innerSpotAngle") && schema.at("type") != "Spot")
					continue;
				if (key == "range" && schema.at("type") == "Directional")
					continue;
			}
			if (part.type == PARTICLE_EMITTER && schema.at("renderMode") == 0 && (key == "softDistance" || key.starts_with("sorting")))
				continue;
			if (part.type == CAMERA)
			{
				if (key == "fov" && schema.at("projection") != 0)
					continue;
				if (key == "orthographicSize" && schema.at("projection") == 0)
					continue;
				if (key == "customAspect" && schema.at("aspectMode") != 6)
					continue;
				const GameObject* root = SceneProperties::Instance()->root;
				const bool linked = root && !root->lighting.empty();
				if (key == "overrideEnvironment" && !linked)
					continue;
				if (linked && !schema.value("overrideEnvironment", false) && (key == "skybox" || key == "daylight"))
					continue;
				if (key == "daylight" && schema.value("skybox", "") != "")
					continue;
				if (polyx)
				{
					const bool perspective = schema.at("projection") == 0;
					if (key == "pixelZoom" && perspective && schema.at("texelSplatting") == true)
						continue;
					const bool snapCamera = !perspective && schema.at("pixelSnapping") == true;
					if (!snapCamera && (key == "smoothPan" || key == "snapDuringTurns"))
						continue;
				}
				if (key == "background" && schema.at("clearFlags") > 1)
					continue;
				if (key == "targetTexture" && schema.at("renderMode") != 2)
					continue;
				if ((key == "aperture" || key == "shutterSeconds" || key == "iso") && !schema.value("physicalCamera", false))
					continue;
			}
			std::string label = script ? Label(key) : Title(key);
			if (part.type == CAMERA && key == "aperture")
				label = "Aperture (f-number)";
			if (part.type == CAMERA && key == "iso")
				label = "ISO";
			if (part.type == LIGHT && key == "intensity" && schema.value("physicalUnits", false))
				label = schema.at("type") == "Directional" ? "Illuminance (lux)" : "Flux (lm)";
			if (part.type == LIGHT && key == "kelvin")
				label = "Temperature (0 off)";
			if (part.type == PARTICLE_EMITTER && key == "count")
				label = "Burst count";
			if (script)
			{
				const std::string next = record.value("header", "");
				// A single C# declaration can apply the same Header to several fields.
				if (!next.empty() && next != header)
				{
					header = next;
					groupId = key;
				}
			}
			else
			{
				header = FieldGroup(part.type, key);
				groupId = header;
			}
			if (!all && !FieldMatches(part, key, label, header))
				continue;
			rows.push_back({it, label, header, groupId});
		}
		if (!script)
		{
			// Serialized properties from the same group need not be adjacent.
			std::map<std::string, size_t> order;
			for (const Field& row : rows)
			{
				if (GraphicsField(part.type, row.field.key()) == FieldScope::Shared)
					order.try_emplace(row.id, order.size());
			}
			for (const Field& row : rows)
				order.try_emplace(row.id, order.size());
			std::stable_sort(rows.begin(), rows.end(), [&](const Field& a, const Field& b)
			{
				return order.at(a.id) < order.at(b.id);
			});
		}
		for (std::vector<Field>::iterator rowIt = rows.begin(); rowIt != rows.end(); ++rowIt)
		{
			const std::string& key = rowIt->field.key();
			const nlohmann::ordered_json& record = rowIt->field.value();
			const std::string& label = rowIt->label;
			if (!rowIt->group.empty() && (rowIt == rows.begin() || rowIt->id != (rowIt - 1)->id))
			{
				if (all)
				{
					std::vector<Field>::iterator end = rowIt;
					bool jump = false;
					while (end != rows.end() && end->id == rowIt->id)
					{
						if (panel.jumpPending && end->field.key() == panel.jumpField)
							jump = true;
						++end;
					}
					if (jump)
						ImGui::SetNextItemOpen(true);
					const std::string title = rowIt->group + "###Group/" + rowIt->id;
					const bool open = script ? rowIt == rows.begin() : rowIt->group != "Debug";
					expanded = ImGui::CollapsingHeader(title.c_str(), open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
					if (expanded && camera && polyx && GraphicsField(part.type, key) == FieldScope::Pipeline)
					{
						if (ImGui::Button("Apply isometric preset"))
							camera->ApplyIsometricPreset();
						ImGui::SetItemTooltip("Choose orthographic projection and isometric rotation at the current position.");
					}
				}
				else if (!panel.inResults)
				{
					ImGui::SeparatorText(rowIt->group.c_str());
				}
			}
			if (!expanded)
				continue;
			const Json& defaultValue = script ? record.at("default") : fields(initial).at(key);
			std::vector<Json> values;
			for (Json& data : part.data)
			{
				const Json& props = fields(data);
				if (!script)
					values.push_back(props.at(key));
				else if (props.contains(key) && props.at(key).at("type") == record.at("type"))
					values.push_back(props.at(key).at("value"));
				else
					values.push_back(defaultValue);
			}
			std::vector<Json*> cells;
			for (Json& value : values)
				cells.push_back(&value);
			std::vector<std::string> path{nodes.front()->uuid, "Components", std::to_string(part.type)};
			if (part.Entry())
			{
				path.push_back("Entries");
				path.push_back(part.Id(0));
			}
			if (!container.empty())
				path.push_back(container);
			path.push_back(key);
			bool overridden = PrefabEditor::Property(sources, path, false);
			ImGui::PushID(key.c_str());
			{
				const std::string kind = script ? record.value("kind", "") : "";
				const bool array = kind == "collection";
				const bool lengthsDiffer = array && CollectionLengths(cells).different;
				const bool reference = kind == "resource" || kind == "object" || kind == "component" || kind == "script";
				const bool vector = kind == "vector" || (!script && values.front().is_array());
				const float controlWidth = ImGui::GetContentRegionAvail().x * (1 - column);
				const float em = ImGui::GetFontSize();
				const bool stacked = array || kind == "group" || kind == "curve" || kind == "string" ||
					((reference || values.front().is_string()) && controlWidth < 16 * em) || (vector && controlWidth < 12 * em);
				Row row(label, column, overridden, values.front().is_number() || vector, stacked, !all);
				row.Navigate(*this, part, key);
				bool changed = false, reset = false, cancelled = false;
				ObjectPicker& picker = ObjectPicker::Instance();
				Json before;
				picker.Watch();
				try
				{
					const bool particleMode = part.type == PARTICLE_EMITTER && key == "renderMode";
					changed = Control(script ? "" : particleMode ? "particleMode" : key, script ? record : Json{}, cells, row.drag);
					if (part.type == PARTICLE_EMITTER && key == "softDistance")
						ImGui::SetItemTooltip("Fade at opaque surfaces when scene depth is available. Zero disables the depth copy.");
					if (!script && key == "postProcessing")
						ImGui::SetItemTooltip("Show the scene's effects through this camera. Edit them in Panels > Post-Processing.");
					if (!script && key == "physicalCamera")
						ImGui::SetItemTooltip(
							"Use aperture, shutter time and ISO for manual exposure. Automatic exposure in the post-processing takes priority.");
					if (!script && key == "pixelSnapping")
						ImGui::SetItemTooltip(
							"Snap object motion and the orthographic camera to the pixel grid in this view. Turning this off keeps texel splatting and the grid resolution unchanged.");
					if (!script && key == "smoothPan")
						ImGui::SetItemTooltip(
							"Keep the scene snapped to the grid and pan one display pixel at a time. At 2x or larger, turn this off for whole grid steps.");
					if (!script && key == "texelSplatting")
						ImGui::SetItemTooltip(
							"On by default. Orthographic views keep their pixel grid and Smooth Pan. Perspective views use full resolution. Adds a camera color and depth pass.");
					if (!script && key == "ink")
						ImGui::SetItemTooltip(
							"Needs the Outline effect. Choose Camera to use the effect's color, Off to skip this mesh, or a color override.");
					if (!script && key == "polyxReveal")
						ImGui::SetItemTooltip(
							"Target protects this mesh on Polyx cameras. Blocker enables an ordered fade on generated surface shaders.");
					if (!script && key == "wallFade")
						ImGui::SetItemTooltip("Reveal up to eight target meshes through flagged blockers. Set both roles on Mesh Renderers.");
					if (!script && key == "polyxStatic")
						ImGui::SetItemTooltip("Disable on moving props. Skinned, animated and physics objects use the original geometry.");
					if (!script && key == "poseRate")
						ImGui::SetItemTooltip("Zero uses the current pose. A positive rate holds bones and attachments in this view only.");
					if (!script && key == "polyxSnap")
						ImGui::SetItemTooltip(
							"Automatic snaps motion on every Polyx camera and keeps a character and its accessories together. Select a group to share one pivot.");
					if (!script && key == "polyxYaw")
						ImGui::SetItemTooltip("Degrees between facing directions for the snapped group. Zero keeps smooth rotation.");
					if (script)
					{
						std::string tip = record.value("tooltip", "");
						if (!tip.empty())
							ImGui::SetItemTooltip("%s", tip.c_str());
					}
				}
				catch (const std::exception& e)
				{
					ImGui::TextWrapped("%s", e.what());
				}
				if (picker.Opened())
				{
					before["values"] = values;
					if (script && !playing)
					{
						Json& overrides = before["saved"];
						for (Json& data : part.data)
						{
							const Json& saved = fields(data);
							overrides.push_back(saved.contains(key) ? saved.at(key) : Json());
						}
					}
				}
				if (picker.Restore(before))
				{
					cancelled = true;
					values = before.at("values").get<std::vector<Json>>();
				}
				Inspector::Clip& clip = panel.property;
				std::string tag = script ? record.value("type", "") : std::to_string(part.type) + "/" + key;
				if (row.context || (ImGui::IsItemHovered() && ImGui::IsMouseReleased(1)))
					ImGui::OpenPopup("Property");
				if (ImGui::BeginPopup("Property"))
				{
					if (lengthsDiffer)
						ImGui::TextDisabled("Array lengths differ");
					if (ImGui::MenuItem("Reset", nullptr, false, !lengthsDiffer))
					{
						reset = true;
						changed = true;
						std::ranges::fill(values, defaultValue);
					}
					if (ImGui::MenuItem("Copy Value"))
						clip = Clip(part, *nodes[0], values.front(), tag);
					if (ImGui::MenuItem("Paste Value", nullptr, false, clip.property == tag && !lengthsDiffer))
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
					try
					{
						if (cancelled && script && !playing)
							RestoreOverrides(*this, part, key, before.at("saved"));
						else
							ApplyField(*this, part, key, values, reset);
					}
					catch (const std::exception& e)
					{
						Error(e.what());
					}
				}
			}
			ImGui::PopID();
		}
		if (part.type == PARTICLE_EMITTER && nodes.size() == 1)
		{
			ComponentParticleEmitter* emitter = nodes.front()->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER);
			if (all && ImGui::Button("Emit"))
				emitter->Burst();
			if (!emitter->materialSlot.MaterialId().empty())
			{
				std::shared_ptr<Material> material = emitter->GetSharedMaterial();
				Shader* shader = material ? material->GetShader() : nullptr;
				if (!shader || !shader->Program().usesObject || material->HasFeature(ShaderFeature::Decal))
					ImGui::TextWrapped("Choose a mesh material for particles. Using the default until it is available.");
				try
				{
					panel.materials.DrawSlots({&emitter->materialSlot}, playing, all ? "" : panel.filter, column, nullptr, this, &part);
				}
				catch (const std::exception& e)
				{
					Error(e.what());
				}
			}
		}
		if (camera && all && ImGui::CollapsingHeader("Statistics"))
		{
			const Camera& view = camera->camera;
			const CameraStats& stats = view.stats;
			ImGui::TextDisabled("%s", stats.rendered ? "Rendering" : "Idle");
			if (stats.height)
			{
				ImGui::Text("Output %d x %d   Aspect %.3f", stats.width, stats.height, float(stats.width) / stats.height);
				if (view.frustum.type == PerspectiveFrustum)
					ImGui::Text("FOV %.2f H / %.2f V", math::RadToDeg(view.frustum.horizontalFov), view.options.fov);
				ImGui::Text("Meshes %d visible / %d culled", stats.visible, stats.culled);
				ImGui::Text("%zu draw calls / %zu triangles", stats.calls, stats.triangles);
				ImGui::Text("Raster %d x %d   Samples %d%s", stats.rasterWidth, stats.rasterHeight, stats.effectiveSamples,
					stats.effectiveFxaa ? " + FXAA" : "");
				if (!polyx)
					ImGui::Text("Ambient occlusion %s", stats.occlusionActive ? "active" : "off");
				ImGui::Text("Exposure %s", stats.autoExposureActive ? "automatic" : "manual");
				if (view.Quality().dynamicResolution)
					ImGui::Text("Dynamic resolution %s", stats.dynamicActive ? "active" : "unavailable");
				if (view.Quality().temporalUpscaling)
					ImGui::Text("Temporal reconstruction %s", stats.temporalActive ? "active" : "unavailable");
				if (!polyx && view.effects && view.options.postProcessing)
				{
					const PostSettings& post = view.effects->settings;
					if (post.motionBlur > 0)
						ImGui::Text("Motion vectors %s", stats.motionActive ? "active" : "unavailable");
					if (post.depthOfField > 0)
						ImGui::Text("Depth of field %s", stats.depthOfFieldActive ? "active" : "unavailable");
					if (post.lutStrength > 0 && !post.gradingLut.empty())
						ImGui::Text("Color lookup %s", stats.lutActive ? "active" : "missing or invalid");
				}
			}
		}
		if (script && !playing)
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : first.at("fields").items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::ordered_json& saved = keyEntry.value();
				if (!schema.contains(key) || saved.at("type") != schema.at(key).at("type"))
				{
					ImGui::TextWrapped("Saved field '%s' is missing or has changed type.", key.c_str());
					if (ImGui::SmallButton(("Reset override##" + key).c_str()))
						ScriptUI::Report(project.ResetField(scene, part.Id(0), key));
				}
			}
		if (nodes.size() == 1 && part.type == MESH_RENDERER && all)
		{
			ComponentMeshRenderer* component = nodes[0]->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			ResourceMesh* resource = component->Resource();
			if (resource && component->skinIndex < 0 && ImGui::CollapsingHeader("Level of detail"))
			{
				ImGui::TextWrapped(
					polyx ? "Choose alternatives below each height in logical pixels." : "Choose alternatives below each projected height.");
				nlohmann::ordered_json levels = component->Lods();
				bool changed = false;
				for (size_t i = 0; i < levels.size(); ++i)
				{
					ImGui::PushID(int(i));
					nlohmann::ordered_json& level = levels[i];
					ImGui::Text("LOD %zu", i + 1);
					ImGui::SameLine();
					bool remove = ImGui::SmallButton("Remove");
					{
						Row row("Below (px)", column);
						float pixels = level.at("pixels");
						float low = i + 1 < levels.size() ? levels[i + 1].at("pixels").get<float>() + .01f : .01f;
						float high = i ? levels[i - 1].at("pixels").get<float>() - .01f : 65536.f;
						if (ImGui::DragNumber("##Height", &pixels, .5f, low, high, "", ImGuiSliderFlags_AlwaysClamp))
						{
							level["pixels"] = pixels;
							changed = true;
						}
					}
					{
						Row row("Mesh", column);
						changed |= Reference("Mesh Uuid", level.at("mesh"), false);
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
					if (Reference("Mesh Uuid", mesh, false, {.empty = "Choose a mesh", .optional = false, .deferred = true}) && mesh != "")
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
				const Meshe& mesh = resource->meshRenderer->mesh;
				ImGui::TextDisabled(
					"%zu vertices   %zu indices   %u faces", mesh.vertices.size(), mesh.indices.size(), unsigned(mesh.numFaces));
			}
		}
	}
} // namespace Inspector

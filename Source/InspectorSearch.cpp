#include "InspectorComponents.h"
#include "Tools/NlohmannUtilities.h"
#include "AudioTypes.h"
#include "ComponentUI.h"
#include "ModuleScene.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "GameObject.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ShaderManager.h"
#include "WindowCodeEditor.h"
#include "imgui_internal.h"
#include <algorithm>
#include <sstream>

namespace Inspector
{
	namespace
	{
		std::string RemainingTerms(const std::string& query, const Section& part)
		{
			std::string name = part.title + " " + part.kind;
			if (part.type == SCRIPT)
				name += " C# Script";
			std::istringstream input(query);
			std::string term, result;
			while (input >> term)
			{
				if (Match(name, term))
					continue;
				if (!result.empty())
					result += ' ';
				result += term;
			}
			return result;
		}

		bool MaterialMatches(GameObject& object, CO_TYPE type, const std::string& filter)
		{
			if (type == MESH_RENDERER && Match("Renderer overrides", filter))
				return true;
			std::shared_ptr<Material> material = type == MESH_RENDERER
				? object.GetComponent<ComponentMeshRenderer>(type)->GetSharedMaterial()
				: object.GetComponent<ComponentParticleEmitter>(type)->GetSharedMaterial();
			if (material && Match("Material Shader Blend Cull Depth write Render state", filter))
				return true;
			Shader* shader = material ? material->GetShader() : nullptr;
			if (!shader)
				return false;
			for (const ShaderProperty& property : shader->Properties())
			{
				const char* const prefix = property.type == PropertyType::Texture ? "Material Textures " : "Material ";
				if (Match(prefix + property.name + " " + property.label, filter))
					return true;
			}
			return false;
		}
	}

	void Objects::VisitField(const Section& part, const std::string& key)
	{
		const std::string id = part.Id(0);
		pending = [this, id, key]
		{
			Navigate(id);
			panel.jumpField = key;
			panel.jumpComponent = id;
			panel.jumpPending = true;
		};
	}

	float Objects::Highlight(const Section& part, const std::string& key)
	{
		if (panel.jumpField.empty() || key != panel.jumpField || part.Id(0) != panel.jumpComponent)
			return 0.f;
		if (panel.jumpPending)
		{
			ImGui::SetScrollHereY(.4f);
			panel.jumpPending = false;
			panel.highlightEnd = ImGui::GetTime() + 1.;
		}
		const double remaining = panel.highlightEnd - ImGui::GetTime();
		if (remaining <= 0.)
			panel.jumpField.clear();
		return float(remaining);
	}

	bool Objects::FieldMatches(const Section& part, const std::string& key, const std::string& label, const std::string& header)
	{
		std::string text = header + " " + label + " " + key;
		if (Match(text, panel.filter))
			return true;
		const std::string container = part.Container();
		const nlohmann::ordered_json& first = part.data.front();
		const nlohmann::ordered_json& fields = container.empty() ? first : first.at(container);
		if (!fields.contains(key))
			return false;
		const nlohmann::ordered_json& data = fields.at(key);
		if (part.type == SCRIPT && !data.value("reference", false))
		{
			const nlohmann::ordered_json* shape = &Types().at(part.kind).at("fields").at(key);
			while (shape->contains("element"))
				shape = &shape->at("element");
			if (shape->at("kind") != "resource")
				return false;
		}
		const nlohmann::ordered_json& value = part.type == SCRIPT ? data.at("value") : data;
		auto match = [&](const Json& item)
		{
			if (!item.is_string())
				return false;
			const std::string& id = item.get_ref<const std::string&>();
			if (id.empty())
				return false;
			if (Resource* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str()))
				return Match(text + " " + resource->GetName(), panel.filter);
			if (part.type != SCRIPT && key != "connected")
				return false;
			if (referenceNames.empty())
			{
				if (snapshot.is_null())
					snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
				for (const nlohmann::ordered_json& object : snapshot)
				{
					const std::string name = object.value("Name", "");
					referenceNames[object.at("UUID")] = name;
					for (const nlohmann::ordered_json& component : object.at("Components"))
					{
						if (component.contains("UUID"))
							referenceNames[component.at("UUID")] = name;
						if (!component.contains("Entries"))
							continue;
						for (const nlohmann::ordered_json& entry : component.at("Entries"))
						{
							const std::string instance = entry.at("instanceId").get<std::string>();
							std::string& display = referenceNames[instance];
							display = name;
							if (object.contains("Editor") && object.at("Editor").contains("componentNames"))
								display += " " + object.at("Editor").at("componentNames").value(instance, "");
						}
					}
				}
			}
			return referenceNames.contains(id) && Match(text + " " + referenceNames.at(id), panel.filter);
		};
		return value.is_array() ? std::ranges::any_of(value, match) : match(value);
	}

	void Objects::Results()
	{
		struct Result
		{
			Section* part;
			std::string filter;
			int rank;
		};
		const std::string query = panel.filter;
		std::vector<Result> results;
		for (Inspector::Section& part : sections)
		{
			if (navigation->scriptsOnly && part.type != SCRIPT)
				continue;
			std::string remaining = RemainingTerms(query, part);
			if (remaining.empty())
			{
				results.push_back({&part, {}, 0});
				continue;
			}
			if (part.missing)
				continue;
			panel.filter = remaining;
			const nlohmann::ordered_json& first = part.data.front();
			std::string container = part.Container();
			const nlohmann::ordered_json& fields =
				part.type == SCRIPT ? Types().at(part.kind).at("fields") : (container.empty() ? first : first.at(container));
			int rank = 3;
			std::string header;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : fields.items())
			{
				const std::string& key = keyEntry.key();
				const nlohmann::ordered_json& record = keyEntry.value();
				if (part.type == SCRIPT)
				{
					if (record.value("hidden", false))
						continue;
					if (!record.value("header", "").empty())
						header = record.at("header");
				}
				else
				{
					if (GraphicsField(part.type, key) == FieldScope::Hidden || key == "UUID" || key == "Type" || key == "Active" ||
						key == "instanceId" || key == "enabled" || key == "shape" || key == "Model Uuid")
						continue;
					header = FieldGroup(part.type, key);
				}
				if (Match(Label(key), remaining))
					rank = 1;
				else if (FieldMatches(part, key, Label(key), header) || MatchesField(part.type, key, remaining))
					rank = (std::min)(rank, 2);
				else if (part.type != SCRIPT && record.is_object())
				{
					for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nestedEntry : record.items())
					{
						const std::string& nested = nestedEntry.key();
						if (Match(Label(nested), remaining))
							rank = (std::min)(rank, 2);
					}
				}
			}
			if (part.type == CAMERA && Match("Main Camera", remaining))
				rank = 1;
			if (part.type == PARTICLE_EMITTER && Match("Burst count", remaining))
				rank = 1;
			if ((part.type == MESH_RENDERER || part.type == PARTICLE_EMITTER) && MaterialMatches(*nodes.front(), part.type, remaining))
				rank = (std::min)(rank, 2);
			if (rank < 3)
				results.push_back({&part, remaining, rank});
		}
		std::stable_sort(results.begin(), results.end(), [](const Result& a, const Result& b)
		{
			return a.rank < b.rank;
		});
		for (Result& result : results)
		{
			Inspector::Section& part = *result.part;
			const std::string id = part.Id(0);
			panel.filter = result.filter;
			drewSection = true;
			ImGui::PushID(id.c_str());
			if (ImGui::Selectable(part.title.c_str()))
				pending = [this, id]
				{
					Navigate(id);
				};
			ImGui::SetItemTooltip("Open %s", part.title.c_str());
			ImGui::PopID();
			if (!result.filter.empty() && !Audio::IsAudio(part.type) && !UI::IsType(part.type) && part.type != ANIMATOR &&
				part.type != DIRECTOR && part.type != TESTING && part.type != REFLECTION_PROBE)
			{
				Details(part, false);
			}
			ImGui::Separator();
		}
		panel.filter = query;
	}
} // namespace Inspector

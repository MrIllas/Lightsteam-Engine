#include "ModuleAudio.h"
#include "Tools/NlohmannUtilities.h"
#include "ModuleUI.h"
#include "Application.h"
#include "ScriptRuntime.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ComponentParticleEmitter.h"
#include "RuntimeObjects.h"
#include "Physics.h"
#include "PhysicsCommands.h"
#include "PlayerAPI.h"
#include "Renderer.h"
#include "Gizmos/Gizmos.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "ComponentScript.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
#include "GameObject.h"
#include "GameTime.h"
#include "MeshImporter.h"
#include "RuntimeMaterials.h"
#include "CameraAsset.h"
#include "PostProfile.h"
#include "Graphics.h"
#include "imgui.h"
#include <set>
#include <thread>
#include <unordered_map>
#include <cstring>
#include "ScriptAPI.h"

namespace Scripts
{
	const Json* syntheticInput = nullptr;
	bool gameFocused = false;
	Json messages = Json::array();
	namespace
	{
		Application* app = nullptr;
		size_t errorCount = 0;
		std::thread::id thread;
		std::vector<std::unique_ptr<GameObject>> created;
		std::vector<std::pair<std::string, std::string>> parents;
		std::vector<std::string> destroyed;
		bool ending = false;
		bool gameGizmos = false, nextGameGizmos = false, consumedLeft = false;
		Json pausedDrawings = Json::array();
		std::string previewAssembly;
		Json previewEntries;
		const GizmoFields* editFields = nullptr;

		GameObject* Root()
		{
			return SceneProperties::Instance()->root;
		}

		template<class Fn> void Visit(GameObject* o, const Fn& fn)
		{
			fn(o);
			for (GameObject* child : o->children)
			{
				Visit(child, fn);
			}
		}

		struct Slot
		{
			GameObject* object;
			uint32_t generation;
		};
		std::vector<Slot> slots;
		std::vector<uint32_t> freeSlots;
		std::unordered_map<std::string, uint64_t> handles;
		std::unordered_map<std::string, GameObject*> firstByName;
		uint32_t serial = 0;

		void RegisterTree(GameObject* tree)
		{
			Visit(tree, [](GameObject* node)
			{
				uint32_t index;
				if (freeSlots.empty())
				{
					index = uint32_t(slots.size());
					slots.push_back({});
				}
				else
				{
					index = freeSlots.back();
					freeSlots.pop_back();
				}
				slots[index] = {node, ++serial};
				handles[node->uuid] = (uint64_t(serial) << 32) | index;
			});
		}

		void UnregisterTree(GameObject* tree)
		{
			Visit(tree, [](GameObject* node)
			{
				std::unordered_map<std::string, uint64_t>::iterator it = handles.find(node->uuid);
				if (it == handles.end())
					return;
				uint32_t index = uint32_t(it->second);
				slots[index].object = nullptr;
				freeSlots.push_back(index);
				handles.erase(it);
			});
		}

		GameObject* ObjectFor(uint64_t handle)
		{
			uint32_t index = uint32_t(handle);
			if (index >= slots.size() || slots[index].generation != uint32_t(handle >> 32))
				return nullptr;
			return slots[index].object;
		}

		GameObject* Resolve(const std::string& id)
		{
			if (editFields)
				return Find(Root(), id);
			std::unordered_map<std::string, uint64_t>::iterator it = handles.find(id);
			return it == handles.end() ? nullptr : ObjectFor(it->second);
		}

		GameObject* Stage(std::unique_ptr<GameObject> item)
		{
			created.push_back(std::move(item));
			RegisterTree(created.back().get());
			return created.back().get();
		}

		bool Eligible(GameObject* node)
		{
			if (!node)
				return false;
			Component* script = node->GetComponent(SCRIPT);
			if (!script || !script->active)
				return false;
			for (; node; node = node->parent)
			{
				if (!node->active)
					return false;
			}
			return true;
		}

		void Discard()
		{
			PlayerAPI::SceneChanged();
			Physics::Clear();
			firstByName.clear();
			handles.clear();
			slots.clear();
			freeSlots.clear();
			created.clear();
			destroyed.clear();
			parents.clear();
			if (gameGizmos)
				Gizmos::ClearGame();
			gameGizmos = nextGameGizmos = consumedLeft = false;
			pausedDrawings.clear();
		}

		void Commit()
		{
			firstByName.clear();
			Physics::Invalidate();
			for (std::unique_ptr<GameObject>& item : created)
			{
				Root()->AddChildren(item.release());
			}
			created.clear();
			for (std::pair<std::string, std::string>& idEntry : parents)
			{
				std::string& id = idEntry.first;
				std::string& p = idEntry.second;
				GameObject* object = Resolve(id);
				GameObject* parent = p.empty() ? Root() : Resolve(p);
				if (object && parent && object != Root())
					object->SetParent(parent);
			}
			parents.clear();
			std::vector<std::string> queue = std::exchange(destroyed, {});
			for (std::string& id : queue)
			{
				GameObject* object = Resolve(id);
				if (!object || object == Root())
					continue;
				Json ids = Json::array();
				Visit(object, [&](GameObject* o)
				{
					ids.push_back(o->uuid);
				});
				Invoke({{"op", "remove"}, {"ids", ids}});
				Physics::Invalidate();
				firstByName.clear();
				UnregisterTree(object);
				object->parent->RemoveChildren(object);
				delete object;
			}
		}

		Json Vector(float3 p)
		{
			return {{"X", p.x}, {"Y", p.y}, {"Z", p.z}};
		}
		float3 Vector(const Json& p)
		{
			return {p.at("X"), p.at("Y"), p.at("Z")};
		}

		Json Transform(ComponentTransform& t, const std::string& op, const Json& value)
		{
			bool set = !value.is_null();
			if (op == "localToWorld")
			{
				float4x4 m = t.GetWorldMatrix().Transposed();
				Json data = Json::array();
				for (float (&row)[4] : m.v)
				{
					for (float v : row)
					{
						data.push_back(v);
					}
				}
				return data;
			}
			if (op == "scale" || op == "position" || op == "euler")
			{
				float3& v = op == "scale" ? t.localScale : op == "position" ? t.position : t.rotation;
				if (set)
					v = Vector(value);
				return Vector(v);
			}
			ComponentTransform* parent = t.owner->parent ? t.owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			if (op == "world")
			{
				float4x4 m = parent ? parent->GetWorldMatrix().Transposed() : float4x4::identity;
				if (set)
				{
					if (fabsf(m.Determinant3()) < 1e-8f)
						throw std::runtime_error("Singular parent transform");
					t.position = m.Inverted().TransformPos(Vector(value));
				}
				return Vector(m.TransformPos(t.position));
			}
			if (op != "orientation" && op != "rotation")
				throw std::runtime_error("Invalid transform operation");
			Quat basis = Quat::identity;
			if (op == "orientation")
			{
				for (ComponentTransform* p = parent; p;
					p = p->owner->parent ? p->owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr)
				{
					basis = p->GetRotationAsQuat() * basis;
				}
			}
			if (set)
			{
				Quat q(value.at("X"), value.at("Y"), value.at("Z"), value.at("W"));
				if (q.LengthSq() < 1e-10f)
					throw std::runtime_error("Zero quaternion");
				t.rotation = MathGeoLibUtilities::ToEulerDegrees(basis.Inverted() * q.Normalized());
			}
			Quat q = basis * t.GetRotationAsQuat();
			return {{"X", q.x}, {"Y", q.y}, {"Z", q.z}, {"W", q.w}};
		}

		Json Process(const Json& r)
		{
			if (!app || thread != std::this_thread::get_id())
				throw std::runtime_error("Engine thread required");
			std::string op = r.at("op").get<std::string>(), id = r.at("id").get<std::string>(), key = r.at("key").get<std::string>();
			const nlohmann::ordered_json& value = r.at("value");
			bool set = !value.is_null();
			if (set &&
				(op == "enabled" || op == "mesh" || op == "active" || op == "addComponent" || op == "removeComponent" ||
					PhysicsCommands::Changes(op)))
				Physics::Invalidate();
			if (op == "log" || op == "fault")
			{
				std::string text = op == "log"
					? value.get<std::string>()
					: id + " / " + key + " / " + value.at("phase").get<std::string>() + " " + value.at("message").get<std::string>();
				LOG_TYPE level = LOG_TYPE::ENGINE;
				if (op == "fault" || key == "error")
					level = LOG_TYPE::ERRO;
				else if (key == "warning")
					level = LOG_TYPE::ATTENTION;
				else if (key == "success")
					level = LOG_TYPE::SUCCESS;
				else if (key == "print")
					level = LOG_TYPE::NONE;
				if (level == LOG_TYPE::ERRO)
					++errorCount;
				LOG_GAME(level, "%s", text.c_str());
				if (messages.size() >= 256)
					messages.erase(messages.begin());
				nlohmann::ordered_json message = r;
				message["code"] = op == "fault" ? "LS600" : "LSLOG";
				message["severity"] = level == LOG_TYPE::ERRO ? "Error" : level == LOG_TYPE::ATTENTION ? "Warning" : "Info";
				if (op == "fault")
				{
					message["objectId"] = id;
					message["instanceId"] = key;
				}
				messages.push_back(std::move(message));
				return true;
			}
			if (op == "gizmoDraw" || op == "gizmoHandle")
			{
				Gizmos::Detail::Viewport& view = Gizmos::Detail::view;
				if (!view.camera)
					throw std::runtime_error("No active gizmo viewport");
				auto submit = [&](const Json& command)
				{
					nlohmann::ordered_json result = Gizmos::Detail::Command(command);
					if (view.game)
					{
						consumedLeft |= view.submitted;
						if (!app->game)
							pausedDrawings.push_back(command);
					}
					return result;
				};
				if (op == "gizmoHandle")
					return submit(value);
				for (const nlohmann::ordered_json& command : value)
				{
					submit(command);
				}
				return true;
			}
			if (editFields)
			{
				if (op == "gizmoEdit")
				{
					Physics::Invalidate();
					if (!Gizmos::Detail::view.submitted)
						return false;
					GameObject* owner = Resolve(id);
					ComponentTransform* t = owner ? owner->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
					const nlohmann::ordered_json& changes = value.at("transform");
					if (!changes.empty() && !t)
						throw std::runtime_error("Transform required");
					if (changes.empty())
						(*editFields)(key, value.at("fields"));
					else
					{
						float3 p = t->position, r = t->rotation, s = t->localScale;
						try
						{
							for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : changes.items())
							{
								const std::string& name = nameEntry.key();
								const nlohmann::ordered_json& data = nameEntry.value();
								Transform(*t, name, data);
							}
							(*editFields)(key, value.at("fields"));
						}
						catch (...)
						{
							t->position = p;
							t->rotation = r;
							t->localScale = s;
							throw;
						}
					}
					return true;
				}
				if ((set && op != "key" && op != "mouse" && op != "projection" && !(op == "ignoreLayers" && value.size() == 2)) ||
					(op == "player" && key == "quit") || op == "create" || op == "destroy" || op == "load" || (op == "camera" && !id.empty()))
				{
					throw std::runtime_error("Scene changes are restricted during Edit gizmo callbacks");
				}
			}
			Json result;
			if (PhysicsCommands::Handles(op) && PhysicsCommands::Process(r, result, Root(), nullptr))
			{
				if ((op == "findCollider" || op == "findJoint") && result.is_null())
				{
					for (std::unique_ptr<GameObject>& pending : created)
					{
						PhysicsCommands::Process(r, result, pending.get(), nullptr);
						if (!result.is_null())
							break;
					}
				}
				return result;
			}
			if (op == "root")
				return Root()->uuid;
			if (op == "sceneCount")
				return app->scene->included.size();
			if (op == "buildIndex")
			{
				std::vector<std::string>& paths = app->scene->included;
				for (size_t i = 0; i < paths.size(); ++i)
				{
					if (std::filesystem::path(paths[i]).lexically_normal() ==
						std::filesystem::path(app->scene->CurrentPath()).lexically_normal())
						return i;
				}
				return -1;
			}
			if (op == "rootObjects")
			{
				nlohmann::ordered_json ids = Json::array();
				for (GameObject* child : Root()->children)
				{
					if (id == "all" || (child->active && Root()->active))
						ids.push_back(child->uuid);
				}
				return ids;
			}
			if (op == "objects" || op == "namedObjects" || op == "componentsOfType")
			{
				nlohmann::ordered_json ids = Json::array();
				auto collect = [&](auto& self, GameObject* node) -> void
				{
					if (id != "all" && !node->active)
						return;
					if (node != Root() && op == "componentsOfType")
					{
						nlohmann::ordered_json token = RuntimeObjects::ParseComponent(*node, "componentId", key, nullptr);
						if (token != "")
							ids.push_back(Json::array({node->uuid, std::move(token)}));
					}
					else if (node != Root() && (op == "objects" || key == node->name))
						ids.push_back(node->uuid);
					for (GameObject* child : node->children)
					{
						self(self, child);
					}
				};
				collect(collect, Root());
				return ids;
			}
			if (op == "audioSources" || op == "audioSource" || op == "audioSourceEnabled" || op == "findAudioSource")
				return app->audio->Command(id.empty() ? nullptr : Resolve(id), op, {{"id", key}, {"value", value}});
			if (op == "audio")
				return app->audio->Command(id.empty() ? nullptr : Resolve(id), key, value);
			if (op == "uiEvents")
				return std::exchange(app->ui->events, Json::array());
			if (op == "uiAction")
			{
				app->ui->RunAction(id, key, value);
				return true;
			}
			if (op == "uiCreate")
			{
				GameObject* node = UI::Create(id.empty() ? Root() : Resolve(id), key);
				if (!node)
					throw std::runtime_error("Invalid UI parent or preset");
				RegisterUI(node);
				return node->uuid;
			}
			if (op == "ambient" || op == "sceneLighting")
			{
				CameraAsset* lighting = CameraAsset::Find(Root()->lighting, RESOURCE_TYPE::LIGHTING);
				if (op == "sceneLighting" && key == "linked")
					return lighting != nullptr;
				if (op == "sceneLighting" && key == "rayQueriesSupported")
					return ProjectGraphicsPipeline() == GraphicsPipeline::RayTracing && Graphics::RayQueriesSupported();
				if (lighting)
					return lighting->RuntimeSetting(op == "ambient" ? "ambient" : key, value);
				if (op != "ambient")
					throw std::runtime_error("Link a Lighting asset to this scene first.");
				float3& ambient = Root()->ambient;
				if (set)
					ambient = {value.at(0), value.at(1), value.at(2)};
				return Json::array({ambient.x, ambient.y, ambient.z});
			}
			if (op == "postProcessing")
			{
				// The ID is an effect name or a full-screen material. Without one, the key reads the whole asset.
				CameraAsset* profile = PostProfile::Find(*Root());
				if (key == "profile")
				{
					if (!set)
						return profile ? profile->GetUUID() : "";
					if (!value.get<std::string>().empty() && !CameraAsset::Find(value.get<std::string>(), RESOURCE_TYPE::RENDER_PROFILE))
						throw std::runtime_error("Choose a post-processing asset");
					Root()->postProcessing = value.get<std::string>();
					return true;
				}
				if (key == "effects")
				{
					Json found = Json::array();
					if (!profile)
						return found;
					// A deleted material draws nothing and has no name.
					for (const Json& effect : PostProfile::List(profile->Settings()))
						if (PostEffects::Find(effect.get<std::string>()) ||
							ResourceProperties::Instance()->Find<Resource>(effect.get<std::string>().c_str()))
							found.push_back(effect);
					return found;
				}
				if (!profile)
					throw std::runtime_error("The scene has no post-processing asset");
				return profile->RuntimeEffect(id, key, value);
			}
			if (op != "material" && RuntimeMaterials::Process(op, id, key, value, result))
				return result;
			if (op == "resources" || op == "resourceName")
				return RuntimeObjects::Resources(op, id);
			if (op == "scene")
				return std::filesystem::path(app->scene->CurrentPath()).stem().string();
			if (op == "load")
			{
				if (ending || !(set ? app->scene->RequestBuildScene(value.get<size_t>()) : app->scene->RequestBuildScene(key)))
				{
					throw std::runtime_error("Scene not enabled in Build Settings");
				}
				return true;
			}
			if (op == "resource")
			{
				std::map<std::string, Resource*>& resources = ResourceProperties::Instance()->resources;
				return resources.contains(id) && resources.at(id) ? int(resources.at(id)->GetType()) : -1;
			}
			if (op == "time")
			{
				if (key == "resume")
					WorldTime::Resume();
				else if (set)
					WorldTime::SetScale(value.get<float>());
				return WorldTime::Get().scale;
			}
			if (op == "key" && app->ui->consumeKeys)
				return KEY_IDLE;
			if (op == "mouse" && ((consumedLeft && value == SDL_BUTTON_LEFT) || app->ui->ConsumesMouse(value.get<int>())))
				return KEY_IDLE;
			if (syntheticInput)
			{
				const nlohmann::ordered_json& data = *syntheticInput;
				if (op == "key" || op == "mouse")
				{
					nlohmann::ordered_json::const_iterator group = data.find(op);
					return group == data.end() ? 0 : group->value(std::to_string(value.get<int>()), 0);
				}
				if (op == "wheel")
					return data.value(op, 0.f);
				if (op == "pointer" || op == "motion")
				{
					std::vector<float> point = data.value(op, std::vector<float>{0, 0});
					return {{"X", point.at(0)}, {"Y", point.at(1)}};
				}
			}
			bool input = app->game || (gameFocused && ImGui::GetCurrentContext() && !ImGui::GetIO().WantTextInput);
			if (op == "player" || op == "projection" || op == "pointer" || op == "motion")
			{
				if (!PlayerAPI::Process(r, result, *app, op == "projection" ? Resolve(id) : nullptr, input))
				{
					throw std::runtime_error("Unknown player query");
				}
				return result;
			}
			ModuleInput* in = app->input;
			if (op == "key" || op == "mouse")
			{
				int code = value.get<int>();
				if (code < 1 || code >= (op == "key" ? SDL_SCANCODE_COUNT : 6))
					throw std::runtime_error("Invalid input code");
				return !input ? KEY_IDLE : op == "key" ? in->GetGameKey(code) : in->GetMouseButton(code);
			}
			if (op == "wheel")
				return input ? in->GetMouseZ() : 0.f;
			if (op == "animationEvents")
			{
				nlohmann::ordered_json result = Json::array();
				Visit(Root(), [&](GameObject* node)
				{
					if (ComponentDirector* director = node->GetComponent<ComponentDirector>(DIRECTOR))
					{
						for (nlohmann::ordered_json& event : director->events)
							result.push_back({node->uuid, event});
						director->events.clear();
					}
					ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR);
					if (!animator)
						return;
					for (nlohmann::ordered_json& event : animator->events)
						result.push_back({node->uuid, event});
					animator->events.clear();
				});
				return result;
			}
			if (op == "primitive")
			{
				return Stage(RuntimeObjects::Primitive(key))->uuid;
			}
			if (op == "cloneSpatial")
			{
				GameObject* source = Resolve(id);
				if (!source || source == Root() || !source->children.empty() || source->components.size() != 1)
					return nullptr;
				ComponentTransform* t = source->GetComponent<ComponentTransform>(TRANSFORM);
				if (!t)
					return nullptr;
				std::unique_ptr<GameObject> clone = std::make_unique<GameObject>(source->name);
				clone->active = source->active;
				clone->layer = source->layer;
				ComponentTransform* copy = clone->GetComponent<ComponentTransform>(TRANSFORM);
				copy->active = t->active;
				copy->localScale = t->localScale;
				copy->position = t->GetWorldMatrix().Transposed().TransformPos(float3::zero);
				Quat orientation = t->GetRotationAsQuat();
				for (GameObject* p = source->parent; p; p = p->parent)
				{
					ComponentTransform* basis = p->GetComponent<ComponentTransform>(TRANSFORM);
					if (!basis)
						break;
					orientation = basis->GetRotationAsQuat() * orientation;
				}
				copy->rotation = MathGeoLibUtilities::ToEulerDegrees(orientation.Normalized());
				clone->Init();
				return Stage(std::move(clone))->uuid;
			}
			if (op == "instantiate")
			{
				GameObject* source = id.empty() ? nullptr : Resolve(id);
				if (!id.empty() && (!source || source == Root()))
					throw std::runtime_error("Cannot clone this object.");
				nlohmann::ordered_json entries = Json::array();
				Stage(RuntimeObjects::Spawn(source, key, value, entries));
				return {{"id", created.back()->uuid}, {"entries", std::move(entries)}};
			}
			if (op == "cancelSpawn")
			{
				for (std::unique_ptr<GameObject>& node : created)
				{
					if (node->uuid == id)
						UnregisterTree(node.get());
				}
				std::erase_if(created, [&](std::unique_ptr<GameObject>& node)
				{
					return node->uuid == id;
				});
				std::erase_if(parents, [&](std::pair<std::string, std::string>& pair)
				{
					return pair.first == id;
				});
				return true;
			}
			if (op == "create")
			{
				return Stage(std::make_unique<GameObject>(key))->uuid;
			}
			if (op == "find")
			{
				if (firstByName.empty())
				{
					Visit(Root(), [](GameObject* node)
					{
						firstByName.try_emplace(node->name, node);
					});
				}
				std::unordered_map<std::string, GameObject*>::iterator it = firstByName.find(key);
				return it == firstByName.end() ? "" : it->second->uuid;
			}
			CameraProperties* cams = CameraProperties::Instance();
			if (op == "mainCamera")
			{
				ComponentCamera* c = cams->Main();
				if (!c)
					return nullptr;
				return Json::array({c->owner->uuid, c->uuid});
			}
			if (op == "camera" && id.empty())
				return cams->Main() ? cams->Main()->owner->uuid : "";
			GameObject* o = Resolve(id);
			if (op == "exists")
				return o != nullptr;
			if (!o)
				throw std::runtime_error("Stale object " + id);
			if (op == "timeline")
			{
				ComponentDirector* director = o->GetComponent<ComponentDirector>(DIRECTOR);
				if (!director)
					throw std::runtime_error("Director required");
				return director->Command(key, value);
			}
			if (op == "emit" || op == "particle")
			{
				ComponentParticleEmitter* emitter = o->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER);
				if (!emitter)
					throw std::runtime_error("Particle Emitter required");
				if (op == "particle" && (key == "own" || key == "shared"))
					return RuntimeMaterials::ProcessParticle(emitter->materialSlot, key, value);
				if (op == "particle")
					return emitter->RenderSetting(key, value);
				emitter->Burst(value);
				return true;
			}
			if (op == "animation")
			{
				ComponentAnimator* animator = o->GetComponent<ComponentAnimator>(ANIMATOR);
				if (!animator)
					throw std::runtime_error("Animator required");
				return animator->Command(key, value);
			}
			if (op == "ui")
				return app->ui->Command(o, key, value);
			if (op == "subtree")
			{
				nlohmann::ordered_json ids = Json::array();
				Visit(o, [&](GameObject* node)
				{
					ids.push_back(node->uuid);
				});
				return ids;
			}
			if (op == "componentId" || op == "enabled" || op == "addComponent" || op == "removeComponent" || op == "mesh" || op == "attach" ||
				op == "detach")
			{
				return RuntimeObjects::ParseComponent(*o, op, key, value);
			}
			if (PhysicsCommands::Handles(op))
			{
				PhysicsCommands::Process(r, result, Root(), o);
				return result;
			}
			if (op == "eligible" || op == "activeHierarchy")
			{
				for (GameObject* p = o; p; p = p->parent)
				{
					if (!p->active)
						return false;
				}
				if (op == "activeHierarchy")
					return true;
				Component* c = o->GetComponent(SCRIPT);
				return c && c->active;
			}
			if (op == "destroy")
			{
				if (o == Root())
					throw std::runtime_error("Cannot destroy the scene root");
				destroyed.push_back(id);
				return true;
			}
			if (op == "name")
			{
				if (set)
				{
					o->name = value.get<std::string>();
					firstByName.clear();
				}
				return o->name;
			}
			if (op == "active")
			{
				if (set)
					o->active = value;
				return o->active;
			}
			if (op == "parent")
			{
				if (set)
				{
					GameObject* p = value == "" ? Root() : Resolve(value);
					if (!p || o == Root())
						throw std::runtime_error("Invalid parent");
					for (GameObject* a = p; a; a = a->parent)
					{
						if (a == o)
							throw std::runtime_error("Cyclic parent");
					}
					parents.emplace_back(id, p->uuid);
				}
				return o->parent ? o->parent->uuid : "";
			}
			if (op == "children")
			{
				Json ids = Json::array();
				for (GameObject* c : o->children)
				{
					ids.push_back(c->uuid);
				}
				return ids;
			}
			if (op == "camera" || op == "fov")
			{
				ComponentCamera* c = o->GetComponent<ComponentCamera>(CAMERA);
				if (!c)
					throw std::runtime_error("Camera required");
				if (op == "camera")
				{
					c->MakeMain();
					return id;
				}
				if (set)
					c->ApplySettings({{"fov", std::clamp(value.get<float>(), 1.f, 179.f)}});
				return c->camera.options.fov;
			}
			if (op == "material")
			{
				ComponentMeshRenderer* c = o->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				if (!c)
					throw std::runtime_error("MeshRenderer required");
				// A private copy would change the authored scene.
				if (editFields && key == "own")
					throw std::runtime_error("Use SharedMaterial during Edit gizmo callbacks");
				return RuntimeMaterials::ProcessRenderer(*c, key, value);
			}
			if (op == "light")
			{
				ComponentLight* c = o->GetComponent<ComponentLight>(LIGHT);
				if (!c)
					throw std::runtime_error("Light required");
				if (set)
					c->settings.Set(key, value);
				return c->settings.Save().at(key);
			}
			if (ComponentTransform* t = o->GetComponent<ComponentTransform>(TRANSFORM))
				return Transform(*t, op, value);
			throw std::runtime_error("Transform required");
		}
	}

	namespace
	{
		const uint8_t* Dispatch(const uint8_t* data, int length, int* size) noexcept
		{
			thread_local std::vector<uint8_t> result;
			try
			{
				nlohmann::ordered_json request = Json::from_msgpack(data, data + length);
				nlohmann::ordered_json reply = Process(request);
				result = Json::to_msgpack(reply);
			}
			catch (const std::exception& e)
			{
				result = Json::to_msgpack(Json{{"error", e.what()}});
			}
			*size = int(result.size());
			return result.data();
		}

		uint64_t Lookup(const char* id, int length) noexcept
		{
			try
			{
				std::unordered_map<std::string, uint64_t>::iterator it = handles.find(std::string(id, length));
				return it == handles.end() ? 0 : it->second;
			}
			catch (...)
			{
				return 0;
			}
		}
		int Alive(uint64_t handle)
		{
			return ObjectFor(handle) != nullptr;
		}
		void Eligibility(const uint64_t* ids, uint8_t* flags, int count)
		{
			for (int i = 0; i < count; ++i)
			{
				flags[i] = Eligible(ObjectFor(ids[i]));
			}
		}

		int Pose(uint64_t handle, int field, int write, float* values)
		{
			GameObject* node = ObjectFor(handle);
			ComponentTransform* t = node ? node->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			if (!t || editFields)
				return 0;
			if (write)
				Physics::Invalidate();
			auto vec = [&](float3& v)
			{
				if (write)
					v = {values[0], values[1], values[2]};
				else
				{
					values[0] = v.x;
					values[1] = v.y;
					values[2] = v.z;
				}
			};
			ComponentTransform* parent = node->parent ? node->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			switch (field)
			{
				case 0:
					vec(t->position);
					break;
				case 1:
					vec(t->rotation);
					break;
				case 2:
					vec(t->localScale);
					break;
				case 3:
				{
					if (!parent)
					{
						vec(t->position);
						break;
					}
					float4x4 m = parent->GetWorldMatrix().Transposed();
					if (write)
					{
						if (fabsf(m.Determinant3()) < 1e-8f)
							return -1;
						t->position = m.Inverted().TransformPos(float3(values[0], values[1], values[2]));
					}
					else
					{
						float3 pos = m.TransformPos(t->position);
						vec(pos);
					}
					break;
				}
				case 4:
				case 5:
				{
					Quat basis = Quat::identity;
					if (field == 5)
					{
						for (ComponentTransform* p = parent; p;
							p = p->owner->parent ? p->owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr)
						{
							basis = p->GetRotationAsQuat() * basis;
						}
					}
					if (write)
					{
						Quat q(values[0], values[1], values[2], values[3]);
						if (q.LengthSq() < 1e-10f)
							return -2;
						t->rotation = MathGeoLibUtilities::ToEulerDegrees(basis.Inverted() * q.Normalized());
					}
					else
					{
						Quat q = basis * t->GetRotationAsQuat();
						values[0] = q.x;
						values[1] = q.y;
						values[2] = q.z;
						values[3] = q.w;
					}
					break;
				}
				case 6:
				{
					float4x4 m = t->GetWorldMatrix().Transposed();
					std::memcpy(values, m.v, 16 * sizeof(float));
					break;
				}
				default:
					return 0;
			}
			return 1;
		}

		template<class Query> int Cast(const Query* query, const RayResult** results) noexcept
		{
			try
			{
				return Physics::Cast(Root(), *query, results);
			}
			catch (...)
			{
				return -1;
			}
		}

		int Body(uint64_t handle, int action, float* values) noexcept
		{
			try
			{
				GameObject* node = ObjectFor(handle);
				return node && !editFields ? Physics::Control(Root(), node, BodyAction(action), values) : 0;
			}
			catch (...)
			{
				return 0;
			}
		}

		int Simulate(int impulses, StepResult* result) noexcept
		{
			try
			{
				*result = Physics::Simulate(Root(), impulses != 0);
				return 1;
			}
			catch (const std::exception& error)
			{
				LOG(LOG_TYPE::ERRO, "Physics step failed: %s", error.what());
				return 0;
			}
		}

		void Interpolate() noexcept
		{
			Physics::Interpolate(Root());
		}

		int Project(uint64_t handle, const char* token, int length, float* point)
		{
			return PlayerAPI::Project(*app, ObjectFor(handle), token, length, point);
		}

		bool UpdateFrame(bool gizmos)
		{
			firstByName.clear();
			Physics::Invalidate();
			Frame f{};
			const WorldTime& world = WorldTime::Get();
			if (!gizmos)
				f.steps = Physics::BeginFrame(Root());
			f.gameElapsed = GameTime::GetElapsed();
			f.gameDelta = GameTime::GetDeltaTime();
			f.frame = GameTime::GetFrameCount();
			f.worldElapsed = world.elapsed;
			f.worldDelta = float(world.delta);
			f.worldFrame = world.frameCount;
			f.fixedStepCount = world.fixedStepCount;
			f.droppedTime = world.droppedTime;
			f.gameGizmos = gizmos;
			PlayerAPI::ScreenSize(*app, f.width, f.height);
			static_assert(SDL_SCANCODE_COUNT == 512);
			if (syntheticInput)
			{
				ReadSyntheticInput(f.keys, f.mouse, f.wheel);
			}
			else if (app->game || (gameFocused && ImGui::GetCurrentContext() && !ImGui::GetIO().WantTextInput))
			{
				for (int i = 1; i < SDL_SCANCODE_COUNT; ++i)
				{
					f.keys[i] = uint8_t(app->input->GetGameKey(i));
				}
				for (int i = 1; i <= MAX_MOUSE_BUTTONS; ++i)
				{
					f.mouse[i] = uint8_t(app->input->GetMouseButton(i));
				}
				f.wheel = app->input->GetMouseZ();
			}
			if (!gizmos)
			{
				float x = -1, y = -1;
				PlayerAPI::UIPointer(*app, x, y);
				int uiWidth = f.width, uiHeight = f.height;
				app->ui->MatchTarget(uiWidth, uiHeight, x, y);
				app->ui->Frame(Root(), uiWidth, uiHeight, CameraProperties::Instance()->gameView);
				app->ui->Input(f.keys, f.mouse, f.wheel, x, y);
				if (app->ui->consumeKeys)
					std::fill(std::begin(f.keys), std::end(f.keys), 0);
				for (int i = 1; i <= MAX_MOUSE_BUTTONS; ++i)
				{
					if (app->ui->ConsumesMouse(i))
						f.mouse[i] = 0;
				}
				if (app->ui->ConsumesWheel())
					f.wheel = 0;
			}
			if (consumedLeft)
				f.mouse[SDL_BUTTON_LEFT] = 0;
			return RunFrame(f);
		}
	}
	const Api api{Dispatch, Lookup, Alive, Eligibility, Pose, Cast<RayQuery>, Project, Cast<ShapeQuery>, Body, Simulate, Interpolate};

	GameObject* Find(GameObject* root, const std::string& id)
	{
		return root ? root->FindById(id) : nullptr;
	}
	Json Snapshot(GameObject* o)
	{
		std::vector<Json> objects;
		MeshImporter::SaveGameObjects(o, objects);
		return objects;
	}
	bool Running()
	{
		return app != nullptr && !editFields;
	}

	size_t ErrorCount()
	{
		return errorCount;
	}

	void ClosePreview()
	{
		if (previewAssembly.empty())
			return;
		previewAssembly.clear();
		previewEntries.clear();
		Invoke({{"op", "closePreview"}});
	}

	void DrawGizmos(
		Application& instance, const std::string& assembly, const std::string& selected, const GizmoFields& save, const Json& filters)
	{
		Json request = {{"op", "gizmos"}, {"selected", selected}, {"filters", filters}};
		if (instance.scene->Playing())
		{
			if (Running())
				Invoke(request);
			return;
		}
		if (assembly.empty())
		{
			ClosePreview();
			return;
		}
		Json entries = Json::array();
		Visit(Root(), [&](GameObject* o)
		{
			SceneProperties* props = SceneProperties::Instance();
			if (props->hidden && props->hidden(o))
				return;
			if (ComponentScript* c = o->GetComponent<ComponentScript>(SCRIPT))
			{
				for (ScriptEntry& e : c->entries)
				{
					Json data = e;
					data["object"] = o->uuid;
					entries.push_back(std::move(data));
				}
			}
		});
		if (entries.empty())
		{
			ClosePreview();
			return;
		}
		request["path"] = std::filesystem::absolute(assembly).generic_string();
		if (previewAssembly != assembly || previewEntries != entries)
		{
			previewAssembly = assembly;
			previewEntries = std::move(entries);
			request["entries"] = previewEntries;
		}
		thread = std::this_thread::get_id();
		app = &instance;
		firstByName.clear();
		Physics::Invalidate();
		editFields = &save;
		try
		{
			Invoke(request);
		}
		catch (...)
		{
			editFields = nullptr;
			app = nullptr;
			ClosePreview();
			throw;
		}
		editFields = nullptr;
		firstByName.clear();
		app = nullptr;
	}
	void Start(Application& instance, const std::filesystem::path& assembly)
	{
		ClosePreview();
		errorCount = 0;
		messages = Json::array();
		Physics::Clear();
		Physics::Configure(PlayerAPI::GetSettings());
		if (assembly.empty())
			return;
		app = &instance;
		thread = std::this_thread::get_id();
		Invoke({{"op", "start"}, {"editor", instance.game == nullptr}, {"path", std::filesystem::absolute(assembly).generic_string()}});
	}
	void RegisterUI(GameObject* node)
	{
		if (!app || !node || handles.contains(node->uuid))
			return;
		while (node->parent && node->parent != Root() && !handles.contains(node->parent->uuid))
			node = node->parent;
		RegisterTree(node);
	}
	void Bind()
	{
		firstByName.clear();
		if (app)
			RegisterTree(Root());
		Json entries = Json::array();
		Visit(Root(), [&](GameObject* o)
		{
			if (ComponentScript* c = o->GetComponent<ComponentScript>(SCRIPT))
			{
				for (ScriptEntry& entry : c->entries)
				{
					Json data = entry;
					data["object"] = o->uuid;
					entries.push_back(data);
				}
			}
		});
		if (app)
			nextGameGizmos = gameGizmos = Invoke({{"op", "bind"}, {"entries", entries}}).at("gameGizmos");
		else if (!entries.empty())
			throw std::runtime_error("Missing GameScripts.dll");
	}
	bool HasGameGizmos()
	{
		return gameGizmos;
	}

	void ReadSyntheticInput(std::span<uint8_t> keys, std::span<uint8_t> mouse, float& wheel)
	{
		auto fill = [](const char* key, std::span<uint8_t> states)
		{
			if (!syntheticInput->contains(key))
				return;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& codeEntry : syntheticInput->at(key).items())
			{
				const std::string& code = codeEntry.key();
				const nlohmann::ordered_json& state = codeEntry.value();
				unsigned long index = std::strtoul(code.c_str(), nullptr, 10);
				if (index < states.size())
					states[index] = state.get<uint8_t>();
			}
		};
		fill("key", keys);
		fill("mouse", mouse);
		wheel = syntheticInput->value("wheel", 0.f);
	}

	void BeginGameFrame()
	{
		// A runtime attachment must not switch simulation phases halfway through a frame.
		if (gameGizmos && !nextGameGizmos)
		{
			Gizmos::ClearGame();
			pausedDrawings.clear();
		}
		gameGizmos = nextGameGizmos;
		if (!consumedLeft)
			return;
		KEY_STATE state = app->input->GetMouseButton(SDL_BUTTON_LEFT);
		if (state == KEY_IDLE || state == KEY_DOWN)
			consumedLeft = false;
	}

	void DrawGameGizmos(Camera& camera, float x, float y, float width, float height, bool hovered)
	{
		if (!gameGizmos)
			return;
		bool paused = GameTime::IsPaused();
		float2 target = camera.renderer ? camera.renderer->size : float2(width, height);
		if (target.x <= 0 || target.y <= 0 || width <= 0 || height <= 0)
			return;
		Camera presented;
		CameraRect area = camera.Presented(presented, int(target.x), int(target.y));
		float2 origin(x + width * area.x / target.x, y + height * area.y / target.y);
		float2 size(width * area.width / target.x, height * area.height / target.y);
		hovered = hovered && ImGui::IsMouseHoveringRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, false);
		Gizmos::Begin(presented, origin, size, hovered, true, paused);
		if (paused)
		{
			for (nlohmann::ordered_json& command : pausedDrawings)
			{
				Gizmos::Detail::Command(command);
			}
		}
		else
		{
			pausedDrawings.clear();
			UpdateFrame(true);
		}
		Gizmos::End();
	}

	void Leave()
	{
		ending = true;
		if (app)
			Invoke({{"op", "leave"}});
		Discard();
		ending = false;
	}
	void Stop()
	{
		ending = true;
		if (app)
		{
			try
			{
				Invoke({{"op", "stop"}});
				if (Invoke({{"op", "check"}}).at("alive"))
				{
					LOG(LOG_TYPE::ATTENTION, "GameScripts context still referenced. Check static subscriptions and threads.");
					messages.push_back({{"op", "leak"}});
				}
			}
			catch (const std::exception& e)
			{
				LOG(LOG_TYPE::ERRO, "%s", e.what());
			}
		}
		Discard();
		RuntimeMaterials::Reset();
		PlayerAPI::Reset();
		// Scripts change gravity and layer collisions for one session only.
		Physics::Configure(PlayerAPI::GetSettings());
		app = nullptr;
		ending = false;
	}
	void SpawnEffect(const std::string& prefab, const float4x4& world)
	{
		if (prefab.empty())
			return;
		nlohmann::ordered_json entries = Json::array();
		std::unique_ptr<GameObject> object = RuntimeObjects::Spawn(nullptr, prefab, Json::object(), entries);
		if (ComponentTransform* t = object->GetComponent<ComponentTransform>(TRANSFORM))
			t->SetWorldMatrix(world);
		if (app)
		{
			Stage(std::move(object));
			if (!entries.empty())
				Invoke({{"op", "bind"}, {"entries", entries}});
		}
		else
			Root()->AddChildren(object.release());
	}

	void Step(ModuleAudio& audio)
	{
		if (!GameTime::ConsumeFrame())
			return;
		ComponentDirector::Step(Root(), audio);
		if (!app)
		{
			// Scenes without scripts still simulate.
			Physics::Invalidate();
			const int steps = Physics::BeginFrame(Root());
			for (int i = 0; i < steps; ++i)
			{
				Physics::Simulate(Root(), false);
			}
			Physics::Interpolate(Root());
			return;
		}
		PlayerAPI::BeginFrame();
		nextGameGizmos = UpdateFrame(false);
		Commit();
	}
}

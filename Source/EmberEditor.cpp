#include "ModuleEditor.h"
#include "Application.h"
#include "WindowAIChat.h"
#include "EmberMedia.h"
#include "WindowCodeEditor.h"
#include "JsonDocument.h"
#include "WindowConsole.h"
#include "WindowLibrary.h"
#include "WindowProjectSettings.h"
#include "Loggs.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "ModuleFileSystem.h"
#include "ModuleRenderer3D.h"
#include "ModuleResources.h"
#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "ComponentMaterial.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Gizmos/Gizmos.h"
#include "Material.h"
#include "MeshImporter.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "ShaderManager.h"
#include "ShaderUniform.h"
#include "BaseShaders.h"
#include "ProjectFolder.h"
#include "ProjectCatalog.h"
#include <algorithm>
#include <cmath>
#include "ProjectHistory.h"

using Ember::Json;
namespace fs = std::filesystem;

namespace
{
    void require(bool ok, const char* message)
    {
        if (!ok) throw Ember::EditorIssue(message);
    }

    Json checked(const Authoring::Result& result)
    {
        if (!result.ok) throw std::runtime_error(result.message());
        return result.data;
    }

    std::string field(const Json& args, const char* key)
    {
        auto value = args.at(key).get<std::string>();
        require(!value.empty() && value.find_first_of("\r\n\0", 0, 3) == value.npos, "Expected a non-empty single line.");
        return value;
    }

    // Reject drive paths, alternate streams, traversal, junctions and links before any project I/O.
    fs::path projectPath(const std::string& value, bool scene = false)
    {
        require(value.starts_with(scene ? "Project/Scenes/" : "Assets/") &&
            value.find_first_of("\\:\0", 0, 3) == value.npos && !value.contains("//"), "Invalid project path.");
        auto path = Projects::fromUtf8(value);
        fs::path current;
        for (auto& part : path) {
            require(LibraryFiles::ValidName(Projects::utf8(part)), "Invalid project path component.");
            current /= part;
            auto attr = GetFileAttributesW(current.c_str());
            require(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT), "Linked paths are not supported.");
        }
        if (scene) require(path.extension() == ".sc", "Expected a .sc file in Project/Scenes.");
        else require(_wcsicmp(path.extension().c_str(), L".meta") != 0, "Asset metadata is managed by the editor.");
        return path;
    }

    float3 vector3(const Json& args, const char* name, float3 fallback)
    {
        if (!args.contains(name)) return fallback;
        const auto& value = args.at(name);
        require(value.is_array() && value.size() == 3, "Expected three coordinates.");
        float3 v(value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>());
        require(v.IsFinite(), "Expected finite coordinates.");
        return v;
    }

    Json xyz(float3 v) { return Json::array({v.x, v.y, v.z}); }

    GameObject* object(GameObject* root, const std::string& id)
    {
        if (auto* found = Scripts::find(root, id)) return found;
        GameObject* match = nullptr;
        auto visit = [&](auto& self, GameObject* node) -> void {
            if (node->name == id) {
                require(!match, "Ambiguous object name. Use the UUID from hierarchy.");
                match = node;
            }
            for (auto child : node->children) self(self, child);
        };
        visit(visit, root);
        require(match, "Unknown object. Use hierarchy to look up its UUID.");
        return match;
    }

    CO_TYPE component(const Json& args)
    {
        auto name = field(args, "component");
        if (name == "transform") return TRANSFORM;
        if (name == "mesh") return MESH_RENDERER;
        if (name == "material") return MATERIAL;
        if (name == "camera") return CAMERA;
        throw std::runtime_error("Expected transform, mesh, material or camera.");
    }

    Json hierarchy(GameObject* root, const std::string& selected)
    {
        Json nodes = Json::array();
        auto visit = [&](auto& self, GameObject* o) -> void {
            nodes.push_back({{"id",o->uuid},{"name",o->name},{"parent",o->parent ? o->parent->uuid : ""},
                             {"active",o->active},{"selected",o->uuid==selected}});
            for (auto child : o->children) self(self, child);
        };
        visit(visit, root);
        return nodes;
    }

    Json editMaterial(GameObject* go, const Ember::Step& step)
    {
        auto& args = step.args;
        auto* pool = ResourceProperties::Instance();
        auto* cm = go->GetComponent<ComponentMaterial>(MATERIAL);
        if (step.action == "bind_asset") {
            auto id = field(args, "asset");
            auto kind = field(args, "component");
            if (kind == "mesh") {
                auto* renderer = go->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
                require(renderer && pool->Find<ResourceMesh>(id.c_str()), "Select a mesh resource and a Mesh Renderer.");
                renderer->AssignMesh(id);
            } else if (kind == "material") {
                auto* selected = pool->Find<ResourceMaterial>(id.c_str());
                require(cm && selected, "Select a material resource and a Material component.");
                if (cm->material && cm->material->uuid == id) return "Already assigned";
                auto previous = cm->material ? pool->Find<ResourceMaterial>(cm->material->uuid.c_str()) : nullptr;
                if (selected->GetMaterial()) selected->SetMaterialToComponent(cm);
                else selected->ImportFromProject(cm);
                if (previous) previous->RemoveMaterialFromComponent(cm);
                require(cm->material, "Material could not be loaded.");
            } else {
                auto* shader = pool->Find<ResourceShader>(id.c_str());
                require(kind == "shader" && shader && cm && cm->material, "Select a shader and a bound material.");
                auto* current = cm->material->GetShader();
                if (current && current->uuid == id) return "Already assigned";
                if (current)
                    if (auto* old = pool->Find<ResourceShader>(current->uuid.c_str())) old->RemoveShaderFromMat(cm->material);
                shader->SetShaderToMat(cm->material);
            }
            return "Assigned";
        }
        require(cm && cm->material, "No material is assigned.");
        auto* mat = cm->material;
        Json values = Json::object();
        const auto key = args.value("uniform", "");
        for (auto* u : mat->uniforms) {
            if (!u || !u->value || u->name == "Model" || u->name == "View" || u->name == "Projection") continue;
            if (u->name == key && args.contains("value")) {
                const auto& v = args.at("value");
                switch (u->type) {
                case Graphics::Float: *static_cast<float*>(u->value) = v.get<float>(); break;
                case Graphics::Double: *static_cast<double*>(u->value) = v.get<double>(); break;
                case Graphics::Bool: *static_cast<bool*>(u->value) = v.get<bool>(); break;
                case Graphics::Int: *static_cast<int*>(u->value) = v.get<int>(); break;
                case Graphics::UInt: *static_cast<unsigned*>(u->value) = v.get<unsigned>(); break;
                case Graphics::Vec2: *static_cast<float2*>(u->value) = float2(v.at(0),v.at(1)); break;
                case Graphics::Vec3: *static_cast<float3*>(u->value) = vector3(args,"value",float3::zero); break;
                case Graphics::Vec4: *static_cast<float4*>(u->value) = float4(v.at(0),v.at(1),v.at(2),v.at(3)); break;
                default: throw std::runtime_error("This uniform is not editable.");
                }
            }
            values[u->name] = u->GetJSON().at("Value");
        }
        require(key.empty() || values.contains(key), "Unknown material uniform.");
        if (args.value("save",false)) {
            auto* resource = pool->Find<ResourceMaterial>(mat->uuid.c_str());
            require(resource, "Missing shared material.");
            projectPath(resource->GetAssetsFile());
            mat->Save(resource->GetAssetsFile());
            mat->Save(resource->GetProjectFile());
        }
        return values;
    }

    Json sceneAction(ModuleScene& scene, const Ember::Step& step, std::string& selected, std::shared_ptr<Camera>& view)
    {
        using Authoring::Control;
        auto& project = Authoring::project();
        auto& a = step.args;
        auto& op = step.action;
        auto* root = scene.Authored();
        if (op == "game_state") return {{"playing",scene.Playing()},{"paused",GameTime::IsPaused()},
            {"frame",GameTime::GetFrameCount()},{"time",GameTime::GetGameTimeSinceStart()},{"scene",scene.CurrentPath()}};
        if (op == "play") return checked(project.control(scene, Control::Play));
        if (op == "pause") return checked(project.control(scene, Control::Pause));
        if (op == "stop") return checked(project.control(scene, Control::Stop));
        if (op == "resume") return checked(project.control(scene, Control::Resume));
        if (op == "tick") return checked(project.control(scene, Control::Tick));
        if (op == "hierarchy") return hierarchy(root,selected);
        if (op == "scene_camera") {
            if (!view) {
                view = std::make_shared<Camera>();
                auto& source = CameraProperties::Instance()->editorCamera;
                view->frustum = source.frustum;
                view->Reference = source.Reference;
            }
            auto& cam = *view;
            const auto pos = vector3(a,"position",cam.frustum.pos);
            if (a.contains("target")) {
                auto target = vector3(a,"target",cam.Reference);
                require((target-pos).Cross(float3::unitY).LengthSq() > 1e-8f, "Choose a nonvertical camera direction.");
                cam.Move(pos);
                cam.Reference = target;
                cam.LookAt(target);
            } else cam.Move(pos);
            return {{"position",xyz(pos)},{"direction",xyz(cam.frustum.front)}};
        }
        if (op == "inspect") {
            auto* o = object(root, field(a,"object"));
            return o->Save();
        }
        if (op == "select_object") {
            auto* o = object(root, field(a,"object"));
            selected = o->uuid;
            return o->uuid;
        }
        require(!scene.Playing(), "Stop Play before editing the scene.");
        if (op == "new_scene") { scene.NewScene(); return "Created"; }
        if (op == "save_scene" || op == "open_scene") {
            auto path = op == "save_scene" ? a.value("path",scene.CurrentPath()) : field(a,"path");
            projectPath(path,true);
            return checked(project.sceneFile(scene,path,op=="save_scene"));
        }
        if (op == "create_object" || op == "place_model") {
            auto* parent = a.contains("parent") ? object(root,field(a,"parent")) : root;
            std::unique_ptr<GameObject> child;
            if (op == "place_model") {
                const auto path = field(a,"path");
                projectPath(path);
                auto name = a.value("name","");
                for (auto& [id,resource] : ResourceProperties::Instance()->resources) {
                    auto* model = dynamic_cast<ResourceModel*>(resource);
                    if (model && model->GetAssetsFile() == path) {
                        child.reset(MeshImporter::ImportFromProject(model));
                        break;
                    }
                }
                require(bool(child), "Model is unavailable. Check its asset path and import status.");
                if (!name.empty()) child->name = name;
            } else {
                auto kind = a.value("kind","spatial");
                require(kind=="empty" || kind=="spatial" || kind=="camera" || kind=="mesh", "Unknown node kind.");
                child = std::make_unique<GameObject>(field(a,"name"),kind!="empty");
                if (kind=="camera") child->CreateComponent(CAMERA);
                if (kind=="mesh") { child->CreateComponent(MESH_RENDERER); child->CreateComponent(MATERIAL); }
            }
            Json result = {{"id",child->uuid},{"name",child->name}};
            parent->AddChildren(child.release());
            return result;
        }
        if (op == "script_field") {
            auto instance = field(a,"instance"), key = field(a,"field");
            if (!a.contains("value")) return checked(project.resetField(scene,instance,key));
            return checked(project.setField(scene,instance,key,a.at("value")));
        }
        if (op == "script_enabled" || op == "remove_script") {
            using Authoring::Change;
            auto change = op == "remove_script" ? Change::Remove : a.at("enabled").get<bool>() ? Change::Enable : Change::Disable;
            return checked(project.change(scene,field(a,"instance"),change));
        }
        auto* o = object(root,field(a,"object"));
        require(o != root, "Choose an object other than the scene root.");
        if (op == "duplicate_object") return checked(project.duplicate(scene,o->uuid));
        if (op == "delete_object") { o->parent->RemoveChildren(o); delete o; return "Deleted"; }
        if (op == "rename_object") { o->name = field(a,"name"); return o->uuid; }
        if (op == "reparent_object") {
            auto* parent = object(root,field(a,"parent"));
            for (auto* p = parent; p; p = p->parent) require(p != o, "Cannot create a hierarchy cycle.");
            o->SetParent(parent);
            return o->uuid;
        }
        if (op == "transform") {
            auto* t = o->GetComponent<ComponentTransform>(TRANSFORM);
            require(t, "Add a Transform first.");
            const auto pos = vector3(a,"position",t->position), rot = vector3(a,"rotation",t->rotation),
                       scale = vector3(a,"scale",t->localScale);
            t->position = pos; t->rotation = rot; t->localScale = scale;
            return {{"position",xyz(pos)},{"rotation",xyz(rot)},{"scale",xyz(scale)}};
        }
        if (op == "set_active") {
            bool enabled = a.at("active").get<bool>();
            if (!a.contains("component")) o->active = enabled;
            else {
                auto* c = o->GetComponent(component(a));
                require(c, "Missing component.");
                c->active = enabled;
            }
            return enabled;
        }
        if (op == "add_component") {
            require(o->CreateComponent(component(a)), "This component already exists.");
            return "Added";
        }
        if (op == "remove_component") {
            auto type = component(a);
            require(o->GetComponent(type), "Missing component.");
            o->DeleteComponent(type);
            return "Removed";
        }
        if (op == "camera") {
            auto* c = o->GetComponent<ComponentCamera>(CAMERA);
            require(c, "Missing camera.");
            auto& f = c->camera.frustum;
            auto angle = a.value("fov",math::RadToDeg(f.verticalFov));
            auto zNear = a.value("near",f.nearPlaneDistance), zFar = a.value("far",f.farPlaneDistance);
            require(angle > 0 && angle < 180 && zNear > 0 && zFar > zNear && std::isfinite(zFar), "Invalid camera parameters.");
            const auto ratio = f.AspectRatio();
            f.nearPlaneDistance = zNear;
            f.farPlaneDistance = zFar;
            f.verticalFov = math::DegToRad(angle);
            c->camera.SetAspectRatio(ratio);
            return {{"fov",angle},{"near",zNear},{"far",zFar}};
        }
        if (op == "attach_script") return checked(project.attach(scene,o->uuid,field(a,"type")));
        if (op == "material" || op == "bind_asset") return editMaterial(o,step);
        throw std::runtime_error("Unsupported scene operation.");
    }
}

// Editor-thread adapter. No command accepts a widget ID, arbitrary file operation or shell command.
struct EmberEditor
{
    ModuleEditor& editor;
    WindowCodeEditor& code;
    WindowLibrary& library;
    WindowConsole& console;
    ModuleScene& scene;
    ModuleResources& resources;
    Authoring::Project& project = Authoring::project();

    WindowCodeEditor::Tab& document(const std::string& path) const
    {
        const bool hidden = !code.tabs.contains(path);
        auto& tab = code.DocumentTab(path);
        if (hidden) tab.background = true;
        return tab;
    }

    // A changed buffer is only ours while the exact edit made by this request is still present.
    std::string draft(const std::string& path) const
    {
        if (auto it=project.buffers().find(path); it!=project.buffers().end())
            return it->second.id+"#"+std::to_string(it->second.revision);
        if (auto it=code.tabs.find(path); it!=code.tabs.end()) return it->second.Text();
        return {};
    }

    std::optional<size_t> revision(const Ember::Step& step) const
    {
        if (step.action=="publish_scripts") return project.version();
        auto path=field(step.args,"path");
        if (auto it=project.buffers().find(path);it!=project.buffers().end()) return it->second.revision;
        if (code.tabs.contains(path)) return std::hash<std::string>{}(draft(path));
        return std::nullopt;
    }

    void ownership(Ember::Conversation& chat, Ember::Step& step, const Json* result) const
    {
        auto& task=chat.access;
        auto& op=step.action;
        auto& a=step.args;
        auto ours=[&](const std::string& path) {
            auto it=task.drafts.find(path);
            return it!=task.drafts.end() && it->second==draft(path);
        };
        if (op=="edit_code" || op=="save_code" || op=="create_script") {
            auto path=field(a,"path");
            if (result) {
                if (op=="save_code" || step.protection=="changes") task.drafts.erase(path);
                else task.drafts[path]=draft(path);
                return;
            }
            if (op=="create_script") return;
            const auto buffer=project.buffers().find(path);
            const bool script=buffer!=project.buffers().end();
            const bool dirty=script ? buffer->second.dirty() : code.tabs.contains(path) && code.tabs.at(path).fileDirty;
            if (dirty && (!ours(path) || (script && buffer->second.conflict))) step.protection="changes";
            if (op=="edit_code") return;
            if (!script) step.rule=Ember::documentFile(path) ? "document" : "shader";
            if (Ember::extension(path)==".json") step.invalidJson=!JsonDocument::Validate(document(path).Text()).empty();
            return;
        }
        if (op=="create_json" && !result)
            step.invalidJson=!JsonDocument::Validate(a.value("text",JsonDocument::EmptyObject)).empty();
        if (op=="compile" && a.contains("path") && !field(a,"path").ends_with(".cs")) step.rule="shader";
        if (op=="publish_scripts" && !result) {
            step.reviewDetails.clear();
            for (auto& [path,doc]:project.buffers()) {
                const bool other=doc.dirty() && (doc.conflict || !ours(path));
                if (other) step.protection="changes";
                step.reviewDetails+=path+(other ? " (other unsaved changes)" : doc.dirty() ? " (task draft)" : "")+"\n";
            }
        }
        if (op=="build" && !result) {
            auto& settings=editor.projectSettings->settings;
            if (!settings.output.empty())
                step.destination=Projects::utf8(fs::weakly_canonical(fs::absolute(settings.output))/settings.game.product);
        }

        if (!(step.needs & (Ember::Access::Hierarchy|Ember::Access::Scene|Ember::Access::Inspector)) ||
            (step.needs & Ember::Access::Game) || op=="window" ||
            op=="hierarchy" || op=="inspect" || op=="select_object" || op=="scene_camera" ||
            op=="screenshot" || op=="show_screenshot" || op=="investigate") return;

        auto snapshot=Scripts::snapshot(scene.Authored());
        auto stamp=std::to_string(scene.generation)+"\n"+snapshot.dump();
        if (!result && task.scene!=stamp) {
            // A user or another task touched the scene. Drop cleanup rights conservatively.
            task.objects.clear();
            task.components.clear();
            task.scripts.clear();
            task.ownsSceneChanges=editor.history && editor.history->MatchesSavedScene(scene.generation,snapshot);
        }
        task.scene=std::move(stamp);
        if (result) {
            if (op=="save_scene") task.ownsSceneChanges=true;
            if (op=="new_scene" || op=="open_scene") task.scene.clear();
            if (op=="create_object" || op=="place_model" || op=="duplicate_object") {
                auto* created=object(scene.Authored(),result->at("id").get<std::string>());
                for (auto& row:Scripts::snapshot(created)) {
                    task.objects.insert(row.at("UUID").get<std::string>());
                    for (auto& c:row.at("Components")) {
                        if (c.contains("UUID")) task.components.insert(c.at("UUID").get<std::string>());
                        if (c.contains("Entries")) for (auto& entry:c.at("Entries"))
                            task.scripts.insert(entry.at("instanceId").get<std::string>());
                    }
                }
            }
            if (op=="attach_script") task.scripts.insert(result->at("instanceId").get<std::string>());
            if (op=="add_component") {
                auto* target=object(scene.Authored(),field(a,"object"));
                if (auto* added=target->GetComponent(component(a))) task.components.insert(added->uuid);
            }
            return;
        }
        if (op=="save_scene") {
            auto path=a.value("path",scene.CurrentPath());
            if (path!=scene.CurrentPath() && fs::exists(projectPath(path,true))) step.protection="overwrite";
            else if (!task.ownsSceneChanges) step.protection="changes";
        }
        if (op=="delete_object" || op=="remove_component") {
            auto* target=object(scene.Authored(),field(a,"object"));
            step.destination=target->uuid;
            if (op=="remove_component") {
                auto* item=target->GetComponent(component(a));
                if (!item || !task.components.contains(item->uuid)) return;
                // Keep components that other content may depend on under explicit review.
                if (target->GetComponent(SCRIPT) || (item->type==TRANSFORM &&
                    (target->HasChildren() || target->GetComponent(CAMERA) || target->GetComponent(MESH_RENDERER)))) return;
                for (auto& row:snapshot)
                    if (row.at("UUID")!=target->uuid && row.dump().contains(item->uuid)) return;
                step.rule="cleanup";
            } else {
                // A reparented pre-existing child or an outside reference requires review.
                std::set<std::string> ids;
                for (auto& row:Scripts::snapshot(target)) {
                    auto id=row.at("UUID").get<std::string>();
                    if (!task.objects.contains(id)) return;
                    ids.insert(id);
                    for (auto& c:row.at("Components")) {
                        if (c.contains("UUID")) ids.insert(c.at("UUID").get<std::string>());
                        if (c.contains("Entries")) for (auto& entry:c.at("Entries"))
                            ids.insert(entry.at("instanceId").get<std::string>());
                    }
                }
                for (auto& row:snapshot) {
                    if (ids.contains(row.at("UUID").get<std::string>())) continue;
                    auto text=row.dump();
                    for (auto& id:ids) if (text.contains(id)) return;
                }
                step.rule="cleanup";
            }
        }
        if (op=="remove_script" && task.scripts.contains(field(a,"instance"))) {
            const auto instance=field(a,"instance");
            for (auto& row:snapshot) for (auto& c:row.at("Components")) {
                if (!c.contains("Entries")) continue;
                const auto& entries=c.at("Entries");
                for (auto& entry:entries) {
                    if (entry.at("instanceId")==instance) {
                        if (entries.size()>1) return;
                    } else if (entry.dump().contains(instance)) return;
                }
            }
            step.rule="cleanup";
        }
    }

    std::string review(const Ember::Step& step) const
    {
        const auto& op = step.action;
        if (op=="delete_asset") return editor.history->Review(field(step.args,"path"));
        if (step.actor && op == "window")
            return std::string(step.args.at("open").get<bool>() ? "Open and focus " : "Close ") + field(step.args,"window") + "?";
        if (op == "create_json" || op == "save_code") {
            const auto path = field(step.args, "path");
            if (Ember::extension(path) == ".json") {
                projectPath(path);
                const auto text = op == "create_json" ? step.args.value("text", JsonDocument::EmptyObject)
                                                       : document(path).Text();
                const auto error = JsonDocument::Validate(text);
                if (!error.empty()) return "Invalid JSON in " + path + ". " + error + " Save anyway?";
                return op == "create_json" ? "Create this JSON document?" : "Save this JSON document?";
            }
            if (op == "create_json") throw std::runtime_error("Use a .json filename.");
            if (Ember::documentFile(path)) return "Save this document?";
            if (!field(step.args,"path").ends_with(".cs")) return "Save and compile this shader?";
            return "Save the current script, including any unsaved edits?";
        }
        if (op == "edit_code") {
            auto path = field(step.args,"path");
            if ((project.buffers().contains(path) && project.buffers().at(path).dirty()) ||
                (code.tabs.contains(path) && code.tabs.at(path).fileDirty))
                return "Replace the unsaved edits in this document?";
        }
        if (op == "bind_asset" && step.args.value("component","") == "shader")
            return "Load and compile this shader for the shared material?";
        if (op == "save_scene") {
            const auto path = step.args.value("path",scene.CurrentPath());
            if (path != scene.CurrentPath() && fs::exists(projectPath(path,true)))
                return "Overwrite this existing scene?";
            return "Save the current scene, including your unsaved edits?";
        }
        return {};
    }

    Json consoleAction(const Ember::Step& step) const
    {
        auto& a = step.args;
        if (step.action == "clear_logs") {
            console.anchor = console.caret = console.lastSize = 0;
            console.loggs->Delete();
            console.loggs = Loggs::Instance();
            return "Cleared";
        }
        if (step.action == "log_filter") {
            console.logError = a.value("error",console.logError);
            console.logAttention = a.value("warning",console.logAttention);
            console.logSuccess = a.value("success",console.logSuccess);
            console.logEngine = a.value("engine",console.logEngine);
            console.anchor = console.caret = 0;
            return "Updated";
        }
        Json lines = Json::array();
        auto search = a.value("search","");
        auto limit = std::clamp(a.value("limit",20),1,100);
        for (auto i = console.loggs->Size(); i && int(lines.size()) < limit; --i) {
            std::string text = console.loggs->GetString(i-1);
            if (!text.contains(search)) continue;
            // Do not export potential secret-bearing log lines.
            if (!Ember::sensitiveText(text)) lines.push_back({{"type",console.loggs->GetType(i-1)},{"text",text}});
        }
        return lines;
    }

    Json settings(const Ember::Step& step) const
    {
        auto& a = step.args;
        if (step.action == "configuration") {
            auto* render = RenderProperties::Instance();
            auto* time = Time::Instance();
            auto& theme = editor.eProps->colorMode;
            for (auto& [k,v] : a.items())
                require(k=="theme" || k=="vsync" || k=="fps" || k=="wireframe", "This setting is not available to Ember.");
            int mode = a.value("theme",int(theme)), fps = a.value("fps",time->frameCap);
            const bool vsync = a.value("vsync",render->vsync), wireframe = a.value("wireframe",render->wireframe);
            require(mode >= 0 && mode <= 3 && fps >= 1 && fps <= Time::maxFrameCap, "Invalid theme or frame limit.");
            theme = static_cast<COLORMODE>(mode);
            if (render->vsync != vsync) { render->vsync = vsync; render->ToggleVsync(); }
            render->wireframe = wireframe;
            if (a.contains("fps")) { time->frameCap = fps; time->capEnabled = true; }
            return {{"theme",mode},{"vsync",vsync},{"fps",fps},{"wireframe",wireframe}};
        }
        auto& page = *editor.projectSettings;
        require(page.loaded && !page.dirty && !page.pendingInput, "Finish the pending Project Settings edit first.");
        if (step.action == "build") throw std::runtime_error("Use the background build queue.");
        Json data = page.settings;
        if (!a.empty()) {
            for (auto& [k,v] : a.items()) {
                require(k=="game" || k=="symbols" || k=="include" || k=="disabledScenes", "Unsupported project setting.");
                if (k=="game") {
                    require(v.is_object(), "Expected game settings.");
                    for (auto& [name,value] : v.items()) require(data.at("game").contains(name), "Unknown game setting.");
                    data["game"].update(v);
                } else data[k] = v;
            }
            auto next = data.get<GameBuilder::Settings>();
            for (auto& path : next.game.scenes) projectPath(path,true);
            for (auto& path : next.disabledScenes) projectPath(path,true);
            auto check = next.game;
            if (check.scenes.empty()) check.scenes.push_back("");
            check.validate();
            editor.history->CheckSettings();
            GameBuilder::saveSettings(next);
            page.settings = std::move(next);
            page.selectedScene = -1;
        }
        data.erase("icon");
        data.erase("output");
        return data;
    }

    Json codeAction(const Ember::Step& step) const
    {
        auto& op = step.action;
        auto& a = step.args;
        if (op == "code_list") {
            auto search = a.value("search","");
            if (!search.empty()) return project.search(search);
            Json files = Json::array();
            for (auto& [path,d] : project.buffers())
                files.push_back({{"path",path},{"revision",d.revision},{"dirty",d.dirty()}});
            for (auto* shader : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
                if (shader->GetAssetsFile().starts_with("Assets/")) files.push_back({{"path",shader->GetAssetsFile()}});
            for (const auto& [id, resource] : library.resInstance->resources)
                if (resource && IsEditorDocument(resource->GetType()) &&
                    resource->GetAssetsFile().starts_with("Assets/"))
                    files.push_back({{"path",resource->GetAssetsFile()}});
            return files;
        }
        if (op == "code_api") {
            const auto api = project.api();
            const auto search = a.value("search","");
            Json hits = Json::array();
            for (auto& type : api.at("types"))
                if (type.dump().contains(search)) hits.push_back(type);
            return hits;
        }
        if (op == "diagnostics") return project.status();
        if (op == "compile" && !a.contains("path")) throw std::runtime_error("Use the isolated compilation queue.");
        const auto path = field(a,"path");
        const auto file = projectPath(path);
        if (op == "create_script") {
            const auto text = a.value("text","");
            require(file.extension()==".cs", "Expected a C# filename.");
            checked(project.create(path));
            project.deferPublication();
            if (!text.empty()) checked(project.edit(path,project.buffers().at(path).revision,text));
            folder(path);
            library.gridDirty = true;
        }
        if (file.extension() == ".cs") {
            require(project.buffers().contains(path), "Unknown C# document.");
            const auto& doc = project.buffers().at(path);
            if (op == "save_code") {
                project.deferPublication();
                return checked(project.save(path,doc.revision,false));
            }
            if (op == "edit_code") {
                auto result=checked(project.edit(path,a.at("revision").get<uint64_t>(),a.at("text").get<std::string>()));
                project.deferPublication();
                return result;
            }
            if (op == "compile") throw std::runtime_error("Use the isolated compilation queue.");
            auto offset = a.value("offset",size_t{});
            require(offset <= doc.text.size(), "Offset exceeds document length.");
            return {{"path",path},{"text",doc.text.substr(offset,12000)},{"size",doc.text.size()},
                    {"revision",doc.revision},{"dirty",doc.dirty()}};
        }
        const bool document = Ember::documentFile(path);
        require(document || file.extension()==".shader" || file.extension()==".lss", "Expected a script, shader, Markdown, TXT or JSON document.");
        ResourceShader* shader = nullptr;
        for (auto* resource : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
            if (resource->GetAssetsFile() == path) shader = resource;
        if (document) {
            require(op != "compile", "Documents are editor-only.");
            require(fs::is_regular_file(file), "Unknown document.");
            this->document(path);
        } else require(shader, "Unknown shader.");
        auto it = code.tabs.find(path);
        if (it == code.tabs.end()) {
            auto source = GameFiles::read(file);
            auto& tab = code.tabs.try_emplace(path,WindowCodeEditor::Tab::Kind::Shader).first->second;
            tab.background = true;
            tab.shaderId = shader->GetUUID();
            tab.editor.SetText(source);
            tab.savedText = tab.Text();
        }
        auto& tab = code.tabs.at(path);
        const auto text = tab.Text();
        const auto version = std::to_string(std::hash<std::string>{}(text));
        if (op == "edit_code") {
            require(a.at("revision") == version, "Document changed. Read it again.");
            tab.editor.ReplacePreservingView(a.at("text").get<std::string>());
            tab.fileDirty = tab.Text() != tab.savedText;
            if (tab.kind == WindowCodeEditor::Tab::Kind::Json) {
                tab.ValidateJson();
                return Json{{"edited",true},{"valid",tab.jsonError.empty()},{"error",tab.jsonError}};
            }
            return "Edited";
        }
        if (op == "save_code" || op == "compile") {
            if (document) {
                if (tab.kind == WindowCodeEditor::Tab::Kind::Json) {
                    tab.ValidateJson();
                    if (!tab.jsonError.empty())
                        require(step.state == Ember::Step::Approved && step.approval == review(step),
                            "Saving invalid JSON requires explicit approval.");
                }
                require(code.Save(path), "Cannot save document. Check the Console.");
                return "Saved";
            }
            TextEditor disk;
            disk.SetText(GameFiles::read(file));
            require(disk.GetText() == tab.savedText, "The shader changed on disk. Reload it in Code Editor first.");
            if (op == "save_code") {
                require(code.Save(path), "Could not save shader.");
                require(!tab.compilationError, "Shader saved but compilation failed.");
            } else {
                require(!tab.fileDirty,"Save the shader before compiling.");
                require(!ShaderManager::ImportToProject(shader),"Shader compilation failed.");
            }
            return "Compiled";
        }
        auto offset = a.value("offset",size_t{});
        require(offset <= text.size(),"Offset exceeds document length.");
        Json result = {{"path",path},{"text",text.substr(offset,12000)},{"size",text.size()},
                       {"revision",version},{"dirty",tab.fileDirty}};
        if (tab.kind == WindowCodeEditor::Tab::Kind::Json) {
            tab.ValidateJson();
            result["valid"] = tab.jsonError.empty();
            result["error"] = tab.jsonError;
        }
        return result;
    }

    ProjectFolder* folder(const std::string& path) const
    {
        auto* current = path.starts_with("Packages/") ? library.fsInstance->packagesFolder : library.fsInstance->rootFolder;
        require(current,"Folder unavailable.");
        const auto parent = path.substr(0,path.find_last_of('/'));
        while (current->path != parent) {
            ProjectManager::FolderSystemUpdate(current);
            auto it = std::ranges::find_if(current->children,[&](auto* child) {
                return LibraryFiles::Contains(child->path,parent);
            });
            require(it != current->children.end(), "Parent folder does not exist.");
            current = *it;
        }
        ProjectManager::FolderSystemUpdate(current);
        return current;
    }

    void bind(Ember::Vault& vault) const
    {
        vault.destination=[*this]{return library.currentFolder->ReadOnly()?std::string("Assets"):library.currentFolder->path;};
        vault.drag=[*this]{
            Ember::FileIds paths;
            for (auto& move:library.dragged) paths.push_back(move.source);
            return paths;
        };
        vault.transfer=[*this](auto& src,auto& target){return transfer(src,target);};
        vault.reveal=[*this](const std::string& path){
            library.NavigateTo(*folder(path));
            library.enabled=true;
            library.selected.insert(path);
            library.search=Projects::utf8(Projects::fromUtf8(path).filename());
            ImGui::SetWindowFocus(library.name.c_str());
        };
    }

    std::string identify(const std::string& path) const
    {
        for (auto& [file,doc]:project.buffers()) if (!_stricmp(path.c_str(),file.c_str())) return doc.id;
        for (auto& [id,res]:library.resInstance->resources)
            if (res && res->GetType()!=RESOURCE_TYPE::MESH && !_stricmp(res->GetAssetsFile().c_str(),path.c_str())) return id;
        return {};
    }

    std::string resolve(const std::string& id) const
    {
        for (auto& [file,doc]:project.buffers()) if (doc.id==id) return file;
        auto& pool=library.resInstance->resources;
        auto it=pool.find(id);
        return it!=pool.end() && it->second ? it->second->GetAssetsFile() : "";
    }

    std::string transfer(const fs::path& source,const std::string& path) const
    {
        require(!scene.Playing(),"Stop Play before importing.");
        auto dest=projectPath(path);
        auto meta=Projects::fromUtf8(path+".meta");
        auto* parent=folder(path);
        require(!parent->ReadOnly() && !parent->GetFile(path) && !fs::exists(dest) && !fs::exists(meta),
                "Choose an unused filename under Assets.");
        auto ext=Ember::extension(path);
        if (Ember::imageFile(path)) Ember::picture(source,128);
        if (Ember::modelFile(path)) { Ember::MeshPreview preview(source); }
        if (ext==".material" || ext==".mat")
            require(Json::parse(GameFiles::read(source),nullptr,false).is_object(),"Invalid material.");
        require(fs::copy_file(source,dest),"Could not copy the Vault file.");
        library.gridDirty=true;
        try {
            ProjectManager::FolderSystemUpdate(parent);
            if (ext==".cs") { checked(project.refresh()); project.deferPublication(); }
            else resources.FolderFileCheck(parent);
            auto id=identify(path);
            require(!id.empty() && Json::parse(GameFiles::read(meta)).at("UUID")==id,"Missing Library metadata.");
            if (ext!=".cs" && !Ember::documentFile(path)) {
                auto* item=library.resInstance->resources.at(id);
                auto cache=Projects::fromUtf8(item->GetProjectFile());
                require(!cache.empty() && fs::is_regular_file(cache) && fs::file_size(cache)>0,
                    "Import failed. Check the Console. The original remains in the Vault.");
                if (Ember::modelFile(path)) {
                    std::unique_ptr<GameObject> model(MeshImporter::ImportFromProject(static_cast<ResourceModel*>(item)));
                    require(bool(model),"The model did not import correctly.");
                }
                if (Ember::imageFile(path)) Ember::picture(cache,128);
            }
            return id;
        } catch (...) {
            std::error_code ec;
            if (auto* item=parent->GetFile(path)) {
                if (!item->resUuid.empty()) library.DeleteResource(item,parent);
                else { std::erase(parent->projectItem,item); delete item; }
            }
            fs::remove(dest,ec);
            fs::remove(meta,ec);
            if (ext==".cs") project.refresh();
            throw;
        }
    }

    Json assets(const Ember::Step& step) const
    {
        auto& a = step.args;
        auto& op = step.action;
        if (op == "assets") {
            auto term = a.value("search","");
            Json entries = Json::array();
            for (auto& asset : project.assets()) {
                if (asset.at("path").get<std::string>().contains(term)) entries.push_back(asset);
            }
            auto folders = [&](auto& self, ProjectFolder* dir) -> void {
                if (dir->path.contains(term)) entries.push_back({{"folder",dir->path}});
                for (auto* child : dir->children) self(self,child);
            };
            folders(folders,library.fsInstance->rootFolder);
            return entries;
        }
        require(!scene.Playing(), "Stop Play before changing project assets.");
        auto path = field(a,"path");
        auto file = projectPath(path);
        auto* parent = folder(path);
        if (op == "move_asset" || op == "delete_asset") {
            auto* item = parent->GetFile(path);
            require(item && fs::is_regular_file(file), "Select an existing asset file.");
            if (op == "move_asset") {
                auto dest = field(a,"to");
                auto target = projectPath(dest);
                auto error = library.ApplyMoves({{parent,path,folder(dest),Projects::utf8(target.filename())}},true);
                if (!error.empty()) throw std::runtime_error(error);
                return dest;
            }
            if (step.actor) require(step.state==Ember::Step::Approved &&
                step.approval==editor.history->Review(path),"Review changed references before deleting.");
            editor.history->Delete(path);
            return "Moved to Pending Deletions";
        }
        require(!fs::exists(file) && !fs::exists(Projects::fromUtf8(path+".meta")), "Choose an unused path.");
        if (op == "create_folder") require(fs::create_directory(file), "Could not create folder.");
        else if (op == "import_asset") {
            auto source = Projects::fromUtf8(field(a,"source"));
            require(!Ember::inVault(source),"Use import_from_vault to move a chat attachment.");
            require(source.is_absolute() && source.root_name().native().size() == 2 &&
                Ember::extension(Projects::utf8(source)) == Ember::extension(path) &&
                (file.extension()==".fbx" || file.extension()==".png" || file.extension()==".dds" ||
                 Ember::documentFile(path)) && fs::is_regular_file(source), "Select a local FBX, PNG, DDS, Markdown, TXT or JSON file.");
            if (step.importStage.empty()) require(fs::copy_file(source,file),"Could not copy asset.");
            else require(MoveFileW(Projects::fromUtf8(step.importStage).c_str(),file.c_str())!=0,
                "Import destination changed or could not be published.");
        } else if (op == "create_json") {
            require(Ember::extension(path) == ".json", "Use a .json filename.");
            const auto text = a.value("text", JsonDocument::EmptyObject);
            require(step.state == Ember::Step::Approved && step.approval == review(step),
                    "Creating a JSON document requires approval.");
            GameFiles::write(file,text);
        } else if (op == "create_markdown" || op == "create_text") {
            const auto ext = Ember::extension(path);
            if (op == "create_text") require(ext == ".txt", "Use a .txt filename.");
            else require(ext == ".md" || ext == ".markdown", "Use a .md or .markdown filename.");
            GameFiles::write(file,a.value("text",""));
        } else if (op == "create_shader") {
            require(file.extension() == ".shader","Use a .shader filename.");
            GameFiles::write(file,a.value("text",InEngineShaders::newShaderTextFile));
        } else {
            require(op=="create_material" && file.extension()==".material","Use a .material filename.");
            GameFiles::write(file,"");
        }
        ProjectManager::FolderSystemUpdate(parent);
        if (Ember::documentFile(path)) resources.FolderFileCheck(parent);
        else library.resInstance->requestFullFolderFileCheck = true;
        library.gridDirty = true;
        return path;
    }

    void observe(int actor) const
    {
        auto& revisions = editor.perspectives[actor].objects;
        revisions.clear();
        auto visit = [&](auto& self, GameObject* node) -> void {
            if (!node) return;
            auto data=node->Save();
            revisions[node->uuid] = std::hash<std::string>{}(data.dump());
            for (auto& component:data["Components"]) if (component.contains("Entries"))
                for (auto& entry:component.at("Entries"))
                    revisions[entry.at("instanceId").get<std::string>()]=std::hash<std::string>{}(entry.dump());
            for (auto* child : node->children) self(self,child);
        };
        visit(visit,scene.Authored());
    }

    bool prepare(Ember::Step& step) const
    {
        using namespace Ember;
        auto& op = step.action;
        if (step.started && op!="import_asset") return true;
        if (op=="publish_scripts" || op=="compile" || op=="play" || op=="build") {
            auto revision=project.version();
            if (op=="compile" && step.args.contains("path")) {
                auto path=field(step.args,"path");
                projectPath(path);
                if (path.ends_with(".cs")) require(project.buffers().contains(path),"Unknown script.");
            }
            if (op=="play") revision^=std::hash<std::string>{}(Scripts::snapshot(scene.Authored()).dump());
            if (op=="build") revision^=std::hash<std::string>{}(Json(editor.projectSettings->settings).dump());
            if (!step.observed) step.observed=revision;
            require(*step.observed==revision,"Inputs changed after the request. Reassess and ask for approval again.");
        }
        const bool replace = op=="open_scene" || op=="new_scene";
        const bool whole = replace || op=="save_scene";
        const bool change = !(step.needs & Access::Game) && (step.needs & (Access::Hierarchy|Access::Inspector|Access::Scene)) &&
            op!="inspect" && op!="hierarchy" && op!="select_object" && op!="scene_camera" &&
            op!="screenshot" && op!="show_screenshot" && op!="window";
        const bool file = op=="save_code" || op=="edit_code" || op=="move_asset" || op=="delete_asset";
        auto wait = [&](const char* reason) { step.waitingFor = reason; return false; };
        step.waitingFor.clear();
        if (scene.Playing() && (change || op=="publish_scripts" || op=="build" || op=="move_asset" || op=="delete_asset" ||
            op.starts_with("create_") || op=="import_asset" || op=="import_from_vault"))
            return wait("Waiting for you to finish Play.");
        if (replace) require(editor.ember->Working()<=1,"Another conversation depends on this scene. Defer scene replacement.");
        auto* ctx = ImGui::GetCurrentContext();
        auto active = [&](const char* title) {
            return ctx->ActiveId && ctx->ActiveIdWindow && ctx->ActiveIdWindow->RootWindow==ImGui::FindWindowByName(title);
        };
        bool editing = false;
        size_t stamp = 0;
        if (op=="import_asset") {
            auto path=field(step.args,"path");
            const auto target=projectPath(path);
            auto source=Projects::fromUtf8(field(step.args,"source"));
            require(!Ember::inVault(source) && source.is_absolute() && source.root_name().native().size()==2 &&
                Ember::extension(Projects::utf8(source))==Ember::extension(path) &&
                (target.extension()==".fbx" || target.extension()==".png" || target.extension()==".dds" ||
                 Ember::documentFile(path)) && fs::is_regular_file(source),"Select a supported local asset outside the Vault.");
            require(!fs::exists(target),"Choose an unused path.");
            stamp=size_t(fs::last_write_time(source).time_since_epoch().count()) ^ fs::file_size(source);
            if (!step.observed) step.observed=stamp;
            require(*step.observed==stamp,"Source changed. Check the asset again before importing it.");
        } else if (file) {
            const auto path = field(step.args,"path");
            auto disk = projectPath(path);
            if (project.buffers().contains(path)) stamp = project.buffers().at(path).revision;
            else if (code.tabs.contains(path)) stamp = std::hash<std::string>{}(code.tabs.at(path).Text());
            else if (fs::is_regular_file(disk)) stamp = fs::file_size(disk);
            if (fs::exists(disk)) stamp ^= size_t(fs::last_write_time(disk).time_since_epoch().count());
            editing = code.activePath==path && (active("Code Editor") ||
                (ctx->NavWindow && ctx->NavWindow->RootWindow==ImGui::FindWindowByName("Code Editor") &&
                 (ctx->IO.WantTextInput || !ctx->IO.InputQueueCharacters.empty() || ImGui::IsMouseDown(0))));
            if (op=="delete_asset" || op=="move_asset") editing |= active("Library");
        } else if (change) {
            auto* target = step.args.contains("object") ? object(scene.Authored(),field(step.args,"object")) : nullptr;
            auto* selected = SceneProperties::Instance()->GetSelectedGO();
            editing = (!target || target==selected || op=="delete_object") &&
                (active("Inspector") || active("Hierarchy") || Gizmos::CapturesMouse());
            if (target) {
                stamp = std::hash<std::string>{}(target->Save().dump());
                const auto& prior = editor.perspectives[step.actor].objects;
                if (!editing && prior.contains(target->uuid))
                    require(prior.at(target->uuid)==stamp,"Object changed while planning. Inspect it again and preserve the user's edits.");
            }
            if (step.args.contains("instance")) {
                auto id=field(step.args,"instance");
                bool found=false;
                for (auto& row:Scripts::snapshot(scene.Authored())) for (auto& component:row["Components"]) {
                    if (!component.contains("Entries")) continue;
                    for (auto& entry:component.at("Entries")) if (entry.at("instanceId")==id) {
                        stamp=std::hash<std::string>{}(entry.dump());
                        const auto& prior=editor.perspectives[step.actor].objects;
                        if (!editing && prior.contains(id))
                            require(prior.at(id)==stamp,"Script fields changed. Inspect the latest values before editing.");
                        found=true;
                    }
                }
                require(found,"Script instance was removed.");
            } else if (whole || !target || op=="delete_object") {
                stamp=std::hash<std::string>{}(Scripts::snapshot(target ? target : scene.Authored()).dump());
                if (whole && op!="new_scene") {
                    const auto path=step.args.value("path",scene.Path(true));
                    if (!path.empty()) {
                        auto disk=projectPath(path,true);
                        stamp^=std::hash<std::string>{}(path);
                        if (fs::exists(disk)) stamp^=size_t(fs::last_write_time(disk).time_since_epoch().count());
                    }
                }
            }
        } else if (op=="configuration" && active("Configuration")) return wait("Waiting for Configuration.");
        else if ((op=="project_settings" || op=="build") && active("Project Settings")) return wait("Waiting for Project Settings.");
        if (op=="delete_asset" && !editing) {
            auto review=editor.history->Review(field(step.args,"path"));
            if (step.state==Step::Approved) require(step.approval==review,"References changed. Review deletion again.");
            else step.approval=review;
        }
        if (change || file) {
            if (!step.observed) step.observed = stamp;
            if (editing) return wait("Waiting for you to finish editing.");
            require(*step.observed==stamp,"The target changed. Read the latest state, preserve the user's work and ask about conflicts.");
        }
        if (ctx->IO.Framerate > 0 && ctx->IO.Framerate < 28 && (change || file || op=="import_asset") &&
            (ctx->FrameCount % 3)) return wait("Giving the editor time to render.");
        return true;
    }

    Json execute(const Ember::Step& step) const
    {
        const auto& op = step.action;
        auto& args = step.args;
        if (op == "window") {
            auto* w = editor.PanelByTitle(field(args,"window"));
            require(w, "Unknown window.");
            const bool open = args.at("open").get<bool>();
            if (w == &code && !open) require(!code.Dirty(), "Save or discard unsaved code before closing.");
            w->enabled = open;
            if (open) ImGui::SetWindowFocus(w->name.c_str());
            return open ? "Opened" : "Closed";
        }
        if (op=="about") return {{"engine","Lightsteam Engine"},{"major",ENGINE_VERSION_MAJOR},{"minor",ENGINE_VERSION_MINOR},
                               {"imgui",ImGui::GetVersion()},{"vulkan",Graphics::apiVersion()}};
        if (op=="configuration" || op=="project_settings" || op=="build") return settings(step);
        if (step.needs == Ember::Access::Chat) return editor.ember->Manage(step);
        if (step.needs == Ember::Access::Console) return consoleAction(step);
        if (op=="assets" || op=="move_asset" || op=="delete_asset" || op=="import_asset" ||
            op=="create_folder" || op=="create_json" || op=="create_text" || op=="create_markdown" || op=="create_shader" || op=="create_material") return assets(step);
        if (step.needs == Ember::Access::Code || op=="create_script") return codeAction(step);
        auto& view = editor.perspectives[step.actor];
        if (op=="open_scene" || op=="new_scene") {
            require(editor.ember->Working() <= 1, "Other conversations still depend on this scene. Try again after they finish.");
            struct Unlock {
                ModuleScene& scene;
                std::function<bool()> lock;
                ~Unlock() { scene.sceneLocked = std::move(lock); }
            } unlock{scene,std::exchange(scene.sceneLocked,{})};
            auto result = sceneAction(scene,step,view.selected,view.camera);
            editor.perspectives.clear();
            return result;
        }
        auto result = sceneAction(scene,step,view.selected,view.camera);
        if (step.args.contains("instance") || op=="rename_object") observe(step.actor);
        else if (step.args.contains("object") && op!="delete_object") {
            auto* node=object(scene.Authored(),field(step.args,"object"));
            view.objects[node->uuid]=std::hash<std::string>{}(node->Save().dump());
        }
        return result;
    }
};

void ModuleEditor::ConnectEmber()
{
    EmberEditor bridge{*this,*eProps->codeEditor,*static_cast<WindowLibrary*>(PanelByTitle("Library")),
        *static_cast<WindowConsole*>(PanelByTitle("Console")),*App->scene,*App->resources};
    auto& vault=ember->Vault();
    vault.resolve=[bridge](auto& id){return bridge.resolve(id);};
    vault.identify=[bridge](auto& path){return bridge.identify(path);};
    bridge.bind(vault);
    ember->Connect({[bridge](const Ember::Step& step) { return bridge.execute(step); },
                    [bridge](const Ember::Step& step) { return bridge.review(step); },
                    [bridge](const Ember::Step& step) {
                        return !bridge.project.busy() || (step.action != "attach_script" && step.action != "diagnostics");
                    }});
    auto& api=ember->chats.editor;
    api.revision=[bridge](const Ember::Step& step){ return bridge.revision(step); };
    api.ownership=[bridge](auto& chat,auto& step,const Json* result){ bridge.ownership(chat,step,result); };
    api.record=[this](auto& chat,auto& step,bool begin){ history->Task(chat,step,begin); };
    api.forget=[this](int chat){ history->Forget(chat); };
    api.snapshot=[bridge](int actor){ bridge.observe(actor); };
    api.prepare=[bridge](int,Ember::Step& step){ return bridge.prepare(step); };
    api.scene=[this]{ return std::pair{App->scene->generation,App->scene->Path(true)}; };
    App->scene->sceneLocked=[this]{ return ember && ember->Working()>0; };
    ConnectCapture(api);
    ConnectBackground(api);
}

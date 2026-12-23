#include "EditorHierarchy.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "GameConfig.h"
#include "ProjectCatalog.h"
#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "Gizmos/Gizmos.h"
#include "ImGuizmo/ImGuizmo.h"
#include "LSUUID.h"
#include "SDL3/SDL.h"

#include <algorithm>
#include <charconv>
#include <random>

namespace
{
	using Json = EditorHierarchy::Json;

	float4x4 World(GameObject* object)
	{
		auto* transform = object ? object->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		return transform ? transform->GetWorldMatrix().Transposed() : float4x4::identity;
	}

	struct Pose
	{
		ComponentTransform* transform;
		float3 position, rotation, scale;

		bool Prepare(const float4x4& local)
		{
			if (!local.IsFinite() || fabsf(local.Determinant3()) < 1e-8f) return false;
			float3x3 axes;
			position = local.TranslatePart();
			for (int i = 0; i < 3; ++i)
			{
				scale[i] = local.Col3(i).Length();
				if (i == 0 && local.Determinant3() < 0) scale[i] *= -1;
				axes.SetCol(i, local.Col3(i) / scale[i]);
			}
			if (!axes.IsOrthonormal(0.0001f)) return false;
			rotation = Quat(axes).ToEulerXYZ() * math::RadToDeg(1.f);
			return rotation.IsFinite();
		}

		void Apply() const
		{
			transform->position = position;
			transform->rotation = rotation;
			transform->localScale = scale;
		}
	};

	int NextColor(GameObject* owner)
	{
		std::set<int> used;
		while (owner->parent) owner = owner->parent;
		auto collect = [&](auto& self, GameObject* node) -> void
		{
			for (auto& folder : EditorHierarchy::Folders(node))
			{
				used.insert(folder.at("color").get<int>());
			}
			for (auto* child : node->children)
			{
				self(self, child);
			}
		};
		collect(collect, owner);
		const auto& saved = EditorProperties::Instance()->hierarchy.savedColors;
		std::vector<int> colors(std::begin(EditorHierarchy::palette), std::end(EditorHierarchy::palette));
		colors.insert(colors.end(), saved.begin(), saved.end());
		auto firstUsed = std::partition(colors.begin(), colors.end(), [&](int rgb) { return !used.contains(rgb); });
		size_t available = firstUsed - colors.begin();
		if (available == 0) available = colors.size();
		std::random_device random;
		return colors[std::uniform_int_distribution<size_t>(0, available - 1)(random)];
	}
}

void EditorHierarchy::Sync(GameObject* root)
{
	if (!root || scene == root->uuid) return;
	scene = root->uuid;
	hidden.clear();
	locked.clear();
	collapsed.clear();
	file.clear();
	colorFile.clear();
	savedColors.clear();
	try
	{
		std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
		if (path)
		{
			const auto project = Projects::Utf8(std::filesystem::current_path());
			const auto key = project + "/" + scene;
			file = Projects::FromUtf8(path.get()) / "Hierarchy" / (std::to_string(std::hash<std::string>{}(key)) + ".json");
			colorFile = file.parent_path() / (std::to_string(std::hash<std::string>{}(project)) + ".colors.json");
			if (std::filesystem::exists(file))
			{
				auto data = Json::parse(GameFiles::Read(file));
				hidden = data.value("hidden", Keys{});
				locked = data.value("locked", Keys{});
				collapsed = data.value("collapsed", Keys{});
			}
			else
			{
				auto fold = [&](auto& self, GameObject* node) -> void
				{
					if (node->parent && node->HasChildren()) collapsed.insert(node->uuid);
					for (auto& [id, data] : Folders(node).items())
					{
						if (data.at("parent") != "") collapsed.insert(Key(node, id));
					}
					for (auto* child : node->children)
					{
						self(self, child);
					}
				};
				fold(fold, root);
			}
		}
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot read hierarchy preferences: %s", e.what());
	}
	try
	{
		if (!colorFile.empty() && std::filesystem::exists(colorFile))
		{
			auto values = Json::parse(GameFiles::Read(colorFile));
			for (auto& value : values)
			{
				if (!value.is_number_integer() || value < 0 || value > 0xffffff) continue;
				int rgb = value.get<int>();
				if (!std::ranges::contains(palette, rgb) && !std::ranges::contains(savedColors, rgb))
				{
					savedColors.push_back(rgb);
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot read hierarchy colors: %s", e.what());
	}
	auto* props = SceneProperties::Instance();
	props->focus = Focus;
	props->locked = [this](GameObject* object) { return Protected(object); };
	props->hidden = {};
	if (!hidden.empty()) props->hidden = [this](GameObject* object) { return Hidden(object); };
}

void EditorHierarchy::Close()
{
	auto* props = SceneProperties::Instance();
	props->focus = {};
	props->locked = {};
	props->hidden = {};
}

void EditorHierarchy::Save() const
{
	auto* props = SceneProperties::Instance();
	props->hidden = {};
	if (!hidden.empty()) props->hidden = [this](GameObject* object) { return Hidden(object); };
	if (file.empty()) return;
	try
	{
		std::filesystem::create_directories(file.parent_path());
		Json data = {{"hidden", hidden}, {"locked", locked}, {"collapsed", collapsed}};
		GameFiles::Replace(file, data.dump());
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot save hierarchy preferences: %s", e.what());
	}
}

void EditorHierarchy::SaveColors() const
{
	if (colorFile.empty()) return;
	try
	{
		std::filesystem::create_directories(colorFile.parent_path());
		GameFiles::Replace(colorFile, Json(savedColors).dump());
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot save hierarchy colors: %s", e.what());
	}
}

const EditorHierarchy::Json& EditorHierarchy::Folders(GameObject* owner)
{
	static const Json empty = Json::object();
	if (!owner || !owner->editorData.contains("folders")) return empty;
	return owner->editorData.at("folders");
}

std::string EditorHierarchy::Folder(GameObject* object)
{
	if (!object || !object->editorData.contains("folder")) return {};
	auto id = object->editorData.at("folder").get<std::string>();
	if (!Folders(object->parent).contains(id)) return {};
	return id;
}

std::string EditorHierarchy::Key(GameObject* owner, const std::string& folder)
{
	if (folder.empty()) return owner->uuid;
	return owner->uuid + "/" + folder;
}

bool EditorHierarchy::Contains(GameObject* owner, std::string folder, const std::string& ancestor)
{
	const auto& folders = Folders(owner);
	while (folders.contains(folder))
	{
		if (folder == ancestor) return true;
		folder = folders.at(folder).at("parent");
	}
	return false;
}

bool EditorHierarchy::Inherited(GameObject* owner, std::string folder, const Keys& keys) const
{
	if (keys.empty()) return false;
	while (owner)
	{
		const auto& folders = Folders(owner);
		while (folders.contains(folder))
		{
			if (keys.contains(Key(owner, folder))) return true;
			folder = folders.at(folder).at("parent");
		}
		if (keys.contains(owner->uuid)) return true;
		folder = Folder(owner);
		owner = owner->parent;
	}
	return false;
}

bool EditorHierarchy::Hidden(GameObject* object) const
{
	return Inherited(object, {}, hidden);
}

bool EditorHierarchy::Locked(GameObject* object) const
{
	return Inherited(object, {}, locked);
}

bool EditorHierarchy::Protected(GameObject* object) const
{
	if (!object || locked.empty()) return false;
	if (Locked(object)) return true;
	for (auto* child : object->children)
	{
		if (Protected(child)) return true;
	}
	return false;
}

std::string EditorHierarchy::UniqueName(GameObject* parent, std::string name)
{
	auto available = [&](const std::string& candidate)
	{
		return std::ranges::find(parent->children, candidate, &GameObject::name) == parent->children.end();
	};
	if (available(name)) return name;
	const bool suffix = name.ends_with(')');
	size_t end = name.size() - size_t(suffix);
	size_t start = end;
	while (start && name[start - 1] >= '0' && name[start - 1] <= '9') --start;
	unsigned number = 0;
	if (start == end || (suffix && (start < 2 || name.substr(start - 2, 2) != " (")) ||
		std::from_chars(name.data() + start, name.data() + end, number).ec != std::errc{})
	{
		start = end = name.size() + 2;
		name += " (";
		number = 0;
	}
	auto prefix = name.substr(0, start);
	const bool padded = end > start && name[start] == '0';
	for (;;)
	{
		auto digits = std::to_string(++number);
		if (padded && digits.size() < end - start) digits.insert(0, end - start - digits.size(), '0');
		auto candidate = prefix + digits;
		if (suffix || start == end) candidate += ")";
		if (available(candidate)) return candidate;
	}
}

std::string EditorHierarchy::AddFolder(GameObject* owner, const std::string& parent, const std::string& name, int color)
{
	if (!parent.empty() && !Folders(owner).contains(parent)) return {};
	if (color < 0 || color > 0xffffff) color = NextColor(owner);
	const auto id = LS_UUID::Generate();
	owner->editorData["folders"][id] = {{"name", name}, {"parent", parent}, {"color", color}, {"index", owner->children.size()}};
	return id;
}

void EditorHierarchy::Assign(GameObject* object, const std::string& folder)
{
	if (folder.empty())
	{
		if (object->editorData.contains("folder")) object->editorData.erase("folder");
	}
	else if (Folders(object->parent).contains(folder)) object->editorData["folder"] = folder;
}

void EditorHierarchy::Dissolve(GameObject* owner, const std::string& folder)
{
	if (!Folders(owner).contains(folder)) return;
	auto& folders = owner->editorData.at("folders");
	auto parent = folders.at(folder).at("parent").get<std::string>();
	for (auto* child : owner->children)
	{
		if (Folder(child) == folder) Assign(child, parent);
	}
	for (auto& item : folders)
	{
		if (item.at("parent") == folder) item["parent"] = parent;
	}
	folders.erase(folder);
	if (folders.empty()) owner->editorData.erase("folders");
}

std::vector<GameObject*> EditorHierarchy::Selection(bool rootsOnly)
{
	std::vector<GameObject*> selected;
	auto visit = [&](auto& self, GameObject* node) -> void
	{
		if (node->selected)
		{
			selected.push_back(node);
			if (rootsOnly) return;
		}
		for (auto* child : node->children)
		{
			self(self, child);
		}
	};
	if (auto* root = SceneProperties::Instance()->root) visit(visit, root);
	return selected;
}

bool EditorHierarchy::Move(const std::vector<GameObject*>& objects, GameObject* parent, const std::string& folder, GameObject* before)
{
	auto& tree = EditorProperties::Instance()->hierarchy;
	if (!parent || tree.Inherited(parent, folder, tree.locked)) return false;
	if (!folder.empty() && !Folders(parent).contains(folder)) return false;
	if (before && (before->parent != parent || std::ranges::contains(objects, before))) return false;
	std::vector<Pose> poses;
	for (auto* object : objects)
	{
		if (!object->parent || tree.Protected(object)) return false;
		for (auto* p = parent; p; p = p->parent)
		{
			if (object == p) return false;
		}
		auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		if (object->parent != parent && transform)
		{
			auto basis = World(parent);
			if (fabsf(basis.Determinant3()) < 1e-8f) return false;
			Pose pose{transform};
			if (!pose.Prepare(basis.Inverted() * World(object))) return false;
			poses.push_back(pose);
		}
	}
	for (auto& pose : poses)
	{
		pose.Apply();
	}
	for (auto* object : objects)
	{
		if (object->parent != parent) object->SetParent(parent);
		Assign(object, folder);
		parent->RemoveChildren(object);
	}
	auto& children = parent->children;
	children.insert(std::ranges::find(children, before), objects.begin(), objects.end());
	return true;
}

void EditorHierarchy::Focus()
{
	AABB bounds;
	bounds.SetNegativeInfinity();
	auto visit = [&](auto& self, GameObject* object) -> void
	{
		float4x4 pose;
		AABB box;
		auto* mesh = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (mesh && mesh->Bounds(pose, box)) bounds.Enclose(box);
		else if (object->GetComponent(TRANSFORM)) bounds.Enclose(World(object).TranslatePart());
		for (auto* child : object->children)
		{
			self(self, child);
		}
	};
	for (auto* object : Selection(true))
	{
		visit(visit, object);
	}
	if (!bounds.IsFinite()) return;
	auto& camera = CameraProperties::Instance()->editorCamera;
	auto center = bounds.CenterPoint();
	auto angle = (std::min)(camera.frustum.verticalFov, camera.frustum.horizontalFov);
	auto distance = (std::max)(2.f, bounds.Size().Length() * .55f / sinf(angle * .5f));
	camera.Move(center - camera.frustum.front * distance);
	camera.reference = center;
}

void EditorHierarchy::Handle(int operation)
{
	auto& tree = EditorProperties::Instance()->hierarchy;
	std::vector<GameObject*> objects;
	auto collect = [&](auto& self, GameObject* object) -> void
	{
		if (!object->parent || tree.Hidden(object)) return;
		if (object->GetComponent(TRANSFORM))
		{
			objects.push_back(object);
			return;
		}
		for (auto* child : object->children)
		{
			self(self, child);
		}
	};
	for (auto* object : Selection(true))
	{
		if (tree.Protected(object)) return;
		collect(collect, object);
	}
	if (objects.empty()) return;
	if (objects.size() == 1)
	{
		Gizmos::TransformHandle(objects.front(), operation);
		return;
	}
	Gizmos::Reset();
	float3 center = float3::zero;
	for (auto* object : objects)
	{
		center += World(object).TranslatePart();
	}
	center /= float(objects.size());
	auto position = center;
	auto rotation = Quat::identity;
	auto scale = float3::one;
	if (operation == ImGuizmo::TRANSLATE) position = Gizmos::PositionHandle(center);
	else if (operation == ImGuizmo::ROTATE) rotation = Gizmos::RotationHandle(rotation, center);
	else if (operation == ImGuizmo::SCALE) scale = Gizmos::ScaleHandle(scale, center, rotation);
	if (position.Equals(center, 1e-7f) && scale.Equals(float3::one, 1e-7f) && rotation.Equals(Quat::identity, 1e-7f)) return;
	std::vector<Pose> poses;
	for (auto* object : objects)
	{
		auto parent = World(object->parent);
		if (fabsf(parent.Determinant3()) < 1e-8f) return;
		auto world = World(object);
		auto offset = world.TranslatePart() - center;
		auto moved = rotation.ToFloat4x4() * world;
		moved.SetTranslatePart(position + rotation.Transform(offset.Mul(scale)));
		Pose pose{object->GetComponent<ComponentTransform>(TRANSFORM)};
		if (!pose.Prepare(parent.Inverted() * moved)) return;
		pose.scale = pose.scale.Mul(scale);
		poses.push_back(pose);
	}
	for (auto& pose : poses)
	{
		pose.Apply();
	}
}

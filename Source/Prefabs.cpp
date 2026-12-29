#include "Prefabs.h"
#include "GameObject.h"
#include "ScriptRuntime.h"
#include "ModuleResources.h"
#include "GameConfig.h"
#include "SceneFormat.h"
#include "ComponentUI.h"
#include "LSUUID.h"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace Prefabs
{
	namespace
	{
		using Keys = std::set<std::string>;

		void Check(bool valid, const std::string& message)
		{
			if (!valid) throw std::runtime_error(message);
		}

		template<class Visit>
		void Identities(const Json& rows, Visit visit)
		{
			for (auto& row : rows)
			{
				visit(row.at("UUID"));
				for (auto& component : row.at("Components"))
				{
					visit(component.at("UUID"));
					if (component.contains("Entries"))
					{
						for (auto& entry : component.at("Entries"))
						{
							visit(entry.at("instanceId"));
						}
					}
				}
			}
		}

		template<class Visit>
		void References(Json& row, Visit visit)
		{
			auto recurse = [&](auto& self, auto& v) -> void
			{
				if (v.is_array())
				{
					for (auto& item : v)
					{
						self(self, item);
					}
				}
				if (v.is_string() && v != "") visit(v);
			};
			for (auto& component : row.at("Components"))
			{
				if (component.at("Type") == ANIMATOR)
				{
					for (auto& task : component.at("Animator").at("constraints"))
					{
						if (task.contains("targetNode")) recurse(recurse, task.at("targetNode"));
					}
				}
				if (component.at("Type") == DIRECTOR)
				{
					for (auto& track : component.at("Timeline").at("tracks"))
					{
						if (track.contains("target")) recurse(recurse, track.at("target"));
						if (track.contains("source")) recurse(recurse, track.at("source"));
						if (track.contains("destination")) recurse(recurse, track.at("destination"));
					}
				}
				UI::ForEachReference(component, [&](auto& reference) { recurse(recurse, reference); });
				if (component.at("Type") == JOINTS)
				{
					for (auto& entry : component.at("Entries"))
					{
						recurse(recurse, entry.at("connected"));
					}
				}
				if (component.at("Type") == SCRIPT)
				{
					for (auto& entry : component.at("Entries"))
					{
						for (auto& field : entry.at("fields"))
						{
							if (field.value("reference", false)) recurse(recurse, field.at("value"));
						}
					}
				}
			}
		}

		void Remap(Json& rows, const Ids& ids)
		{
			auto change = [&](Json& value)
			{
				auto it = ids.find(value.get<std::string>());
				if (it != ids.end()) value = it->second;
			};
			for (auto& row : rows)
			{
				change(row.at("UUID"));
				if (row.contains("Parent_UUID")) change(row.at("Parent_UUID"));
				for (auto& c : row.at("Components"))
				{
					change(c.at("UUID"));
					if (c.contains("Entries"))
					{
						for (auto& e : c.at("Entries"))
						{
							change(e.at("instanceId"));
						}
					}
				}
				References(row, change);
				RemapLink(row, ids);
			}
		}

		// Added children of a nested prefab need the same ID each time its containing
		// asset is read, even before that asset has been opened and saved again.
		std::string ChildId(const std::string& root, const std::string& source)
		{
			uint64_t a = 14695981039346656037ull;
			uint64_t b = 1099511628211ull;
			for (unsigned char c : root + "/" + source)
			{
				a = (a ^ c) * 1099511628211ull;
				b = (b ^ (a >> 32) ^ c) * 1099511628211ull;
			}
			std::string id;
			for (auto n : {a, b})
			{
				for (int i = 0; i < 16; ++i)
				{
					if (id.size() == 8 || id.size() == 13 || id.size() == 18 || id.size() == 23) id += '-';
					id += "0123456789abcdef"[n & 15];
					n >>= 4;
				}
			}
			return id;
		}

		Json Localized(Json& link, const Json& source, const std::string& parent, const std::string& root)
		{
			Ids ids = link.at("Ids").get<Ids>();
			ids[source.at(0).at("UUID")] = root;
			Identities(source, [&](const std::string& key)
			{
				if (!ids.contains(key)) ids[key] = ChildId(root, key);
			});
			Json rows = source;
			Remap(rows, ids);
			if (!parent.empty()) rows.at(0)["Parent_UUID"] = parent;
			link["Ids"] = ids;
			return rows;
		}

		Json Keyed(const Json& list, const char* field)
		{
			Json values = Json::object();
			for (auto& value : list)
			{
				auto& id = value.at(field);
				auto key = id.is_string() ? id.get<std::string>() : id.dump();
				Check(!values.contains(key), "Duplicate prefab key " + key);
				values[key] = value;
			}
			return values;
		}

		Json Unkey(const Json& values)
		{
			Json list = Json::array();
			for (auto& value : values)
			{
				list.push_back(value);
			}
			return list;
		}

		Json Get(const Json& fields, const std::string& key)
		{
			return fields.contains(key) ? fields.at(key) : Json{};
		}

		// A missing local property is an override only when it existed in the last
		// source snapshot. Arrays of components and entries are keyed before merging.
		Json Merge(const Json& base, const Json& local, const Json& incoming)
		{
			if (local == base) return incoming;
			if (incoming == base || local == incoming) return local;
			if (!local.is_object() || !incoming.is_object() || !base.is_object()) return local;
			Json result = incoming;
			for (auto& [key, old] : base.items())
			{
				if (!local.contains(key)) result.erase(key);
			}
			for (auto& [key, value] : local.items())
			{
				auto old = Get(base, key);
				if (!incoming.contains(key))
				{
					if (old != value) result[key] = value;
				}
				else if (old != value)
				{
					result[key] = Merge(old, value, incoming.at(key));
				}
			}
			return result;
		}

		void Update(Json& rows, const std::string& root, const Json& source)
		{
			auto local = Subtree(rows, root);
			auto& head = local.at(0);
			auto link = head.at("Prefab");
			head.erase("Prefab");
			const auto parent = head.value("Parent_UUID", "");
			auto before = Properties(Localized(link, link.at("Base"), parent, root));
			auto now = Properties(local);
			auto next = Properties(Localized(link, source, parent, root));
			auto incoming = next;
			Keys referenced;
			for (auto& row : rows)
			{
				References(row, [&](const std::string& id) { referenced.insert(id); });
			}

			// Keep an edited or referenced descendant and its parent chain if a
			// source edit removes that branch. Unmodified siblings may still go.
			Keys keep;
			for (auto& [id, row] : now.items())
			{
				bool modified = !before.contains(id) || before.at(id) != row;
				bool used = referenced.contains(id);
				for (auto& c : row.at("Components"))
				{
					used |= referenced.contains(c.at("UUID").get<std::string>());
					if (c.contains("Entries"))
					{
						for (auto& entry : c.at("Entries"))
						{
							used |= referenced.contains(entry.at("instanceId").get<std::string>());
						}
					}
				}
				if (!modified && !used) continue;
				for (auto n = id; now.contains(n) && keep.insert(n).second; n = now.at(n).value("Parent_UUID", ""))
				{
				}
			}
			for (auto& [id, old] : before.items())
			{
				if (!now.contains(id)) next.erase(id);
				else if (!incoming.contains(id))
				{
					if (keep.contains(id))
					{
						next[id] = now.at(id);
						link["Warning"] = "Source removed an edited or referenced object. Kept it as a local override.";
					}
				}
				else next[id] = Merge(old, now.at(id), incoming.at(id));
			}
			for (auto& [id, row] : now.items())
			{
				if (!before.contains(id)) next[id] = row;
			}

			// A deleted inherited branch suppresses later additions under that branch.
			for (auto& [id, row] : incoming.items())
			{
				if (!now.contains(id) && id != root && !next.contains(row.value("Parent_UUID", ""))) next.erase(id);
			}

			link["Base"] = source;
			link.erase("Missing");
			next.at(root)["Prefab"] = std::move(link);
			Replace(rows, root, Hierarchy(std::move(next), root));
		}

		class Resolver
		{
			const Reader& readAsset;
			Keys stack;
			std::map<std::string, Json> cache;

		public:
			explicit Resolver(const Reader& reader) : readAsset(reader) {}

			const Json& GetAsset(const std::string& id)
			{
				if (auto it = cache.find(id); it != cache.end()) return it->second;
				Check(stack.insert(id).second, "Circular prefab dependency: " + id);
				auto rows = readAsset(id);
				Validate(rows);
				RefreshLinks(rows, true);
				Validate(rows);
				stack.erase(id);
				return cache.emplace(id, std::move(rows)).first->second;
			}

			void RefreshLinks(Json& rows, bool strict)
			{
				std::vector<std::string> roots;
				for (auto& row : rows)
				{
					if (row.contains("Prefab")) roots.push_back(row.at("UUID"));
				}
				for (auto& root : roots)
				{
					auto pos = std::ranges::find_if(rows, [&](auto& r) { return r.at("UUID") == root; });
					if (pos == rows.end() || !pos->contains("Prefab")) continue;
					try
					{
						auto& link = pos->at("Prefab");
						Check(link.at("Ids").is_object() && link.at("Base").is_array() && !link.at("Base").empty(),
							"Invalid prefab instance metadata on " + root);
						auto id = link.at("Asset").get<std::string>();
						auto& source = GetAsset(id);
						if (link.at("Base") != source) Update(rows, root, source);
						else (*pos)["Prefab"].erase("Missing");
					}
					catch (const std::exception& e)
					{
						if (strict || !pos->at("Prefab").is_object()) throw;
						stack.clear();
						(*pos)["Prefab"]["Missing"] = e.what();
					}
				}
			}
		};
	}

	void RemapLink(Json& row, const Ids& ids)
	{
		if (row.contains("Editor") && row.at("Editor").contains("componentNames"))
		{
			auto& names = row.at("Editor").at("componentNames");
			Json remapped = Json::object();
			for (const auto& [id, name] : names.items())
			{
				if (ids.contains(id)) remapped[ids.at(id)] = name;
			}
			names = std::move(remapped);
		}
		if (!row.contains("Prefab")) return;
		auto root = row.at("UUID").get<std::string>();
		if (ids.contains(root)) root = ids.at(root);
		for (auto& [key, value] : row.at("Prefab").at("Ids").items())
		{
			auto it = ids.find(value.get<std::string>());
			value = it != ids.end() ? it->second : ChildId(root, key);
		}
	}

	void Detach(GameObject* object, GameObject* newParent)
	{
		Keys moved;
		for (auto* p = object->parent; p; p = p->parent)
		{
			if (!p->prefab.contains("Ids")) continue;
			bool inside = false;
			for (auto* q = newParent; q; q = q->parent)
			{
				if (q == p)
				{
					inside = true;
					break;
				}
			}
			if (inside) break;
			if (moved.empty())
			{
				Identities(Scripts::Snapshot(object), [&](const std::string& id) { moved.insert(id); });
			}
			for (auto& id : p->prefab.at("Ids"))
			{
				if (moved.contains(id.get<std::string>())) id = LS_UUID::Generate();
			}
		}
	}

	void Validate(const Json& rows)
	{
		SceneFormat::Validate({{"GameObjects", rows}}, false);
		Check(!rows.at(0).contains("Prefab"), "A prefab root cannot link to another prefab. Unpack it first.");
		Keys owned;
		Identities(rows, [&](const std::string& key)
		{
			Check(!key.empty() && owned.insert(key).second, "Duplicate prefab identifier: " + key);
		});
		for (Json row : rows)
		{
			References(row, [&](const std::string& id)
			{
				Check(owned.contains(id), row.value("Name", "") + " references an object outside this prefab (" + id + "). Clear or reassign that field first.");
			});
		}
	}

	void StripLinks(Json& rows)
	{
		for (auto& row : rows)
		{
			row.erase("Prefab");
			row.erase("Editor");
		}
	}

	Json Read(const std::string& id)
	{
		auto* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		Check(resource && resource->GetType() == RESOURCE_TYPE::PREFAB, "Missing prefab " + id);
		auto file = resource->GetAssetsFile();
		auto data = file.empty() ? GameFiles::Load(resource->GetProjectFile()) : GameFiles::Read(std::filesystem::path(reinterpret_cast<const char8_t*>(file.c_str())));
		return Json::parse(data).at("GameObjects");
	}

	Json Resolve(const std::string& id, const Reader& reader)
	{
		return Resolver(reader).GetAsset(id);
	}

	Json Load(const std::string& id)
	{
		auto rows = Resolve(id);
		StripLinks(rows);
		return rows;
	}

	void Refresh(Json& scene, bool strict, const Reader& reader)
	{
		Resolver(reader).RefreshLinks(scene, strict);
	}

	Json CreateInstance(const std::string& id, const Json& source, const std::string& parent)
	{
		Json link = {{"Asset", id}, {"Base", source}, {"Ids", Json::object()}};
		auto rows = Localized(link, source, parent, LS_UUID::Generate());
		rows.at(0)["Prefab"] = std::move(link);
		return rows;
	}

	Json Baseline(const Json& root)
	{
		auto link = root.at("Prefab");
		auto rows = Localized(link, link.at("Base"), root.value("Parent_UUID", ""), root.at("UUID"));
		if (root.contains("Editor") && root.at("Editor").contains("folder"))
		{
			rows.at(0)["Editor"]["folder"] = root.at("Editor").at("folder");
		}
		return rows;
	}

	Json SourceFor(Json& local)
	{
		auto& root = local.at(0);
		auto link = root.contains("Prefab") ? root.at("Prefab") : Json{{"Ids", Json::object()}};
		Ids inverse, ids;
		for (auto& [key, value] : link.at("Ids").items())
		{
			inverse[value.get<std::string>()] = key;
		}
		Identities(local, [&](const std::string& id)
		{
			if (!inverse.contains(id)) inverse[id] = LS_UUID::Generate();
			ids[inverse[id]] = id;
		});
		Json source = local;
		source.at(0).erase("Parent_UUID");
		source.at(0).erase("Prefab");
		if (source.at(0).contains("Editor"))
		{
			source.at(0)["Editor"].erase("folder");
			if (source.at(0)["Editor"].empty()) source.at(0).erase("Editor");
		}
		for (auto& row : source)
		{
			for (auto& c : row.at("Components"))
			{
				if (c.at("Type") == CAMERA) c["Main_camera"] = false;
			}
		}
		Remap(source, inverse);
		Validate(source);
		link["Base"] = source;
		link["Ids"] = ids;
		link.erase("Missing");
		link.erase("Warning");
		root["Prefab"] = std::move(link);
		return source;
	}

	Json Subtree(const Json& rows, const std::string& root)
	{
		Json result = Json::array();
		Keys ids{root};
		for (auto& row : rows)
		{
			if (row.at("UUID") == root || ids.contains(row.value("Parent_UUID", "")))
			{
				ids.insert(row.at("UUID"));
				result.push_back(row);
			}
		}
		Check(!result.empty(), "Missing prefab instance " + root);
		return result;
	}

	void Replace(Json& rows, const std::string& root, const Json& replacement)
	{
		auto branch = Subtree(rows, root);
		Keys ids;
		for (auto& item : branch)
		{
			ids.insert(item.at("UUID"));
		}
		Json result = Json::array();
		for (auto& row : rows)
		{
			if (row.at("UUID") == root)
			{
				for (auto& item : replacement)
				{
					result.push_back(item);
				}
			}
			else if (!ids.contains(row.at("UUID").get<std::string>())) result.push_back(row);
		}
		SceneFormat::Validate({{"GameObjects", result}}, false);
		rows = std::move(result);
	}

	Json Properties(Json rows)
	{
		for (auto& row : rows)
		{
			for (auto& c : row.at("Components"))
			{
				if (c.contains("Entries")) c["Entries"] = Keyed(c.at("Entries"), "instanceId");
			}
			row["Components"] = Keyed(row.at("Components"), "Type");
		}
		return Keyed(rows, "UUID");
	}

	Json Hierarchy(Json fields, const std::string& root)
	{
		std::map<std::string, std::vector<std::string>> children;
		for (auto& [id, row] : fields.items())
		{
			if (id != root) children[row.at("Parent_UUID")].push_back(id);
		}
		Json result = Json::array();
		auto visit = [&](auto& self, const std::string& id) -> void
		{
			auto& row = fields.at(id);
			row["Components"] = Unkey(row.at("Components"));
			for (auto& c : row.at("Components"))
			{
				if (c.contains("Entries")) c["Entries"] = Unkey(c.at("Entries"));
			}
			result.push_back(row);
			for (auto& child : children[id])
			{
				self(self, child);
			}
		};
		visit(visit, root);
		Check(result.size() == fields.size(), "Cannot merge prefab changes. A locally changed parent is missing or cyclic.");
		return result;
	}
}

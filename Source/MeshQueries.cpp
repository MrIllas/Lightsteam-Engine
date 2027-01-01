#include "MeshQueries.h"
#include "ComponentColliders.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "GameObject.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
	using MeshQueries::Hit;

	struct Beam
	{
		float3 origin, direction;
		float3 At(float distance) const
		{
			return origin + direction * distance;
		}
	};

	struct Found
	{
		Hit hit;
		GameObject* owner = nullptr;
		size_t order = 0;
	};

	// With entering set, only a ray that starts outside counts and the hit is filled in.
	bool HitBox(const Beam& ray, const AABB& box, float distance, Hit* entering)
	{
		float enter = -FLT_MAX, exit = distance;
		float3 normal = float3::zero;
		for (int i = 0; i < 3; ++i)
		{
			const float start = ray.origin[i], step = ray.direction[i];
			if (step == 0)
			{
				if (start < box.minPoint[i] || start > box.maxPoint[i])
					return false;
				continue;
			}
			float a = (box.minPoint[i] - start) / step, b = (box.maxPoint[i] - start) / step;
			if (a > b)
				std::swap(a, b);
			if (a > enter)
			{
				enter = a;
				normal = float3::zero;
				normal[i] = step > 0 ? -1.f : 1.f;
			}
			exit = std::min(exit, b);
			if (exit < enter || exit < 0)
				return false;
		}
		if (!entering)
			return true;
		if (enter < 0)
			return false;
		entering->distance = enter;
		entering->normal = normal;
		return true;
	}

	struct Query
	{
		Beam ray;
		float distance;
		unsigned mask;
		bool triangles;
		size_t capacity;
		std::vector<Found> found;
		std::function<bool(GameObject*)> blocks;
		bool blocked = false;

		void Add(const Found& next)
		{
			auto before = [](const Found& a, const Found& b)
			{
				return a.hit.distance == b.hit.distance ? a.order < b.order : a.hit.distance < b.hit.distance;
			};
			if (capacity > 1 || found.empty())
				found.push_back(next);
			else if (before(next, found.front()))
				found.front() = next;
			if (capacity == 1)
				distance = found.front().hit.distance;
		}
	};

	// Built on the first cast after a change.
	struct SpatialIndex
	{
		struct Item
		{
			GameObject* owner;
			const Meshe* mesh;
			AABB box;
			size_t order;
			float4x4 inverse;
			bool invertible;
		};
		struct Branch
		{
			AABB box;
			size_t first, end, left = 0, right = 0;
			unsigned layers = 0;
		};
		std::vector<Item> items;
		std::vector<Branch> branches;
		GameObject* indexed = nullptr;

		void Collect(GameObject* object)
		{
			if (!object->active)
				return;
			ComponentMeshRenderer* renderer = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
			const Meshe* mesh = renderer && renderer->active && transform ? renderer->VisualMesh() : nullptr;
			if (mesh)
			{
				const float4x4 world = transform->GetWorldMatrix().Transposed();
				const AABB box = MeshQueries::WorldBounds(mesh->localAABB, world);
				if (box.IsFinite())
				{
					float4x4 inverse = world;
					const bool valid = inverse.Inverse(1e-8f);
					items.push_back({object, mesh, box, items.size(), inverse, valid});
				}
			}
			for (GameObject* child : object->children)
			{
				Collect(child);
			}
		}

		size_t Build(size_t first, size_t end)
		{
			const size_t index = branches.size();
			SpatialIndex::Branch& branch = branches.emplace_back();
			branch.first = first;
			branch.end = end;
			branch.box.SetNegativeInfinity();
			for (size_t i = first; i < end; ++i)
			{
				branch.box.Enclose(items[i].box);
				branch.layers |= 1u << items[i].owner->layer;
			}
			if (end - first <= 4)
				return index;
			const float3 size = branch.box.Size();
			int axis = size.x > size.y ? 0 : 1;
			if (size.z > size[axis])
				axis = 2;
			const size_t middle = first + (end - first) / 2;
			std::nth_element(items.begin() + first, items.begin() + middle, items.begin() + end,
				[axis](SpatialIndex::Item& a, SpatialIndex::Item& b)
			{
				return a.box.CenterPoint()[axis] < b.box.CenterPoint()[axis];
			});
			const size_t left = Build(first, middle);
			const size_t right = Build(middle, end);
			branches[index].left = left;
			branches[index].right = right;
			return index;
		}

		void Test(const Item& item, Query& query) const
		{
			Found found{.owner = item.owner, .order = item.order};
			if (!query.triangles)
			{
				if (HitBox(query.ray, item.box, query.distance, &found.hit))
					query.Add(found);
				return;
			}
			if (!item.invertible)
				return;
			// Keeping the transformed direction unnormalized preserves world distances.
			const Beam local{item.inverse.TransformPos(query.ray.origin), item.inverse.TransformDir(query.ray.direction)};
			found.hit.distance = query.distance;
			if (!HitBox(local, item.mesh->localAABB, query.distance, nullptr))
				return;
			for (size_t i = 0; i < item.mesh->indices.size() / 3; ++i)
			{
				if (MeshQueries::HitTriangle(*item.mesh, i, local.origin, local.direction, found.hit) && query.blocks)
				{
					query.blocked = true;
					return;
				}
			}
			if (found.hit.triangle < 0)
				return;
			float4x4 normals = item.inverse;
			normals.SetTranslatePart(float3::zero);
			found.hit.normal = normals.Transposed().TransformDir(found.hit.normal);
			const float length = found.hit.normal.Length();
			if (!(length > 0))
				return;
			found.hit.normal /= length;
			query.Add(found);
		}

		void Visit(size_t index, Query& query) const
		{
			const SpatialIndex::Branch& branch = branches[index];
			if (!(query.mask & branch.layers) || !HitBox(query.ray, branch.box, query.distance, nullptr))
				return;
			if (branch.left)
			{
				Visit(branch.left, query);
				if (!query.blocked)
					Visit(branch.right, query);
				return;
			}
			for (size_t i = branch.first; i < branch.end; ++i)
			{
				const SpatialIndex::Item& item = items[i];
				if (!(query.mask & (1u << item.owner->layer)) || !HitBox(query.ray, item.box, query.distance, nullptr))
					continue;
				if (query.blocks && !query.blocks(item.owner))
					continue;
				Test(item, query);
				if (query.blocked)
					return;
			}
		}

		void Run(GameObject* root, Query& query)
		{
			if (indexed != root)
			{
				items.clear();
				branches.clear();
				Collect(root);
				if (!items.empty())
					Build(0, items.size());
				indexed = root;
			}
			if (!branches.empty())
				Visit(0, query);
			std::ranges::sort(query.found, [](const Found& a, const Found& b)
			{
				return a.hit.distance == b.hit.distance ? a.order < b.order : a.hit.distance < b.hit.distance;
			});
		}
	};

	SpatialIndex spatialIndex;
}

AABB MeshQueries::WorldBounds(const AABB& box, const float4x4& world)
{
	AABB result;
	result.SetNegativeInfinity();
	for (int i = 0; i < 8; ++i)
	{
		result.Enclose(world.TransformPos(box.CornerPoint(i)));
	}
	return result;
}

bool MeshQueries::HitTriangle(const Meshe& mesh, size_t triangle, const float3& origin, const float3& direction, Hit& hit)
{
	const std::vector<Vertex>& vertices = mesh.vertices;
	const unsigned int* index = &mesh.indices[triangle * 3];
	if (std::max({index[0], index[1], index[2]}) >= vertices.size())
		return false;
	const Vertex& a = vertices[index[0]];
	const Vertex& b = vertices[index[1]];
	const Vertex& c = vertices[index[2]];
	const float3 ab = b.position - a.position, ac = c.position - a.position;
	const float3 p = direction.Cross(ac);
	const float determinant = ab.Dot(p);
	if (std::abs(determinant) <= 1e-7f * std::sqrt(ab.LengthSq() * p.LengthSq()))
		return false;
	const float3 offset = origin - a.position;
	const float u = offset.Dot(p) / determinant;
	if (u < 0 || u > 1)
		return false;
	const float3 q = offset.Cross(ab);
	const float v = direction.Dot(q) / determinant;
	if (v < 0 || u + v > 1)
		return false;
	const float distance = ac.Dot(q) / determinant;
	if (distance < 0 || distance > hit.distance)
		return false;
	hit.distance = distance;
	hit.normal = ab.Cross(ac) * (determinant >= 0 ? 1.f : -1.f);
	hit.triangle = int(triangle);
	hit.uv = a.texCoords * (1 - u - v) + b.texCoords * u + c.texCoords * v;
	return true;
}

void MeshQueries::Invalidate()
{
	spatialIndex.indexed = nullptr;
}

bool MeshQueries::Occluded(GameObject* root, const float3& from, const float3& to, std::function<bool(GameObject*)> blocks)
{
	Query query{};
	query.ray = {from, to - from};
	query.distance = .9999f;
	query.mask = ~0u;
	query.triangles = true;
	query.blocks = std::move(blocks);
	spatialIndex.Run(root, query);
	return query.blocked;
}

int MeshQueries::Cast(GameObject* root, const Scripts::RayQuery& request, const Scripts::RayResult** results)
{
	thread_local std::vector<Scripts::RayResult> output;
	thread_local Query query;
	output.clear();
	*results = output.data();
	query.ray = {float3(request.origin), float3(request.direction)};
	query.distance = request.distance;
	query.mask = unsigned(request.mask);
	query.triangles = request.target == 2;
	query.capacity = size_t(request.capacity);
	query.found.clear();
	if (query.distance < 0 || !query.mask || !query.ray.direction.LengthSq())
		return 0;
	spatialIndex.Run(root, query);
	for (const Found& match : query.found)
	{
		if (output.size() == query.capacity)
			break;
		const Hit& hit = match.hit;
		const float3 point = query.ray.At(hit.distance);
		output.push_back({match.owner->uuid.c_str(), "", hit.distance, {point.x, point.y, point.z}, {hit.normal.x, hit.normal.y, hit.normal.z},
			{hit.uv.x, hit.uv.y}, hit.triangle});
	}
	*results = output.data();
	return int(output.size());
}

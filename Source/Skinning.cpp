#include "ComponentMeshRenderer.h"
#include "ComponentAnimator.h"
#include "AnimationPose.h"
#include "SkinningGPU.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ResourceMesh.h"
#include "GameObject.h"
#include <execution>
#include <exception>

namespace
{
	struct PaletteEntry
	{
		float4x4 matrix, normal;
		Quat rotation, dual;
		bool rigid = false;
	};

	Quat Accumulate(Quat sum, Quat q, float scale)
	{
		return Quat(sum.x + q.x * scale, sum.y + q.y * scale, sum.z + q.z * scale, sum.w + q.w * scale);
	}

	PaletteEntry MakeEntry(const float4x4& matrix, bool dual)
	{
		PaletteEntry entry;
		entry.matrix = matrix;
		float4x4 inverse = matrix;
		entry.normal = inverse.Inverse(1e-10f) ? inverse.Transposed() : matrix;
		if (!dual)
			return entry;
		entry.rigid = fabsf(matrix.Determinant3() - 1) < .0001f;
		for (int i = 0; i < 3; ++i)
		{
			if (fabsf(matrix.Col3(i).LengthSq() - 1) > .0001f)
				entry.rigid = false;
		}
		if (entry.rigid)
		{
			entry.rotation = Quat(matrix).Normalized();
			float3 t = matrix.TranslatePart();
			entry.dual = Quat(t.x * .5f, t.y * .5f, t.z * .5f, 0) * entry.rotation;
		}
		return entry;
	}

	void Deform(Vertex& vertex, const Animation::Influence& influence, const std::vector<PaletteEntry>& palette, bool dual)
	{
		const float3 sourceTangent = vertex.tangent.xyz();
		const float3 sourceBitangent = vertex.normal.Cross(sourceTangent) * vertex.tangent.w;
		float3 tangent = float3::zero;
		float3 bitangent = float3::zero;
		if (influence.weights[0] == 0)
		{
			vertex.position = palette.back().matrix.TransformPos(vertex.position);
			vertex.normal = palette.back().normal.TransformDir(vertex.normal);
			tangent = palette.back().matrix.TransformDir(sourceTangent);
			bitangent = palette.back().matrix.TransformDir(sourceBitangent);
		}
		else
		{
			Quat real(0, 0, 0, 0), offset(0, 0, 0, 0);
			float3 position = float3::zero, normal = float3::zero;
			for (int j = 0; j < 8 && influence.weights[j] > 0; ++j)
			{
				const PaletteEntry& joint = palette[influence.joints[j]];
				float weight = influence.weights[j];
				position += joint.matrix.TransformPos(vertex.position) * weight;
				normal += joint.normal.TransformDir(vertex.normal) * weight;
				tangent += joint.matrix.TransformDir(sourceTangent) * weight;
				bitangent += joint.matrix.TransformDir(sourceBitangent) * weight;
				dual = dual && joint.rigid;
				if (!dual)
					continue;
				if (real.Dot(joint.rotation) < 0)
					weight = -weight;
				real = Accumulate(real, joint.rotation, weight);
				offset = Accumulate(offset, joint.dual, weight);
			}
			if (dual && real.LengthSq() > 1e-10f)
			{
				Quat translation = Accumulate(Quat(0, 0, 0, 0), offset * real.Conjugated(), 2.f / real.LengthSq());
				real = real.Normalized();
				position = real * vertex.position + float3(translation.x, translation.y, translation.z);
				normal = real * vertex.normal;
				tangent = real * sourceTangent;
				bitangent = real * sourceBitangent;
			}
			vertex.position = position;
			vertex.normal = normal;
		}
		if (vertex.normal.LengthSq() > 1e-12f)
			vertex.normal.Normalize();
		tangent -= vertex.normal * tangent.Dot(vertex.normal);
		if (tangent.LengthSq() <= 1e-12f)
		{
			tangent = fabsf(vertex.normal.x) < .9f ? float3::unitX : float3::unitY;
			tangent -= vertex.normal * tangent.Dot(vertex.normal);
		}
		tangent.Normalize();
		const float sign = vertex.normal.Cross(tangent).Dot(bitangent) < 0.f ? -1.f : 1.f;
		vertex.tangent = float4(tangent, sign);
	}
}

void Animation::PoseVertices(std::vector<Vertex>& vertices, const Skin& skin, const std::vector<float4x4>& world, const Clip* clip, float time)
{
	if (clip)
	{
		for (const std::pair<const std::string, std::vector<Animation::Delta>>& nameEntry : skin.shapes)
		{
			const std::string& name = nameEntry.first;
			const std::vector<Animation::Delta>& deltas = nameEntry.second;
			std::map<std::string, std::vector<Animation::Key<float>>>::const_iterator curve = clip->shapes.find(name);
			if (curve == clip->shapes.end())
				continue;
			float weight = SampleCurve(curve->second, time);
			for (const Animation::Delta& delta : deltas)
			{
				Vertex& vertex = vertices.at(delta.vertex);
				vertex.position += delta.position * weight;
				vertex.normal += delta.normal * weight;
				vertex.tangent += float4(delta.tangent * weight, 0.f);
			}
		}
	}
	std::vector<PaletteEntry> palette;
	palette.reserve(skin.joints.size() + 1);
	for (const Animation::Joint& joint : skin.joints)
		palette.push_back(MakeEntry(world.at(joint.bone) * joint.inverseBind, false));
	palette.push_back(MakeEntry(world.at(skin.node), false));
	const Influence rigid;
	for (size_t i = 0; i < vertices.size(); ++i)
	{
		const Animation::Influence& influence = skin.influences.empty() ? rigid : skin.influences.at(i);
		for (size_t j = 0; j < 8 && influence.weights[j] > 0; ++j)
		{
			if (influence.joints[j] >= skin.joints.size())
				throw std::runtime_error("Invalid skin joint.");
		}
		Deform(vertices[i], influence, palette, false);
	}
}

struct SkinInstance
{
	Meshe posed;
	std::vector<PaletteEntry> palette;
	std::vector<Graphics::VertexData> stream, inputs;
	std::vector<Graphics::JointData> joints;
	std::vector<AABB> boxes;
	const Animation::Skin* bindingData = nullptr;
	bool dual = false, evaluated = false, cpu = false;
	bool sourceUploaded[Graphics::framesInFlight]{};
	bool verticesDirty[Graphics::framesInFlight]{};
	std::map<std::string, float> previousMorphs;
	std::vector<uint32_t> pairs;
	Graphics::Handle geometry[Graphics::framesInFlight]{}, edges[Graphics::framesInFlight]{};
	uint64_t generation = 0;
	uint64_t lastView = 0;
	uint64_t lastFrame[Graphics::framesInFlight]{}, lastEdgeFrame[Graphics::framesInFlight]{};
	uint64_t submitted[Graphics::framesInFlight]{}, outlined[Graphics::framesInFlight]{};
	std::shared_ptr<const Animation::Rig> rig;
	const ComponentAnimator* source = nullptr;

	~SkinInstance()
	{
		for (Graphics::Handle handle : geometry)
			Graphics::Destroy(handle);
		for (Graphics::Handle handle : edges)
			Graphics::Destroy(handle);
	}

	void Update(const Meshe& mesh, const Animation::Skin& binding, const ComponentAnimator& animator,
		const ComponentAnimator::VisualPose* held = nullptr)
	{
		const std::vector<float4x4>& bones = held ? held->matrices : animator.matrices;
		const std::map<std::string, float>& weights = held ? held->morphs : animator.morphs;
		uint64_t revision = held ? held->generation : animator.generation;
		if (generation == revision && source == &animator && rig == animator.rig && bindingData == &binding &&
			cpu == animator.settings.value("cpuSkinning", false) && dual == animator.settings.value("dualQuaternion", false))
			return;
		cpu = animator.settings.value("cpuSkinning", false);
		if (rig != animator.rig || bindingData != &binding)
			boxes.clear();
		source = &animator;
		rig = animator.rig;
		generation = revision;
		bindingData = &binding;
		dual = animator.settings.value("dualQuaternion", false);
		const bool newSource = boxes.empty();
		const bool changedVertices = newSource || (!binding.shapes.empty() && previousMorphs != weights);
		if (evaluated || changedVertices)
			posed.vertices = mesh.vertices;
		if (newSource)
		{
			posed.indices = mesh.indices;
			posed.numFaces = mesh.numFaces;
			for (bool& uploaded : sourceUploaded)
				uploaded = false;
		}
		if (evaluated || changedVertices)
		{
			for (const std::pair<const std::string, std::vector<Animation::Delta>>& nameEntry : binding.shapes)
			{
				const std::string& name = nameEntry.first;
				const std::vector<Animation::Delta>& deltas = nameEntry.second;
				std::map<std::string, float>::const_iterator it = weights.find(name);
				if (it == weights.end() || it->second == 0)
					continue;
				for (const Animation::Delta& d : deltas)
				{
					Vertex& vertex = posed.vertices[d.vertex];
					vertex.position += d.position * it->second;
					vertex.normal += d.normal * it->second;
					vertex.tangent += float4(d.tangent * it->second, 0.f);
				}
			}
		}
		evaluated = false;
		palette.clear();
		for (const Animation::Joint& joint : binding.joints)
		{
			palette.push_back(MakeEntry(bones[joint.bone] * joint.inverseBind, dual));
		}
		palette.push_back(MakeEntry(bones[binding.node], dual));
		joints.resize(palette.size());
		for (size_t j = 0; j < joints.size(); ++j)
		{
			std::copy_n(palette[j].matrix.ptr(), 12, joints[j].position);
			std::copy_n(palette[j].normal.ptr(), 12, joints[j].normal);
		}
		if (changedVertices)
		{
			for (bool& dirty : verticesDirty)
				dirty = true;
			if (!binding.shapes.empty())
				previousMorphs = weights;
			boxes.resize(palette.size());
			for (AABB& box : boxes)
				box.SetNegativeInfinity();
			inputs.resize(posed.vertices.size());
			for (size_t i = 0; i < posed.vertices.size(); ++i)
			{
				Vertex& v = posed.vertices[i];
				const Animation::Influence& inf = binding.influences[i];
				if (!inf.weights[0])
					boxes.back().Enclose(v.position);
				for (int k = 0; k < 8 && inf.weights[k] > 0; ++k)
					boxes[inf.joints[k]].Enclose(v.position);
				inputs[i] = v.Data();
			}
		}
		posed.localAABB.SetNegativeInfinity();
		for (size_t i = 0; i < boxes.size(); ++i)
		{
			if (!boxes[i].IsFinite())
				continue;
			posed.localAABB.Enclose(MathGeoLibUtilities::AffineBounds(boxes[i], palette[i].matrix));
		}
		if (dual)
			EvaluateCPU();
		for (uint64_t& value : submitted)
			value = 0;
		for (uint64_t& value : outlined)
			value = 0;
	}

	void EvaluateCPU()
	{
		if (evaluated)
			return;
		evaluated = true;
		posed.localAABB.SetNegativeInfinity();
		stream.resize(posed.vertices.size());
		for (size_t i = 0; i < posed.vertices.size(); ++i)
		{
			Vertex& v = posed.vertices[i];
			Deform(v, bindingData->influences[i], palette, dual);
			posed.localAABB.Enclose(v.position);
			stream[i] = v.Data();
		}
	}
};

ComponentAnimator* ComponentMeshRenderer::ResolveSkin(ComponentAnimator* previous)
{
	if (!heldSkins.empty())
	{
		uint64_t frame = Graphics::FrameCount();
		std::erase_if(heldSkins, [frame](const std::pair<const int, std::shared_ptr<SkinInstance>>& entry)
		{
			return entry.second->lastView + 2 < frame;
		});
	}
	ComponentAnimator* animator = owner->parent ? owner->parent->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
	if (animator && animator->active && resource && resource->meshRenderer && !resource->meshRenderer->planDelete)
	{
		if (animator != previous)
			animator->Resolve();
		if (animator->rig && size_t(skinIndex) < animator->rig->skins.size())
		{
			const Animation::Skin& binding = animator->rig->skins[skinIndex];
			Meshe& mesh = resource->meshRenderer->mesh;
			if (binding.influences.size() == mesh.vertices.size())
			{
				if (!skin)
					skin = std::make_shared<SkinInstance>();
				return animator;
			}
		}
	}
	skin.reset();
	heldSkins.clear();
	return nullptr;
}

void ComponentMeshRenderer::UpdateSkin(const ComponentAnimator& animator)
{
	skin->Update(resource->meshRenderer->mesh, animator.rig->skins[skinIndex], animator);
	posedBounds = skin->posed.localAABB;
}

void ComponentMeshRenderer::PreparePose()
{
	if (ComponentAnimator* animator = ResolveSkin(nullptr))
		UpdateSkin(*animator);
}

void ComponentMeshRenderer::PreparePoses(std::span<ComponentMeshRenderer* const> meshes)
{
	// Scene traversal visits each renderer once. Resolve resources and retire old GPU
	// handles on the owning thread before sharing the read-only animator poses.
	struct Work
	{
		ComponentMeshRenderer* mesh;
		const ComponentAnimator* animator;
		std::exception_ptr error;
	};
	const bool parallel = meshes.size() >= 64;
	std::vector<Work> work;
	if (parallel)
		work.reserve(meshes.size());
	ComponentAnimator* previous = nullptr;
	for (ComponentMeshRenderer* mesh : meshes)
	{
		previous = mesh->ResolveSkin(previous);
		if (!previous)
			continue;
		if (parallel)
			work.push_back({mesh, previous, {}});
		else
			mesh->UpdateSkin(*previous);
	}
	if (work.empty())
		return;
	std::for_each(std::execution::par, work.begin(), work.end(), [](Work& task)
	{
		try
		{
			task.mesh->UpdateSkin(*task.animator);
		}
		catch (...)
		{
			task.error = std::current_exception();
		}
	});
	for (const Work& task : work)
		if (task.error)
			std::rethrow_exception(task.error);
}

SkinInstance* ComponentMeshRenderer::HeldPose(int rate, AABB& bounds)
{
	if (!skin || !resource || !resource->meshRenderer || rate <= 0)
		return nullptr;
	ComponentAnimator* animator = owner->parent ? owner->parent->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
	// An isolated capture may already have supplied an independent set of bone matrices.
	if (!animator || !animator->rig || skin->generation != animator->generation || skin->source != animator)
		return nullptr;
	std::shared_ptr<SkinInstance>& held = heldSkins[rate];
	if (!held)
		held = std::make_shared<SkinInstance>();
	const ComponentAnimator::VisualPose& pose = animator->HeldPose(rate);
	held->Update(resource->meshRenderer->mesh, *skin->bindingData, *animator, &pose);
	held->lastView = Graphics::FrameCount();
	bounds = held->posed.localAABB;
	return held.get();
}

const Meshe* ComponentMeshRenderer::VisualMesh()
{
	if (!resource || !resource->meshRenderer || resource->meshRenderer->planDelete)
		return nullptr;
	if (skinIndex >= 0)
		PreparePose();
	if (skin)
		skin->EvaluateCPU();
	return skin ? &skin->posed : &resource->meshRenderer->mesh;
}

Graphics::Handle ComponentMeshRenderer::Geometry(SkinInstance* visualPose)
{
	SkinInstance* selected = visualPose ? visualPose : skin.get();
	if (!selected)
		return resource->meshRenderer->Geometry();
	uint32_t slot = Graphics::FrameSlot();
	if (!selected->submitted[slot])
	{
		if (selected->lastFrame[slot] == Graphics::FrameCount() + 1)
		{
			Graphics::Destroy(selected->geometry[slot]);
			selected->geometry[slot] = {};
		}
		selected->lastFrame[slot] = Graphics::FrameCount() + 1;
		if (selected->cpu || selected->dual ||
			!Graphics::ComputeSkin(selected->geometry[slot], selected->inputs, selected->posed.indices, selected->bindingData->influences,
				selected->joints, !selected->sourceUploaded[slot], selected->verticesDirty[slot]))
		{
			selected->EvaluateCPU();
			Graphics::StreamMesh(selected->geometry[slot], selected->stream, selected->posed.indices);
			selected->sourceUploaded[slot] = false;
		}
		else
		{
			selected->sourceUploaded[slot] = true;
			selected->verticesDirty[slot] = false;
		}
		selected->submitted[slot] = selected->generation;
	}
	return selected->geometry[slot];
}

Graphics::Handle ComponentMeshRenderer::Edges(SkinInstance* visualPose)
{
	SkinInstance* selected = visualPose ? visualPose : skin.get();
	if (!selected)
		return resource->meshRenderer->Edges();
	uint32_t slot = Graphics::FrameSlot();
	if (!selected->outlined[slot])
	{
		selected->EvaluateCPU();
		std::vector<unsigned int>& indices = selected->posed.indices;
		std::vector<unsigned int>& lines = selected->pairs;
		lines.clear();
		for (size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			unsigned int a = indices[i], b = indices[i + 1], c = indices[i + 2];
			lines.insert(lines.end(), {a, b, b, c, c, a});
		}
		if (selected->lastEdgeFrame[slot] == Graphics::FrameCount() + 1)
		{
			Graphics::Destroy(selected->edges[slot]);
			selected->edges[slot] = {};
		}
		selected->lastEdgeFrame[slot] = Graphics::FrameCount() + 1;
		Graphics::StreamMesh(selected->edges[slot], selected->stream, lines);
		selected->outlined[slot] = selected->generation;
	}
	return selected->edges[slot];
}

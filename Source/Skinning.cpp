#include "ComponentMeshRenderer.h"
#include "ComponentAnimator.h"
#include "SkinningGPU.h"
#include "ResourceMesh.h"
#include "GameObject.h"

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

	PaletteEntry MakeEntry(const float4x4& matrix)
	{
		PaletteEntry entry;
		entry.matrix = matrix;
		auto inverse = matrix;
		entry.normal = inverse.Inverse(1e-10f) ? inverse.Transposed() : matrix;
		entry.rigid = fabsf(matrix.Determinant3() - 1) < .0001f;
		for (int i = 0; i < 3; ++i)
		{
			if (fabsf(matrix.Col3(i).LengthSq() - 1) > .0001f) entry.rigid = false;
		}
		if (entry.rigid)
		{
			entry.rotation = Quat(matrix).Normalized();
			auto t = matrix.TranslatePart();
			entry.dual = Quat(t.x * .5f, t.y * .5f, t.z * .5f, 0) * entry.rotation;
		}
		return entry;
	}

	void Deform(Vertex& vertex, const Animation::Influence& influence, const std::vector<PaletteEntry>& palette, bool dual)
	{
		if (influence.weights[0] == 0)
		{
			vertex.position = palette.back().matrix.TransformPos(vertex.position);
			vertex.normal = palette.back().normal.TransformDir(vertex.normal);
		}
		else
		{
			Quat real(0, 0, 0, 0), offset(0, 0, 0, 0);
			float3 position = float3::zero, normal = float3::zero;
			for (int j = 0; j < 8 && influence.weights[j] > 0; ++j)
			{
				auto& joint = palette[influence.joints[j]];
				float weight = influence.weights[j];
				position += joint.matrix.TransformPos(vertex.position) * weight;
				normal += joint.normal.TransformDir(vertex.normal) * weight;
				dual = dual && joint.rigid;
				if (!dual) continue;
				if (real.Dot(joint.rotation) < 0) weight = -weight;
				real = Accumulate(real, joint.rotation, weight);
				offset = Accumulate(offset, joint.dual, weight);
			}
			if (dual && real.LengthSq() > 1e-10f)
			{
				auto translation = Accumulate(Quat(0, 0, 0, 0), offset * real.Conjugated(), 2.f / real.LengthSq());
				real = real.Normalized();
				position = real * vertex.position + float3(translation.x, translation.y, translation.z);
				normal = real * vertex.normal;
			}
			vertex.position = position;
			vertex.normal = normal;
		}
		if (vertex.normal.LengthSq() > 1e-12f) vertex.normal.Normalize();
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
	std::vector<uint32_t> pairs;
	Graphics::Handle geometry[Graphics::framesInFlight]{}, edges[Graphics::framesInFlight]{};
	uint64_t generation = 0;
	uint64_t lastFrame[Graphics::framesInFlight]{}, lastEdgeFrame[Graphics::framesInFlight]{};
	uint64_t submitted[Graphics::framesInFlight]{}, outlined[Graphics::framesInFlight]{};
	std::shared_ptr<const Animation::Rig> rig;
	const ComponentAnimator* source = nullptr;

	~SkinInstance()
	{
		for (auto handle : geometry) Graphics::Destroy(handle);
		for (auto handle : edges) Graphics::Destroy(handle);
	}

	void Update(const Meshe& mesh, const Animation::Skin& binding, ComponentAnimator& animator)
	{
		if (generation == animator.generation && source == &animator && rig == animator.rig && bindingData == &binding &&
			cpu == animator.settings.value("cpuSkinning", false) && dual == animator.settings.value("dualQuaternion", false)) return;
		cpu = animator.settings.value("cpuSkinning", false);
		if (rig != animator.rig || bindingData != &binding) boxes.clear();
		source = &animator;
		rig = animator.rig;
		generation = animator.generation;
		bindingData = &binding;
		dual = animator.settings.value("dualQuaternion", false);
		bool newSource = boxes.empty() || !binding.shapes.empty();
		if (evaluated || newSource) posed.vertices = mesh.vertices;
		if (newSource)
		{
			posed.indices = mesh.indices;
			posed.numFaces = mesh.numFaces;
			for (auto& uploaded : sourceUploaded) uploaded = false;
		}
		evaluated = false;
		for (const auto& [name, deltas] : binding.shapes)
		{
			auto it = animator.morphs.find(name);
			if (it == animator.morphs.end() || it->second == 0) continue;
			for (auto& d : deltas)
			{
				posed.vertices[d.vertex].position += d.position * it->second;
				posed.vertices[d.vertex].normal += d.normal * it->second;
			}
		}
		palette.clear();
		for (auto& joint : binding.joints)
		{
			palette.push_back(MakeEntry(animator.matrices[joint.bone] * joint.inverseBind));
		}
		palette.push_back(MakeEntry(animator.matrices[binding.node]));
		joints.resize(palette.size());
		for (size_t j = 0; j < joints.size(); ++j)
		{
			std::copy_n(palette[j].matrix.ptr(), 12, joints[j].position);
			std::copy_n(palette[j].normal.ptr(), 12, joints[j].normal);
		}
		if (newSource)
		{
			boxes.resize(palette.size());
			for (auto& box : boxes) box.SetNegativeInfinity();
			inputs.resize(posed.vertices.size());
			for (size_t i = 0; i < posed.vertices.size(); ++i)
			{
				auto& v = posed.vertices[i];
				auto& inf = binding.influences[i];
				if (!inf.weights[0]) boxes.back().Enclose(v.position);
				for (int k = 0; k < 8 && inf.weights[k] > 0; ++k) boxes[inf.joints[k]].Enclose(v.position);
				inputs[i] = {{v.position.x, v.position.y, v.position.z}, {v.normal.x, v.normal.y, v.normal.z},
					{v.texCoords.x, v.texCoords.y}};
			}
		}
		posed.localAABB.SetNegativeInfinity();
		for (size_t i = 0; i < boxes.size(); ++i)
		{
			if (!boxes[i].IsFinite()) continue;
			float3 corners[8];
			boxes[i].GetCornerPoints(corners);
			for (auto v : corners) posed.localAABB.Enclose(palette[i].matrix.TransformPos(v));
		}
		if (dual) EvaluateCPU();
		for (auto& value : submitted) value = 0;
		for (auto& value : outlined) value = 0;
	}

	void EvaluateCPU()
	{
		if (evaluated) return;
		evaluated = true;
		posed.localAABB.SetNegativeInfinity();
		stream.resize(posed.vertices.size());
		for (size_t i = 0; i < posed.vertices.size(); ++i)
		{
			auto& v = posed.vertices[i];
			Deform(v, bindingData->influences[i], palette, dual);
			posed.localAABB.Enclose(v.position);
			stream[i] = {{v.position.x, v.position.y, v.position.z}, {v.normal.x, v.normal.y, v.normal.z},
				{v.texCoords.x, v.texCoords.y}};
		}
	}
};

void ComponentMeshRenderer::PreparePose()
{
	auto* animator = owner->parent ? owner->parent->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
	if (animator && animator->active && resource && resource->meshRenderer && !resource->meshRenderer->planDelete)
	{
		animator->Resolve();
		if (animator->rig && size_t(skinIndex) < animator->rig->skins.size())
		{
			auto& binding = animator->rig->skins[skinIndex];
			auto& mesh = resource->meshRenderer->mesh;
			if (binding.influences.size() == mesh.vertices.size())
			{
				if (!skin) skin = std::make_shared<SkinInstance>();
				skin->Update(mesh, binding, *animator);
				posedBounds = skin->posed.localAABB;
				return;
			}
		}
	}
	skin.reset();
}

const Meshe* ComponentMeshRenderer::VisualMesh()
{
	if (!resource || !resource->meshRenderer || resource->meshRenderer->planDelete) return nullptr;
	if (skinIndex >= 0) PreparePose();
	if (skin) skin->EvaluateCPU();
	return skin ? &skin->posed : &resource->meshRenderer->mesh;
}

Graphics::Handle ComponentMeshRenderer::Geometry()
{
	if (!skin) return resource->meshRenderer->Geometry();
	auto slot = Graphics::FrameSlot();
	if (!skin->submitted[slot])
	{
		if (skin->lastFrame[slot] == Graphics::FrameCount() + 1)
		{
			Graphics::Destroy(skin->geometry[slot]);
			skin->geometry[slot] = {};
		}
		skin->lastFrame[slot] = Graphics::FrameCount() + 1;
		if (skin->cpu || skin->dual || !Graphics::ComputeSkin(skin->geometry[slot], skin->inputs, skin->posed.indices,
			skin->bindingData->influences, skin->joints, !skin->sourceUploaded[slot]))
		{
			skin->EvaluateCPU();
			Graphics::StreamMesh(skin->geometry[slot], skin->stream, skin->posed.indices);
			skin->sourceUploaded[slot] = false;
		}
		else skin->sourceUploaded[slot] = true;
		skin->submitted[slot] = skin->generation;
	}
	return skin->geometry[slot];
}

Graphics::Handle ComponentMeshRenderer::Edges()
{
	if (!skin) return resource->meshRenderer->Edges();
	auto slot = Graphics::FrameSlot();
	if (!skin->outlined[slot])
	{
		skin->EvaluateCPU();
		auto& indices = skin->posed.indices;
		auto& lines = skin->pairs;
		lines.clear();
		for (size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
			lines.insert(lines.end(), {a, b, b, c, c, a});
		}
		if (skin->lastEdgeFrame[slot] == Graphics::FrameCount() + 1)
		{
			Graphics::Destroy(skin->edges[slot]);
			skin->edges[slot] = {};
		}
		skin->lastEdgeFrame[slot] = Graphics::FrameCount() + 1;
		Graphics::StreamMesh(skin->edges[slot], skin->stream, lines);
		skin->outlined[slot] = skin->generation;
	}
	return skin->edges[slot];
}

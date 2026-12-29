// Included in the Vulkan backend after the target and mesh implementations.
namespace
{
	std::unique_ptr<StoragePipeline> rayPipeline;

	VkDeviceAddress DeviceAddress(const Buffer& buffer)
	{
		VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
		info.buffer = buffer.buffer;
		return vkGetBufferDeviceAddress(device, &info);
	}

	struct Acceleration : Resource
	{
		Buffer data;
		VkAccelerationStructureKHR structure{};
		VkDeviceAddress address{};
		VkDeviceSize bytes{};
		uint64_t built{};

		~Acceleration() override
		{
			if (structure) destroyAcceleration(device, structure, nullptr);
		}

		void Create(VkDeviceSize length, VkAccelerationStructureTypeKHR type)
		{
			bytes = length;
			data.Create(bytes, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
				VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, Buffer::Access::Device);
			VkAccelerationStructureCreateInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
			info.buffer = data.buffer;
			info.type = type;
			info.size = length;
			Check(createAcceleration(device, &info, nullptr, &structure), "Create ray acceleration structure");
			VkAccelerationStructureDeviceAddressInfoKHR query{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
			query.accelerationStructure = structure;
			address = accelerationAddress(device, &query);
		}
	};

	void RayBarrier(VkPipelineStageFlags src, VkAccessFlags writes, VkPipelineStageFlags dst, VkAccessFlags reads)
	{
		VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
		barrier.srcAccessMask = writes;
		barrier.dstAccessMask = reads;
		vkCmdPipelineBarrier(commands, src, dst, 0, 1, &barrier, 0, nullptr, 0, nullptr);
	}

	constexpr auto buildStage = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
	constexpr auto buildRead = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
	constexpr auto buildWrite = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;

	struct RayScratch : Resource
	{
		Buffer buffer;
		VkDeviceAddress aligned{};
		VkDeviceSize capacity{};
	};

	struct HitMaterial
	{
		RayMap albedo, emission;
		uint64_t vertices, indices;
	};
	static_assert(sizeof(HitMaterial) == 624 && sizeof(VertexData) == 72 && sizeof(RayParameters) == 528);

	// Each camera owns one output and one build workspace per flight slot.
	// Frame fences protect mapped writes. Old history can still be read by the most recent flight.
	struct RayFrame : Resource
	{
		Buffer result, uniform;
		std::unique_ptr<Buffer> instances, materials;
		std::unique_ptr<Resource> top;
		std::unique_ptr<RayScratch> scratch;
		size_t capacity{};
		VkDeviceSize bytes{};
		VkDescriptorPool pool{};
		VkDescriptorSet set{};
		uint64_t serial{};

		~RayFrame() override
		{
			if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
		}

		void Create(VkDeviceSize length)
		{
			bytes = length;
			result.Create(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Device);
			uniform.Create(sizeof(RayParameters), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Access::Write);
			const VkDescriptorPoolSize sizes[] = {
				{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
				{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1}};
			VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
			info.maxSets = 1;
			info.poolSizeCount = uint32_t(std::size(sizes));
			info.pPoolSizes = sizes;
			Check(vkCreateDescriptorPool(device, &info, nullptr, &pool), "Ray descriptor pool");
			VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
			alloc.descriptorPool = pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &rayPipeline->set;
			Check(vkAllocateDescriptorSets(device, &alloc, &set), "Ray descriptors");
		}

		VkDeviceAddress Build(std::unique_ptr<Resource>& owner, const VkAccelerationStructureGeometryKHR& geometry,
			uint32_t count, bool dynamic)
		{
			VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
			info.type = geometry.geometryType == VK_GEOMETRY_TYPE_INSTANCES_KHR ?
				VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
			info.flags = dynamic ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR :
				VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
			info.geometryCount = 1;
			info.pGeometries = &geometry;
			auto* target = static_cast<Acceleration*>(owner.get());
			if (target && (!dynamic || target->built == current.serial)) return target->address;
			VkAccelerationStructureBuildSizesInfoKHR size{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
			accelerationSizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &size);
			if (!target || target->bytes < size.accelerationStructureSize)
			{
				if (owner) retiring.push_back(std::move(owner));
				auto fresh = std::make_unique<Acceleration>();
				fresh->Create(size.accelerationStructureSize, info.type);
				target = fresh.get();
				owner = std::move(fresh);
			}
			if (!scratch || scratch->capacity < size.buildScratchSize)
			{
				if (scratch) retiring.push_back(std::move(scratch));
				auto fresh = std::make_unique<RayScratch>();
				const VkDeviceSize alignment = rayLimits.minAccelerationStructureScratchOffsetAlignment;
				fresh->capacity = size.buildScratchSize;
				fresh->buffer.Create(size.buildScratchSize + alignment, VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
					VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Device);
				fresh->aligned = (DeviceAddress(fresh->buffer) + alignment - 1) & ~(alignment - 1);
				scratch = std::move(fresh);
			}
			info.dstAccelerationStructure = target->structure;
			info.scratchData.deviceAddress = scratch->aligned;
			VkAccelerationStructureBuildRangeInfoKHR range{count};
			const auto* ranges = &range;
			buildAcceleration(commands, 1, &info, &ranges);
			// Serialize scratch reuse and make each BLAS visible to the TLAS build.
			RayBarrier(buildStage, buildWrite, buildStage, buildRead | buildWrite);
			target->built = current.serial;
			return target->address;
		}

		bool Assemble(std::span<const RayInstance> items)
		{
			if (capacity < items.size())
			{
				auto collection = std::make_unique<Buffer>();
				auto surfaces = std::make_unique<Buffer>();
				collection->Create(items.size() * sizeof(VkAccelerationStructureInstanceKHR), RayInputFlags(), Buffer::Access::Write);
				surfaces->Create(items.size() * sizeof(HitMaterial), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Write);
				instances = std::move(collection);
				materials = std::move(surfaces);
				capacity = items.size();
			}
			uint32_t count = 0;
			for (const auto& item : items)
			{
				auto* mesh = Find<Mesh>(item.mesh);
				if (!mesh || !mesh->vertices) continue;
				const auto primitives = (mesh->indices ? mesh->indices : mesh->vertices) / 3;
				if (!primitives || primitives > rayLimits.maxPrimitiveCount) continue;
				VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
				geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
				auto& triangles = geometry.geometry.triangles;
				triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
				triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
				triangles.maxVertex = mesh->vertices - 1;
				triangles.vertexStride = sizeof(VertexData);
				triangles.vertexData.deviceAddress = DeviceAddress(mesh->data);
				triangles.indexType = mesh->indices ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_NONE_KHR;
				if (mesh->indices) triangles.indexData.deviceAddress = triangles.vertexData.deviceAddress + mesh->indexOffset;
				VkAccelerationStructureInstanceKHR entry{};
				memcpy(&entry.transform, item.transform, sizeof entry.transform);
				entry.mask = uint8_t(item.mask);
				entry.instanceCustomIndex = count;
				if (item.albedo.parameters[0] <= 0) entry.flags = VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
				entry.accelerationStructureReference = Build(mesh->acceleration, geometry, primitives, mesh->streamSlot != framesInFlight);
				static_cast<VkAccelerationStructureInstanceKHR*>(instances->mapped)[count] = entry;
				auto& surface = static_cast<HitMaterial*>(materials->mapped)[count];
				static_assert(offsetof(HitMaterial, vertices) == sizeof(RayInstance) - offsetof(RayInstance, albedo));
				surface.albedo = item.albedo;
				surface.emission = item.emission;
				surface.vertices = triangles.vertexData.deviceAddress;
				surface.indices = triangles.indexData.deviceAddress;
				++count;
			}
			if (!count) return false;
			Check(vmaFlushAllocation(allocator, instances->memory, 0, VK_WHOLE_SIZE), "Publish ray instances");
			Check(vmaFlushAllocation(allocator, materials->memory, 0, VK_WHOLE_SIZE), "Publish ray hit materials");
			VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
			geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
			geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
			geometry.geometry.instances.data.deviceAddress = DeviceAddress(*instances);
			Build(top, geometry, count, true);
			return true;
		}

		void Dispatch(VkImageView depth, RayParameters& params, RayFrame* old)
		{
			if (!old || old == this) params.history = 0;
			uniform.Write(&params, sizeof params);
			auto* tlas = static_cast<Acceleration*>(top.get());
			VkWriteDescriptorSetAccelerationStructureKHR acceleration{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
			acceleration.accelerationStructureCount = 1;
			acceleration.pAccelerationStructures = &tlas->structure;
			VkDescriptorImageInfo image{nullptr, depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			VkDescriptorBufferInfo buffers[] = {{materials->buffer, 0, VK_WHOLE_SIZE}, {result.buffer, 0, bytes},
				{params.history ? old->result.buffer : result.buffer, 0, bytes}, {uniform.buffer, 0, sizeof params}};
			VkWriteDescriptorSet writes[6]{};
			for (uint32_t i = 0; i < 6; ++i)
			{
				auto& write = writes[i];
				write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				write.dstSet = set;
				write.dstBinding = i;
				write.descriptorCount = 1;
				if (!i)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
					write.pNext = &acceleration;
				}
				else if (i == 1)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
					write.pImageInfo = &image;
				}
				else
				{
					write.descriptorType = i == 5 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
					write.pBufferInfo = &buffers[i - 2];
				}
			}
			vkUpdateDescriptorSets(device, uint32_t(std::size(writes)), writes, 0, nullptr);
			RayBarrier(buildStage, buildWrite, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, buildRead);
			vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, rayPipeline->pipeline);
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, rayPipeline->layout, 0, 1, &set, 0, nullptr);
			vkCmdDispatch(commands, (params.width + 7) / 8, (params.height + 7) / 8, 1);
			RayBarrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
		}
	};

	VkDescriptorBufferInfo RayBuffer(Handle handle)
	{
		auto* frame = Find<RayFrame>(handle);
		if (!frame) return {};
		return {frame->result.buffer, 0, frame->bytes};
	}
}

bool RayQueriesSupported()
{
	return rayQueries;
}

Handle TraceLighting(Handle depth, std::span<const RayInstance> items, RayParameters& params, RayHistory& history)
{
	RequireOwner();
	auto* input = Find<Texture>(depth);
	const VkDeviceSize bytes = uint64_t(params.width) * params.height * 32;
	if (!rayQueries || !input || !Recording() || !activeTarget || items.empty() || !bytes ||
		items.size() > rayLimits.maxInstanceCount || items.size() > 0xffffff ||
		items.size_bytes() > properties.limits.maxStorageBufferRange || bytes > properties.limits.maxStorageBufferRange) return 0;
	if (!rayPipeline)
	{
		auto pipeline = std::make_unique<StoragePipeline>();
		VkDescriptorSetLayoutBinding bindings[] = {
			{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT}};
		pipeline->Create(rayLightingSpirv, sizeof rayLightingSpirv, "Trace", VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, false, bindings);
		rayPipeline = std::move(pipeline);
	}
	auto& handle = history.output[slot];
	auto* frame = Find<RayFrame>(handle);
	if (!frame || frame->bytes != bytes || frame->serial == current.serial)
	{
		auto fresh = std::make_unique<RayFrame>();
		fresh->Create(bytes);
		Destroy(handle);
		frame = fresh.get();
		handle = Store(std::move(fresh));
	}
	auto parent = activeHandle;
	auto area = activeArea;
	EndTarget();
	bool ready = false;
	try
	{
		// Uploaded indices and skinned positions precede this command list on the same queue.
		RayBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT, buildStage | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | buildRead);
		frame->serial = current.serial;
		ready = frame->Assemble(items);
		if (ready) frame->Dispatch(input->depth.view, params, Find<RayFrame>(history.output[history.lastSlot]));
	}
	catch (...)
	{
		ResumeTarget(parent, area);
		throw;
	}
	ResumeTarget(parent, area);
	history.width = params.width;
	history.height = params.height;
	history.lastSlot = slot;
	return ready ? handle : 0;
}

// Included in the Vulkan backend after the target and mesh implementations.
namespace
{
	std::unique_ptr<StoragePipeline> rayPipeline, rayFilterPipeline;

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
			if (structure)
				destroyAcceleration(device, structure, nullptr);
		}

		void Create(VkDeviceSize length, VkAccelerationStructureTypeKHR type)
		{
			bytes = length;
			data.Create(bytes, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
				Buffer::Access::Device);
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

	constexpr VkPipelineStageFlagBits buildStage = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
	constexpr VkAccessFlagBits buildRead = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
	constexpr VkAccessFlagBits buildWrite = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;

	struct RayScratch : Resource
	{
		Buffer buffer;
		VkDeviceAddress aligned{};
		VkDeviceSize capacity{};
	};

	// A displaced mesh can have different poses for two instances of the
	// same source geometry. Keep its stream and BLAS together per flight.
	struct RayStream : Resource
	{
		Buffer vertices;
		VkDeviceSize capacity{};
		std::unique_ptr<Resource> acceleration;
	};

	struct HitMaterial
	{
		RayMap albedo, emission, factors;
		uint64_t vertices, indices;
	};
	static_assert(sizeof(HitMaterial) == 928 && sizeof(VertexData) == 72 && sizeof(RayParameters) == 2832);

	// Each camera owns one output and one build workspace per flight slot.
	// Frame fences protect mapped writes. Old history can still be read by the most recent flight.
	struct RayFrame : Resource
	{
		Buffer result, uniform;
		std::unique_ptr<Buffer> instances, materials;
		std::unique_ptr<Resource> top;
		std::vector<std::unique_ptr<RayStream>> streams;
		std::vector<VkAccelerationStructureInstanceKHR> lastInstances;
		std::array<VkDescriptorImageInfo, rayTextureCount> images{};
		uint32_t imageCount = 0;
		std::unique_ptr<RayScratch> scratch;
		size_t capacity{};
		VkDeviceSize bytes{};
		VkDescriptorPool pool{};
		VkDescriptorSet set{};
		uint64_t serial{};

		~RayFrame() override
		{
			if (pool)
				vkDestroyDescriptorPool(device, pool, nullptr);
		}

		void Create(VkDeviceSize length)
		{
			bytes = length;
			result.Create(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Device);
			uniform.Create(sizeof(RayParameters), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Access::Write);
			const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1},
				{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, rayTextures ? rayTextureCount + 3 : 3}, {VK_DESCRIPTOR_TYPE_SAMPLER, 2},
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

		VkDeviceAddress Build(
			std::unique_ptr<Resource>& owner, const VkAccelerationStructureGeometryKHR& geometry, uint32_t count, bool dynamic)
		{
			VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
			info.type = geometry.geometryType == VK_GEOMETRY_TYPE_INSTANCES_KHR ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR
																				: VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
			info.flags =
				dynamic ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
			info.geometryCount = 1;
			info.pGeometries = &geometry;
			Graphics::Acceleration* target = static_cast<Acceleration*>(owner.get());
			if (target && (!dynamic || target->built == current.serial))
				return target->address;
			VkAccelerationStructureBuildSizesInfoKHR size{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
			accelerationSizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &size);
			if (!target || target->bytes < size.accelerationStructureSize)
			{
				if (owner)
					retiring.push_back(std::move(owner));
				std::unique_ptr<Graphics::Acceleration> fresh = std::make_unique<Acceleration>();
				fresh->Create(size.accelerationStructureSize, info.type);
				target = fresh.get();
				owner = std::move(fresh);
			}
			if (!scratch || scratch->capacity < size.buildScratchSize)
			{
				if (scratch)
					retiring.push_back(std::move(scratch));
				std::unique_ptr<Graphics::RayScratch> fresh = std::make_unique<RayScratch>();
				const VkDeviceSize alignment = rayLimits.minAccelerationStructureScratchOffsetAlignment;
				fresh->capacity = size.buildScratchSize;
				fresh->buffer.Create(size.buildScratchSize + alignment,
					VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Device);
				fresh->aligned = (DeviceAddress(fresh->buffer) + alignment - 1) & ~(alignment - 1);
				scratch = std::move(fresh);
			}
			info.dstAccelerationStructure = target->structure;
			info.scratchData.deviceAddress = scratch->aligned;
			VkAccelerationStructureBuildRangeInfoKHR range{count};
			const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
			buildAcceleration(commands, 1, &info, &ranges);
			// Serialize scratch reuse and make each BLAS visible to the TLAS build.
			RayBarrier(buildStage, buildWrite, buildStage, buildRead | buildWrite);
			target->built = current.serial;
			return target->address;
		}

		void BindMap(RayMap& map, Handle handle)
		{
			if (!handle || !rayTextures)
				return;
			const Graphics::Texture* texture = Find<Texture>(handle);
			// Only immutable imported textures can participate. Render targets have
			// their own layouts and HDR panoramas use the scaled CPU fallback.
			if (!texture || texture->depth.view || texture->hdr || texture->generated ||
				texture->color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
				return;
			const VkImageView view = map.parameters[3] == 1 ? texture->color.view : texture->color.shaded;
			if (!view)
				return;
			uint32_t index = 0;
			while (index < imageCount && images[index].imageView != view)
				++index;
			if (index == images.size())
				return;
			if (index == imageCount)
			{
				images[index] = {nullptr, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				++imageCount;
			}
			if (texture->sampler == nearestSampler || texture->sampler == nearestClamp)
				map.parameters[2] += 32;
			map.parameters[3] = -float(index + 1);
		}

		void PrepareStreams(std::span<const RaySurfaceDraw> draws)
		{
			streams.resize(draws.size());
			for (size_t i = 0; i < draws.size(); ++i)
			{
				const Graphics::RaySurfaceDraw& draw = draws[i];
				Graphics::Mesh* mesh = Find<Mesh>(draw.mesh);
				if (!mesh || mesh->vertices < 3)
					continue;
				const VkDeviceSize length = VkDeviceSize(mesh->vertices) * sizeof(VertexData);
				if (length > properties.limits.maxStorageBufferRange)
					throw std::runtime_error("Ray surface vertex stream exceeds the device storage buffer range");
				std::unique_ptr<Graphics::RayStream>& stream = streams[i];
				if (!stream || stream->capacity < length)
				{
					std::unique_ptr<Graphics::RayStream> fresh = std::make_unique<RayStream>();
					fresh->vertices.Create(length, RayInputFlags() | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Device);
					fresh->capacity = length;
					stream = std::move(fresh);
				}
				VkDescriptorSet output = Write(nullptr, 0).batch->Allocate(Layouts().rayOutput);
				VkDescriptorBufferInfo range{stream->vertices.buffer, 0, length};
				VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, output, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
					nullptr, &range, nullptr};
				vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
				RecordDraw(draw.mesh, draw.material.program, {}, draw.material, &draw.object, nullptr, output);
			}
		}

		bool Assemble(std::span<const RayInstance> items)
		{
			if (capacity < items.size())
			{
				std::unique_ptr<Graphics::Buffer> collection = std::make_unique<Buffer>();
				std::unique_ptr<Graphics::Buffer> surfaces = std::make_unique<Buffer>();
				collection->Create(items.size() * sizeof(VkAccelerationStructureInstanceKHR), RayInputFlags(), Buffer::Access::Write);
				surfaces->Create(items.size() * sizeof(HitMaterial), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Write);
				instances = std::move(collection);
				materials = std::move(surfaces);
				capacity = items.size();
			}
			uint32_t count = 0;
			imageCount = 0;
			const Graphics::Acceleration* previous = static_cast<Acceleration*>(top.get());
			bool rebuild = !previous;
			for (const Graphics::RayInstance& item : items)
			{
				Graphics::Mesh* mesh = Find<Mesh>(item.mesh);
				if (!mesh || !mesh->vertices)
					continue;
				const uint32_t primitives = (mesh->indices ? mesh->indices : mesh->vertices) / 3;
				if (!primitives || primitives > rayLimits.maxPrimitiveCount)
					continue;
				VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
				geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
				VkAccelerationStructureGeometryTrianglesDataKHR& triangles = geometry.geometry.triangles;
				triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
				triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
				triangles.maxVertex = mesh->vertices - 1;
				triangles.vertexStride = sizeof(VertexData);
				Graphics::RayStream* stream = item.surface == unused ? nullptr : streams.at(item.surface).get();
				std::unique_ptr<Graphics::Resource>& acceleration = stream ? stream->acceleration : mesh->acceleration;
				const VkDeviceAddress source = DeviceAddress(mesh->data);
				triangles.vertexData.deviceAddress = stream ? DeviceAddress(stream->vertices) : source;
				triangles.indexType = mesh->indices ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_NONE_KHR;
				if (mesh->indices)
					triangles.indexData.deviceAddress = source + mesh->indexOffset;
				VkAccelerationStructureInstanceKHR entry{};
				memcpy(&entry.transform, item.transform, sizeof entry.transform);
				entry.mask = uint8_t(item.mask);
				entry.instanceCustomIndex = count;
				if (item.albedo.parameters[0] <= 0)
					entry.flags = VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
				entry.accelerationStructureReference = Build(acceleration, geometry, primitives, stream || mesh->streamSlot != framesInFlight);
				if (count == lastInstances.size())
				{
					lastInstances.push_back(entry);
					rebuild = true;
				}
				else
				{
					const Graphics::Acceleration* bottom = static_cast<Acceleration*>(acceleration.get());
					if (!previous || bottom->built > previous->built || memcmp(&entry, &lastInstances[count], sizeof entry) != 0)
					{
						lastInstances[count] = entry;
						rebuild = true;
					}
				}
				// BindMap reads the parameters. Finish those reads in host memory
				// before publishing the material to the mapped upload buffer.
				HitMaterial surface;
				static_assert(offsetof(HitMaterial, vertices) == sizeof(RayInstance) - offsetof(RayInstance, albedo));
				surface.albedo = item.albedo;
				// RaySurface packs tint at color and emission/factors at tangent.
				if (stream)
					surface.albedo.parameters[2] += 128;
				surface.emission = item.emission;
				surface.factors = item.factors;
				BindMap(surface.albedo, item.textures[0]);
				BindMap(surface.emission, item.textures[1]);
				BindMap(surface.factors, item.textures[2]);
				surface.vertices = triangles.vertexData.deviceAddress;
				surface.indices = triangles.indexData.deviceAddress;
				memcpy(static_cast<HitMaterial*>(materials->mapped) + count, &surface, sizeof surface);
				++count;
			}
			if (!count)
				return false;
			Check(vmaFlushAllocation(allocator, materials->memory, 0, VK_WHOLE_SIZE), "Publish ray hit materials");
			// Material changes alone do not affect hierarchy bounds or intersection masks.
			if (!rebuild && count == lastInstances.size())
				return true;
			lastInstances.resize(count);
			instances->Write(lastInstances.data(), count * sizeof(VkAccelerationStructureInstanceKHR));
			VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
			geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
			geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
			geometry.geometry.instances.data.deviceAddress = DeviceAddress(*instances);
			Build(top, geometry, count, true);
			return true;
		}

		void Dispatch(const Texture& input, RayParameters& params, RayFrame* old, const Texture* vectors)
		{
			if (!old || old == this || old->bytes != bytes)
				params.history = 0;
			params.captureSurface = !input.depthOnly;
			params.useMotion = vectors && vectors->extent.width == input.extent.width && vectors->extent.height == input.extent.height;
			uniform.Write(&params, sizeof params);
			Graphics::Acceleration* tlas = static_cast<Acceleration*>(top.get());
			VkWriteDescriptorSetAccelerationStructureKHR acceleration{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
			acceleration.accelerationStructureCount = 1;
			acceleration.pAccelerationStructures = &tlas->structure;
			VkDescriptorImageInfo image{nullptr, input.depth.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			VkDescriptorImageInfo surface{
				nullptr, input.depthOnly ? input.depth.view : input.color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			VkDescriptorImageInfo motion{
				nullptr, params.useMotion ? vectors->color.view : input.depth.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			VkDescriptorBufferInfo buffers[] = {{materials->buffer, 0, VK_WHOLE_SIZE}, {result.buffer, 0, bytes},
				{params.history ? old->result.buffer : result.buffer, 0, bytes}, {uniform.buffer, 0, sizeof params}};
			VkDescriptorImageInfo filters[] = {{linearSampler}, {nearestClamp}};
			VkWriteDescriptorSet writes[11]{};
			const uint32_t writeCount = rayTextures ? 11 : 8;
			if (rayTextures)
			{
				// Every array element is bound, including on devices without partially bound sets.
				VkDescriptorImageInfo fallback{nullptr, Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				std::fill(images.begin() + imageCount, images.end(), fallback);
			}
			for (uint32_t i = 0; i < writeCount; ++i)
			{
				VkWriteDescriptorSet& write = writes[i];
				write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				write.dstSet = set;
				write.dstBinding = i;
				write.descriptorCount = 1;
				if (!i)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
					write.pNext = &acceleration;
				}
				else if (i == 8)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
					write.descriptorCount = rayTextureCount;
					write.pImageInfo = images.data();
				}
				else if (i >= 9)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
					write.pImageInfo = &filters[i - 9];
				}
				else if (i == 1 || i == 6 || i == 7)
				{
					write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
					write.pImageInfo = i == 1 ? &image : i == 6 ? &surface : &motion;
				}
				else
				{
					write.descriptorType = i == 5 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
					write.pBufferInfo = &buffers[i - 2];
				}
			}
			vkUpdateDescriptorSets(device, writeCount, writes, 0, nullptr);
			RayBarrier(buildStage, buildWrite, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, buildRead);
			vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, rayPipeline->pipeline);
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, rayPipeline->layout, 0, 1, &set, 0, nullptr);
			vkCmdDispatch(commands, (params.width + 7) / 8, (params.height + 7) / 8, 1);
			if (params.flags)
			{
				RayBarrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
					VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
				vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, rayFilterPipeline->pipeline);
				vkCmdDispatch(commands, (params.width + 7) / 8, (params.height + 7) / 8, 1);
			}
			RayBarrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
		}
	};

	VkDescriptorBufferInfo RayBuffer(Handle handle)
	{
		Graphics::RayFrame* frame = Find<RayFrame>(handle);
		if (!frame)
			return {};
		return {frame->result.buffer, 0, frame->bytes};
	}
}

bool RayQueriesSupported()
{
	return rayQueries;
}

bool RayTexturesSupported()
{
	return rayQueries && rayTextures;
}

bool RaySurfacesSupported()
{
	return rayQueries && rayVertexWrites;
}

Handle TraceLighting(
	Handle depth, std::span<const RayInstance> items, std::span<const RaySurfaceDraw> surfaces, RayParameters& params, RayHistory& history)
{
	RequireOwner();
	if (ProjectGraphicsPipeline() != GraphicsPipeline::RayTracing)
		return 0;
	Graphics::Texture* input = Find<Texture>(depth);
	// Forward+ reads 32 bytes per sample. Each enabled radiance signal keeps
	// an independent half4 history so the filter never feeds back into itself.
	const uint32_t stride = 32 + ((params.flags & 1u) ? 8 : 0) + ((params.flags & 2u) ? 8 : 0);
	// Keep ray effects available on devices with smaller storage buffers.
	while (uint64_t(params.width) * params.height > properties.limits.maxStorageBufferRange / stride)
	{
		if (params.width <= 1 && params.height <= 1)
			return 0;
		params.width = (params.width + 1) / 2;
		params.height = (params.height + 1) / 2;
	}
	if (history.width != params.width || history.height != params.height)
		params.history = 0;
	const VkDeviceSize bytes = uint64_t(params.width) * params.height * stride;
	if (!rayQueries || !input || !Recording() || !activeTarget || items.empty() || !bytes || items.size() > rayLimits.maxInstanceCount ||
		items.size() > 0xffffff || items.size() > properties.limits.maxStorageBufferRange / sizeof(HitMaterial))
		return 0;
	if (!rayPipeline || (params.flags && !rayFilterPipeline))
	{
		VkDescriptorSetLayoutBinding bindings[] = {{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT},
			{8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, rayTextureCount, VK_SHADER_STAGE_COMPUTE_BIT},
			{9, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT}, {10, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT}};
		std::span<VkDescriptorSetLayoutBinding> layout = std::span(bindings).first(rayTextures ? std::size(bindings) : 8);
		if (!rayPipeline)
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			if (rayTextures)
				pipeline->Create(rayTexturedSpirv, sizeof rayTexturedSpirv, "Trace", VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, false, layout);
			else
				pipeline->Create(rayLightingSpirv, sizeof rayLightingSpirv, "Trace", VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, false, layout);
			rayPipeline = std::move(pipeline);
		}
		if (params.flags && !rayFilterPipeline)
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			pipeline->Create(rayFilterSpirv, sizeof rayFilterSpirv, "FilterRadiance", VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, false, layout);
			rayFilterPipeline = std::move(pipeline);
		}
	}
	unsigned int& handle = history.output[slot];
	Graphics::RayFrame* frame = Find<RayFrame>(handle);
	if (!frame || frame->bytes != bytes || frame->serial == current.serial)
	{
		std::unique_ptr<Graphics::RayFrame> fresh = std::make_unique<RayFrame>();
		fresh->Create(bytes);
		Destroy(handle);
		frame = fresh.get();
		handle = Store(std::move(fresh));
	}
	frame->PrepareStreams(surfaces);
	unsigned int parent = activeHandle;
	VkRect2D area = activeArea;
	EndTarget();
	bool ready = false;
	try
	{
		// Uploads, skinning and surface deformation must reach both the BLAS
		// builder and the shader that reads the corresponding hit attributes.
		RayBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
			VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT, buildStage | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | buildRead);
		frame->serial = current.serial;
		ready = frame->Assemble(items);
		if (ready)
			frame->Dispatch(*input, params, Find<RayFrame>(history.output[history.lastSlot]), Find<Texture>(history.vectors));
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

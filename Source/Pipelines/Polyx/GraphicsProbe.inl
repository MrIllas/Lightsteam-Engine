// Included in the Vulkan backend after the private depth pass helpers.
	Handle BeginEyeCapture(int width, int height)
	{
		if (ProjectGraphicsPipeline() != GraphicsPipeline::Polyx) return 0;
		VkImageFormatProperties supported{};
		VkExtent2D extent{uint32_t(width), uint32_t(height)};
		if (!Fits(extent, imageLimits->framebuffer) ||
			!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, supported) ||
			!Fits(extent, supported)) return 0;
		BeginPrivate(eyePass, width, height, false);
		return activeHandle;
	}

	void EndEyeCapture()
	{
		EndDepthPass(eyePass);
	}

	Handle PreviousProbe()
	{
		RequireOwner();
		if (ProjectGraphicsPipeline() != GraphicsPipeline::Polyx || !Recording() || probePass.parent) return 0;
		auto handle = probePass.targets[slot];
		auto* texture = Find<Texture>(handle);
		if (!texture || texture->color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ||
			texture->depth.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) return 0;
		// A reused atlas has no pass that would keep it from being released.
		probePass.used[slot] = true;
		return handle;
	}

	Handle BeginProbe(int width, int height)
	{
		if (ProjectGraphicsPipeline() != GraphicsPipeline::Polyx) return 0;
		VkImageFormatProperties supported{};
		if (!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, supported) ||
			!Fits({uint32_t(width), uint32_t(height)}, supported)) return 0;
		BeginPrivate(probePass, width, height, true);
		return activeHandle;
	}

	void EndProbe()
	{
		EndDepthPass(probePass);
	}

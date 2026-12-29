#pragma once

#if defined(LIGHTSTEAM_PLAYER_RASTERIZED) || defined(LIGHTSTEAM_PLAYER_POLYX)
#define LIGHTSTEAM_HAS_RAYS 0
#else
#define LIGHTSTEAM_HAS_RAYS 1
#endif

#if defined(LIGHTSTEAM_PLAYER_RASTERIZED) || defined(LIGHTSTEAM_PLAYER_RAY_TRACING)
#define LIGHTSTEAM_HAS_POLYX 0
#else
#define LIGHTSTEAM_HAS_POLYX 1
#endif

enum class GraphicsPipeline
{
	Rasterized,
	RayTracing,
	Polyx
};

GraphicsPipeline ProjectGraphicsPipeline();
const char* GraphicsPipelineName(GraphicsPipeline pipeline);

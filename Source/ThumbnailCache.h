#pragma once
#include "Graphics.h"
#include <algorithm>
#include <vector>

struct ThumbnailImage
{
	Graphics::Handle handle = 0;
	int width = 0, height = 0;
};

struct ThumbnailEntry
{
	ThumbnailImage image;
	int frame = 0;
};

// Charge RGBA storage with a minimum for small allocations, descriptors and failed lookups.
// Keep the visible working set even when it exceeds the budget. It becomes evictable on scroll.
template<class Map> void TrimThumbnails(Map& entries, size_t budget, int visibleFrame)
{
	auto cost = [](const ThumbnailImage& image)
	{
		return std::max<size_t>(32 * 1024, size_t(image.width) * image.height * 4);
	};
	size_t bytes = 0;
	for (const typename Map::value_type& entry : entries)
		bytes += cost(entry.second.image);
	if (bytes <= budget)
		return;

	std::vector<typename Map::iterator> unused;
	for (typename Map::iterator it = entries.begin(); it != entries.end(); ++it)
	{
		if (it->second.frame < visibleFrame)
			unused.push_back(it);
	}
	std::ranges::sort(unused, {}, [](typename Map::iterator it)
	{
		return it->second.frame;
	});
	for (typename Map::iterator it : unused)
	{
		ThumbnailImage& image = it->second.image;
		bytes -= cost(image);
		if (image.handle)
			Graphics::Destroy(image.handle);
		entries.erase(it);
		if (bytes <= budget)
			break;
	}
}

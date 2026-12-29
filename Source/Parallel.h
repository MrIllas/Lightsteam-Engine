#pragma once

#ifdef __APPLE__
#include <dispatch/dispatch.h>
#else
#include <algorithm>
#include <execution>
#endif

// The engine passes random-access ranges. Both backends finish all work
// before returning, so each operation can safely reference the caller's data.
template<class Iterator, class Function>
void ParallelForEach(Iterator first, Iterator last, Function operation)
{
#ifdef __APPLE__
	if (first == last) return;
	struct Batch
	{
		Iterator first;
		Function& operation;
	};
	Batch batch{first, operation};
	dispatch_apply_f(static_cast<size_t>(last - first), DISPATCH_APPLY_AUTO, &batch, [](void* data, size_t i)
	{
		auto& batch = *static_cast<Batch*>(data);
		batch.operation(batch.first[i]);
	});
#else
	std::for_each(std::execution::par, first, last, operation);
#endif
}

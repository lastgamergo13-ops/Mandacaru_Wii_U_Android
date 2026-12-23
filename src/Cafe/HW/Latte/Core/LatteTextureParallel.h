#pragma once
#include <algorithm>
#include <thread>
#include "util/ThreadPool/ParallelForPool.h"

// Runs bandFn(yBegin, yEnd) over the rows [0, height) of a texture, in steps of stepY, on the calling thread plus a few
// persistent workers (at most 4 threads, never more than half of the cores). Returns when every row is done.
// bandFn must only read shared state and write its own rows of the output
template<typename TBandFn>
inline void LatteTexture_ParallelRows(sint32 height, sint32 stepY, TBandFn&& bandFn)
{
	// never destroyed: the workers sleep on a condition variable until the process exits
	static ParallelForPool* s_pool = []() {
		const sint32 hw = (sint32)std::thread::hardware_concurrency();
		return new ParallelForPool(hw >= 4 ? std::min<sint32>(4, hw / 2) - 1 : 0);
	}();
	const sint32 step = std::max<sint32>(stepY, 1);
	const sint32 blockRows = (height + step - 1) / step;
	// more bands than threads, so a worker that wakes up late or runs on a slow core does not hold up the others
	const sint32 wantedBands = (s_pool->GetWorkerCount() + 1) * 3;
	const sint32 rowsPerBand = std::max<sint32>(1, (blockRows + wantedBands - 1) / wantedBands) * step;
	const sint32 bandCount = (height + rowsPerBand - 1) / rowsPerBand;
	s_pool->Run(bandCount, [&](int i) {
		const sint32 yBegin = (sint32)i * rowsPerBand;
		bandFn(yBegin, std::min<sint32>(height, yBegin + rowsPerBand));
	});
}

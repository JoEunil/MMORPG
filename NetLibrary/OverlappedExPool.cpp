#include "pch.h"
#include "OverlappedExPool.h"
#include "PacketPool.h"
#include <CoreLib/LoggerGlobal.h>

namespace Net {
	OverlappedExPool::~OverlappedExPool() {
		for (auto* buf : m_acceptBuffers)
			delete[] buf;
	}

	STOverlappedEx* OverlappedExPool::Acquire() {
		STOverlappedEx* res = m_fixedPool.Allocate();
		if (res == nullptr) {
			if (!m_exhausted.exchange(true, std::memory_order_relaxed))
				Core::errorLogger->LogWarn("OverlappedExPool", "overlapped pool exhausted", {{"func", __func__}});
			return nullptr;
		}
		if (m_exhausted.load(std::memory_order_relaxed) && m_exhausted.exchange(false, std::memory_order_relaxed))
			Core::errorLogger->LogInfo("OverlappedExPool", "overlapped pool recovered", {{"func", __func__}});
		return res;
	}

	void OverlappedExPool::Return(STOverlappedEx* r) {
		r->Reset();
		m_fixedPool.Deallocate(r);
	}
}

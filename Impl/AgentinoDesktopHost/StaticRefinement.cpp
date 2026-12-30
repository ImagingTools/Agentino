#include "StaticRefinement.h"

namespace desktophost
{

StaticRefinement::StaticRefinement(int maxFrames, double delayMs)
	: m_maxFrames(maxFrames > 0 ? maxFrames : 0),
	m_delayMs(delayMs > 0 ? delayMs : 0)
{
}

void StaticRefinement::Start(double nowMs)
{
	m_remaining = m_maxFrames;
	m_sent = 0;
	m_startMs = nowMs + m_delayMs;
}

void StaticRefinement::Cancel()
{
	m_remaining = 0;
	m_sent = 0;
}

bool StaticRefinement::IsDue(double nowMs, int64_t lastOutputBytes, double frameBudgetBytes)
{
	if (m_remaining <= 0 || nowMs < m_startMs){
		return false;
	}
	// The first time: lastOutputBytes is the changed frame (the delay is longer than encoding).
	if (m_sent == 0 && frameBudgetBytes > 0 && static_cast<double>(lastOutputBytes) > frameBudgetBytes * OvershootBudgets){
		Cancel();
		return false;
	}
	// A quarter of the budget left unused: the encoder has nothing to add.
	if (m_sent >= MinFrames && frameBudgetBytes > 0 && static_cast<double>(lastOutputBytes) * 4.0 < frameBudgetBytes){
		Cancel();
		return false;
	}
	return true;
}

void StaticRefinement::OnRefined()
{
	if (m_remaining > 0){
		--m_remaining;
		++m_sent;
	}
}

} // namespace desktophost

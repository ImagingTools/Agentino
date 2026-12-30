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
	m_begun = false;
	m_startMs = nowMs + m_delayMs;
	m_current = Summary();
}

void StaticRefinement::Cancel()
{
	if (m_remaining > 0 && m_begun){
		Finish("interrupted");
	}
	m_remaining = 0;
	m_sent = 0;
	m_begun = false;
}

bool StaticRefinement::IsDue(double nowMs, int64_t lastOutputBytes, int lastOutputQp, double frameBudgetBytes)
{
	if (m_remaining <= 0 || nowMs < m_startMs){
		return false;
	}
	if (!m_begun){
		// The first time: the latest output is the changed frame (the delay is longer than encoding).
		m_begun = true;
		m_current.startBytes = lastOutputBytes;
		m_current.startQp = lastOutputQp;
	}
	m_current.endBytes = lastOutputBytes;
	m_current.endQp = lastOutputQp;

	if (m_sent == 0 && m_skipAfterOvershoot && frameBudgetBytes > 0 && static_cast<double>(lastOutputBytes) > frameBudgetBytes * OvershootBudgets){
		Finish("overshoot");
		return false;
	}
	// A nearly empty frame at a low QP: the encoder has nothing to add.
	const double smallLimit = frameBudgetBytes / SmallBudgetShare > static_cast<double>(MinSmallBytes) ? frameBudgetBytes / SmallBudgetShare : static_cast<double>(MinSmallBytes);
	const bool small = static_cast<double>(lastOutputBytes) < smallLimit;
	const bool sharp = lastOutputQp < 0 || lastOutputQp <= SharpQp;
	if (m_sent >= MinFrames && small && sharp){
		Finish("converged");
		return false;
	}
	return true;
}

void StaticRefinement::OnRefined()
{
	if (m_remaining > 0){
		--m_remaining;
		++m_sent;
		m_current.frames = m_sent;
		if (m_remaining == 0){
			Finish("limit");
		}
	}
}

bool StaticRefinement::TakeSummary(Summary& summary)
{
	if (!m_hasFinished){
		return false;
	}
	summary = m_finished;
	m_hasFinished = false;
	return true;
}

void StaticRefinement::Finish(const char* reason)
{
	m_current.frames = m_sent;
	m_current.reason = reason;
	m_finished = m_current;
	m_hasFinished = true;
	m_remaining = 0;
	m_sent = 0;
	m_begun = false;
}

} // namespace desktophost

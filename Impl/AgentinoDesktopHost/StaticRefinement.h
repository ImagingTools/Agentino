#pragma once

#include <cstdint>

namespace desktophost
{

/**
	Refinement of a screen that stopped changing, apart from the pipeline so that it can be tested.

	A CBR encoder (Quick Sync in low latency mode above all) gives a changed frame no more than
	about bitrate / fps bytes: a screen full of photo thumbnails comes out blurred at a high QP.
	The capture reports no new image while the screen stays the same, so without more frames the
	viewer keeps the blurred picture. After the screen has been still for \p delayMs, the last image
	is encoded again as P frames: each one spends its budget on the difference to the image, so the
	picture becomes sharp in a few frames. Refinement ends after \p maxFrames frames, or as soon as
	a frame comes out nearly empty: under 1/16 of the budget and under MinSmallBytes at the least
	(the picture is as good as it gets). Quick Sync still adds detail in frames of a quarter of the
	budget (7-10 KB at 20 Mbit/s), so a larger share would end too early. A small frame at a high
	QP does not end it either, where the QP is known: an encoder may lower it by a few steps per frame.

	With a software encoder (\ref SetSkipAfterOvershoot), no refinement when the changed frame came
	out over twice the budget: the Microsoft software encoder does so with a sharp picture, and its
	rate control, in debt then, codes the same image at the highest QP, a little worse. Quick Sync
	goes over the budget too, but with a blurred picture, so hardware encoders always refine.
*/
class StaticRefinement
{
public:
	StaticRefinement(int maxFrames, double delayMs);

	/// No refinement after a changed frame over OvershootBudgets budgets (software encoders).
	void SetSkipAfterOvershoot(bool skip) { m_skipAfterOvershoot = skip; }

	/// A changed image (or a key frame) was encoded at \p nowMs: refine when the screen stays still.
	void Start(double nowMs);
	/// The screen changed again (or the pipeline restarts); refinement starts anew after its frame is encoded.
	void Cancel();

	/**
		Whether to encode the last image again now.
		\param lastOutputBytes Size of the latest encoded frame.
		\param lastOutputQp Its QP, -1 if unknown.
		\param frameBudgetBytes Bitrate / 8 / fps.
	*/
	bool IsDue(double nowMs, int64_t lastOutputBytes, int lastOutputQp, double frameBudgetBytes);
	/// The last image was encoded again.
	void OnRefined();

	bool IsActive() const { return m_remaining > 0; }
	/// When the first refining frame is due; meaningful while active.
	double StartMs() const { return m_startMs; }

	/// One refinement that began (its delay passed), for the log.
	struct Summary
	{
		int frames = 0;          ///< Refining frames encoded.
		int startQp = -1;        ///< QP of the changed frame, -1 if unknown.
		int endQp = -1;          ///< QP of the latest output seen when it ended.
		int64_t startBytes = 0;
		int64_t endBytes = 0;
		const char* reason = ""; ///< converged, limit, overshoot, interrupted
	};
	/// The summary of the refinement that ended since the last call; false if none.
	bool TakeSummary(Summary& summary);

	/// Refining frames before the size of the output can end refinement (an asynchronous encoder
	/// delivers the output of a frame a frame or two later).
	static constexpr int MinFrames = 2;
	/// Software encoders: the changed frame larger than this many budgets means no refinement.
	static constexpr double OvershootBudgets = 2.0;
	/// A frame under 1/SmallBudgetShare of the budget, and under MinSmallBytes at the least, is small.
	static constexpr double SmallBudgetShare = 16.0;
	static constexpr int64_t MinSmallBytes = 1500;
	/// A small frame ends refinement only at this QP or lower (when the QP is known).
	static constexpr int SharpQp = 30;

private:
	void Finish(const char* reason);

	const int m_maxFrames;
	const double m_delayMs;
	bool m_skipAfterOvershoot = false;
	int m_remaining = 0;
	int m_sent = 0;
	bool m_begun = false; // the delay passed, the summary counts
	double m_startMs = 0;
	Summary m_current;
	Summary m_finished;
	bool m_hasFinished = false;
};

} // namespace desktophost

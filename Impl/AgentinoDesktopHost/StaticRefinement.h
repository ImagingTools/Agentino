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
	the encoder needs a small part of the budget for a frame (the picture is as good as it gets).

	No refinement when the changed frame came out over twice the budget (the Microsoft software
	encoder, key frames): that picture is sharp, and the rate control, in debt now, would code the
	same image at the highest QP, which makes it a little worse instead of better.
*/
class StaticRefinement
{
public:
	StaticRefinement(int maxFrames, double delayMs);

	/// A changed image (or a key frame) was encoded at \p nowMs: refine when the screen stays still.
	void Start(double nowMs);
	/// The screen changed again; refinement starts anew after its frame is encoded.
	void Cancel();

	/**
		Whether to encode the last image again now.
		\param lastOutputBytes Size of the latest encoded frame.
		\param frameBudgetBytes Bitrate / 8 / fps.
	*/
	bool IsDue(double nowMs, int64_t lastOutputBytes, double frameBudgetBytes);
	/// The last image was encoded again.
	void OnRefined();

	bool IsActive() const { return m_remaining > 0; }
	/// When the first refining frame is due; meaningful while active.
	double StartMs() const { return m_startMs; }

	/// Refining frames before the size of the output can end refinement (an asynchronous encoder
	/// delivers the output of a frame a frame or two later).
	static constexpr int MinFrames = 2;
	/// The changed frame larger than this many budgets: no refinement.
	static constexpr double OvershootBudgets = 2.0;

private:
	const int m_maxFrames;
	const double m_delayMs;
	int m_remaining = 0;
	int m_sent = 0;
	double m_startMs = 0;
};

} // namespace desktophost

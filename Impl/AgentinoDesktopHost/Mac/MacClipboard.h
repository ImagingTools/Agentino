#pragma once

#include "../Platform.h"

#include <memory>
#include <string>

namespace desktophost
{

/**
	Text of the general pasteboard of macOS (NSPasteboard), both ways. macOS tells nobody about
	a change: the change count of the pasteboard is polled (3 times a second). All calls to the
	pasteboard run on the main queue.
*/
class MacClipboard: public IClipboard
{
public:
	MacClipboard(TextHandler handler, bool dryRun);
	~MacClipboard() override;

	// reimplemented (IClipboard)
	void Start() override;
	void Stop() override;
	void SetText(const std::string& text) override;

	struct State; // shared with the blocks on the main queue

private:
	std::shared_ptr<State> m_state;
};

} // namespace desktophost

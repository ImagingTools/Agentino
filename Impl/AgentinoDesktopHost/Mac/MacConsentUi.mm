#include "MacConsentUi.h"

#include "../Strings.h"

#import <AppKit/AppKit.h>

#include <algorithm>

/// Target of a control: runs a block.
@interface AgentinoAction: NSObject
@property (nonatomic, copy) void (^block)(void);
- (void)perform:(id)sender;
@end

@implementation AgentinoAction
- (void)perform:(id)sender
{
	(void)sender;
	if (self.block != nil){
		self.block();
	}
}
@end

/// The question: Escape denies.
@interface AgentinoConfirmPanel: NSPanel
@property (nonatomic, copy) void (^cancel)(void);
@end

@implementation AgentinoConfirmPanel
- (void)cancelOperation:(id)sender
{
	(void)sender;
	if (self.cancel != nil){
		self.cancel();
	}
}
@end

/// A button that works with the first click, also in a panel that does not take the focus.
@interface AgentinoButton: NSButton
@end

@implementation AgentinoButton
- (BOOL)acceptsFirstMouse:(NSEvent*)event
{
	(void)event;
	return YES;
}
@end

namespace desktophost
{

struct MacConsentUi::Windows
{
	AgentinoConfirmPanel* confirm = nil;
	NSButton* denyButton = nil;
	AgentinoAction* allowAction = nil;
	AgentinoAction* denyAction = nil;
	dispatch_source_t countdown = nil;

	NSPanel* banner = nil;
	NSTextField* bannerLabel = nil;
	AgentinoAction* disconnectAction = nil;
};

namespace
{

NSString* ToNs(const std::string& text)
{
	NSString* result = [NSString stringWithUTF8String:text.c_str()];
	return result != nil ? result : @"";
}

constexpr NSWindowCollectionBehavior EverySpace = NSWindowCollectionBehaviorCanJoinAllSpaces
			| NSWindowCollectionBehaviorFullScreenAuxiliary
			| NSWindowCollectionBehaviorStationary;

} // namespace

MacConsentUi::MacConsentUi(IMainLoop& loop)
	:m_loop(loop),
	m_windows(std::make_unique<Windows>())
{
}

MacConsentUi::~MacConsentUi()
{
	CloseConfirmation();
	CloseBanner();
}

std::string MacConsentUi::OperatorName() const
{
	return m_operatorName.empty() ? Strings::Get().unknownOperator : m_operatorName;
}

bool MacConsentUi::AskConfirmation(const std::string& operatorName, bool viewOnly, int timeoutSec, std::function<void(Answer)> handler)
{
	CloseConfirmation();
	m_operatorName = operatorName;
	m_answerHandler = std::move(handler);
	m_secondsLeft = timeoutSec;

	const Strings& strings = Strings::Get();
	@autoreleasepool {
		AgentinoConfirmPanel* panel = [[AgentinoConfirmPanel alloc] initWithContentRect:NSMakeRect(0, 0, 460, 180)
																			  styleMask:NSWindowStyleMaskTitled
																				backing:NSBackingStoreBuffered
																				  defer:NO];
		if (panel == nil){
			return false;
		}
		panel.title = ToNs(strings.confirmTitle);
		panel.level = NSStatusWindowLevel;
		panel.collectionBehavior = EverySpace;
		panel.hidesOnDeactivate = NO;
		panel.releasedWhenClosed = NO;

		NSView* content = panel.contentView;
		NSTextField* heading = [NSTextField labelWithString:ToNs(strings.confirmHeading)];
		heading.font = [NSFont boldSystemFontOfSize:15];
		heading.frame = NSMakeRect(20, 136, 420, 24);
		[content addSubview:heading];

		NSTextField* text = [NSTextField wrappingLabelWithString:ToNs(Format(viewOnly ? strings.confirmView : strings.confirmControl, "{operator}", OperatorName()))];
		text.frame = NSMakeRect(20, 62, 420, 66);
		[content addSubview:text];

		m_windows->allowAction = [[AgentinoAction alloc] init];
		m_windows->allowAction.block = ^{
			m_loop.Post([this] { Respond(Answer::Allowed); });
		};
		m_windows->denyAction = [[AgentinoAction alloc] init];
		m_windows->denyAction.block = ^{
			m_loop.Post([this] { Respond(Answer::Denied); });
		};
		panel.cancel = m_windows->denyAction.block;

		NSButton* allow = [AgentinoButton buttonWithTitle:ToNs(strings.allow) target:m_windows->allowAction action:@selector(perform:)];
		allow.frame = NSMakeRect(320, 16, 120, 32);
		[content addSubview:allow];

		// Deny is the default button, as on the other systems.
		NSButton* deny = [AgentinoButton buttonWithTitle:@"" target:m_windows->denyAction action:@selector(perform:)];
		deny.frame = NSMakeRect(150, 16, 165, 32);
		deny.keyEquivalent = @"\r";
		[content addSubview:deny];
		m_windows->denyButton = deny;
		UpdateDenyTitle();

		m_windows->confirm = panel;
		[panel center];
		[NSApp activateIgnoringOtherApps:YES];
		[panel makeKeyAndOrderFront:nil];
		[panel makeFirstResponder:deny];

		dispatch_source_t countdown = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
		if (countdown != nil){
			dispatch_source_set_timer(countdown, dispatch_time(DISPATCH_TIME_NOW, int64_t(NSEC_PER_SEC)), NSEC_PER_SEC, NSEC_PER_SEC / 10);
			dispatch_source_set_event_handler(countdown, ^{
				if (--m_secondsLeft <= 0){
					Respond(Answer::TimedOut);
				}
				else{
					UpdateDenyTitle();
				}
			});
			dispatch_resume(countdown);
			m_windows->countdown = countdown;
		}
	}
	return true;
}

void MacConsentUi::UpdateDenyTitle()
{
	if (m_windows->denyButton != nil){
		m_windows->denyButton.title = ToNs(Format(Strings::Get().deny, "{seconds}", std::to_string(std::max(0, m_secondsLeft))));
	}
}

void MacConsentUi::Respond(Answer answer)
{
	if (!m_answerHandler){
		return;
	}
	std::function<void(Answer)> handler = std::move(m_answerHandler);
	m_answerHandler = nullptr;
	CloseConfirmation();
	handler(answer);
}

void MacConsentUi::CloseConfirmation()
{
	if (m_windows->countdown != nil){
		dispatch_source_cancel(m_windows->countdown);
		m_windows->countdown = nil;
	}
	if (m_windows->confirm != nil){
		m_windows->confirm.cancel = nil;
		[m_windows->confirm orderOut:nil];
		[m_windows->confirm close];
		m_windows->confirm = nil;
	}
	m_windows->denyButton = nil;
	m_windows->allowAction = nil;
	m_windows->denyAction = nil;
}

bool MacConsentUi::ShowBanner(const std::string& operatorName, std::function<void()> disconnect)
{
	CloseBanner();
	m_operatorName = operatorName;
	m_disconnect = std::move(disconnect);
	m_connected = false;

	@autoreleasepool {
		const NSRect frame = NSMakeRect(0, 0, 440, 40);
		NSPanel* banner = [[NSPanel alloc] initWithContentRect:frame
													 styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
													   backing:NSBackingStoreBuffered
														 defer:NO];
		if (banner == nil){
			return false;
		}
		banner.level = NSStatusWindowLevel;
		banner.collectionBehavior = EverySpace;
		banner.hidesOnDeactivate = NO;
		banner.releasedWhenClosed = NO;
		banner.becomesKeyOnlyIfNeeded = YES;
		banner.opaque = NO;
		banner.backgroundColor = [NSColor colorWithCalibratedRed:0.75 green:0.11 blue:0.11 alpha:0.92];

		NSView* content = banner.contentView;
		NSTextField* label = [NSTextField labelWithString:@""];
		label.textColor = NSColor.whiteColor;
		label.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
		label.lineBreakMode = NSLineBreakByTruncatingTail;
		label.frame = NSMakeRect(12, 10, 300, 20);
		[content addSubview:label];
		m_windows->bannerLabel = label;

		m_windows->disconnectAction = [[AgentinoAction alloc] init];
		m_windows->disconnectAction.block = ^{
			m_loop.Post([this] {
				if (m_disconnect){
					std::function<void()> disconnectHandler = m_disconnect;
					disconnectHandler();
				}
			});
		};
		NSButton* button = [AgentinoButton buttonWithTitle:ToNs(Strings::Get().disconnect) target:m_windows->disconnectAction action:@selector(perform:)];
		button.frame = NSMakeRect(318, 4, 112, 32);
		[content addSubview:button];

		// At the top of the main screen, in the middle.
		NSScreen* screen = NSScreen.mainScreen != nil ? NSScreen.mainScreen : NSScreen.screens.firstObject;
		if (screen != nil){
			const NSRect visible = screen.visibleFrame;
			[banner setFrameOrigin:NSMakePoint(NSMidX(visible) - frame.size.width / 2, NSMaxY(visible) - frame.size.height)];
		}
		m_windows->banner = banner;
		UpdateBannerText();
		[banner orderFrontRegardless];
	}
	return true;
}

void MacConsentUi::SetBannerConnected(bool connected)
{
	m_connected = connected;
	UpdateBannerText();
}

void MacConsentUi::UpdateBannerText()
{
	if (m_windows->bannerLabel != nil){
		const Strings& strings = Strings::Get();
		m_windows->bannerLabel.stringValue = ToNs(Format(m_connected ? strings.bannerText : strings.bannerWaiting, "{operator}", OperatorName()));
	}
}

void MacConsentUi::CloseBanner()
{
	if (m_windows->banner != nil){
		[m_windows->banner orderOut:nil];
		[m_windows->banner close];
		m_windows->banner = nil;
	}
	m_windows->bannerLabel = nil;
	m_windows->disconnectAction = nil;
	m_disconnect = nullptr;
}

} // namespace desktophost

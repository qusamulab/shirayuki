#pragma once
#import "SYToast.h"
#import <UIKit/UIKit.h>

/// Play a single impact haptic.
NS_INLINE void SYHaptic(UIImpactFeedbackStyle style) {
    [[[UIImpactFeedbackGenerator alloc] initWithStyle:style] impactOccurred];
}

/// Copy `text` to the pasteboard and confirm with `message`.
NS_INLINE void SYCopy(NSString *text, NSString *message) {
    [UIPasteboard generalPasteboard].string = text;
    [SYToast show:message type:SYToastInfo];
}

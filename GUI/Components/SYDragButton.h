#import <UIKit/UIKit.h>

/// Post on the main thread to make the button pulse, for news the user should open
/// the panel for.
FOUNDATION_EXPORT NSString *const SYAttentionNotification;

@interface SYDragButton : UIButton
@property (nonatomic, copy) void (^onTap)(void);
@end

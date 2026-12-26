#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

// Prefixed because the tweak shares its process with the host app's categories.
@interface UIAlertController (SYActions)
- (void)sy_addAction:(NSString *)title handler:(void (^)(void))handler;
/// A cancel-style button that only dismisses.
- (void)sy_addDismissAction:(NSString *)title;
@end

NS_ASSUME_NONNULL_END

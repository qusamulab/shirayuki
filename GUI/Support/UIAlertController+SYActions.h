#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

// Prefixed because the tweak shares its process with the host app's categories.
@interface UIAlertController (SYActions)
- (void)sy_addAction:(NSString *)title handler:(void (^)(void))handler;
/// A cancel-style button that only dismisses.
- (void)sy_addDismissAction:(NSString *)title;

/// An alert with one text field, set up for numbers and addresses. Add the actions
/// that use it, then a dismiss action.
+ (instancetype)sy_promptWithTitle:(NSString *)title
                           message:(nullable NSString *)message
                              text:(nullable NSString *)text
                       placeholder:(nullable NSString *)placeholder;
/// Contents of the prompt's field, trimmed. Never nil.
- (NSString *)sy_promptText;
@end

NS_ASSUME_NONNULL_END

#import <UIKit/UIKit.h>

typedef NS_ENUM(NSInteger, SYToastType) {
    SYToastSuccess,
    SYToastError,
    SYToastWarning,
    SYToastInfo
};

@interface SYToast : NSObject
// The panel registers its view on the main thread. Hidden panels suppress notifications.
+ (void)setPresentationView:(UIView *)view;
+ (void)show:(NSString *)message type:(SYToastType)type;
+ (void)show:(NSString *)message type:(SYToastType)type duration:(NSTimeInterval)duration;
+ (void)showInView:(UIView *)view message:(NSString *)message type:(SYToastType)type;
+ (void)showInView:(UIView *)view
           message:(NSString *)message
              type:(SYToastType)type
          duration:(NSTimeInterval)duration;
@end

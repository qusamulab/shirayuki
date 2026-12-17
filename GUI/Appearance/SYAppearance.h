#import <UIKit/UIKit.h>

// Restore this panel's preference and install its appearance menu.
@interface SYAppearance : NSObject
+ (void)configureButton:(UIButton *)button
               forPanel:(UIViewController *)panel
               defaults:(NSUserDefaults *)defaults;
@end

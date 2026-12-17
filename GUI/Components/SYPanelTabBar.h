#import <UIKit/UIKit.h>

// The controller routes taps. This view owns tab positions and selection feedback.
@interface SYPanelTabBar : UIScrollView
- (UIButton *)addTabWithTitle:(NSString *)title symbol:(NSString *)symbol;
- (void)selectTabAtIndex:(NSUInteger)index animated:(BOOL)animated;
@end

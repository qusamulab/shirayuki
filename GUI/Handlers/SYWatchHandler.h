#import "SYTabHandler.h"
#import <UIKit/UIKit.h>

@interface SYWatchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (void)removeAll;
@end

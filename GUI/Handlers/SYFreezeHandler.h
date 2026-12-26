#import "SYTabHandler.h"
#import <UIKit/UIKit.h>

@interface SYFreezeHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (void)removeAll;
- (void)toggleAutoIncrementForRow:(NSInteger)row;
@end

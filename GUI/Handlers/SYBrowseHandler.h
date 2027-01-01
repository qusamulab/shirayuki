#import "SYTabHandler.h"
#import <UIKit/UIKit.h>

@interface SYBrowseHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
/// Show memory from `address` on. "Back" returns to what was shown before.
- (void)openAddress:(uintptr_t)address;
@end

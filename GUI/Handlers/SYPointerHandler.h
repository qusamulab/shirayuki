#import "Process/PointerChain.hpp"
#import "SYTabHandler.h"
#import <UIKit/UIKit.h>
#import <vector>

@interface SYPointerHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (std::vector<Shirayuki::PointerChain>)chains;
- (void)restoreChains:(const std::vector<Shirayuki::PointerChain> &)chains;
@end

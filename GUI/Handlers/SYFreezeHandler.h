#import "Process/PointerChain.hpp"
#import "SYTabHandler.h"
#import <UIKit/UIKit.h>

@interface SYFreezeHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (void)removeAll;
/// Hold a value at `address`, or wherever `chain` leads if it is not empty.
/// `condition` is ">N", "<N" or nil for always. Reports the outcome to the user.
- (BOOL)freezeAddress:(uintptr_t)address
                chain:(const Shirayuki::PointerChain &)chain
                value:(NSString *)value
                 type:(NSString *)type
            condition:(NSString *)condition;
@end

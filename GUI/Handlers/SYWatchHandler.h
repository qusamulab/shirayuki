#import "Process/PointerChain.hpp"
#import "SYTabHandler.h"
#import <UIKit/UIKit.h>

@interface SYWatchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (void)removeAll;
/// Watch `address`, or wherever `chain` leads if it is not empty. With a `condition`
/// (">N", "<N" or "=N") also tell the user once when it is met.
- (BOOL)watchAddress:(uintptr_t)address
               chain:(const Shirayuki::PointerChain &)chain
                type:(NSString *)type
           condition:(NSString *)condition;
@end

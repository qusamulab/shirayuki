#import "SYTabHandler.h"
#import "Session/Session.hpp"
#import <UIKit/UIKit.h>
#import <vector>

@interface SYBookmarkHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
- (std::vector<Shirayuki::Bookmark>)bookmarks;
- (void)restoreBookmarks:(const std::vector<Shirayuki::Bookmark> &)bookmarks;
/// Ask for a name, then save `address`, or the chain if it is not empty.
- (void)promptForAddress:(uintptr_t)address
                   chain:(const Shirayuki::PointerChain &)chain
                    type:(NSString *)type;
@end

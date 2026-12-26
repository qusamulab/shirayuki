#import "SYTabHandler.h"
#import "Session/Session.hpp"
#import <UIKit/UIKit.h>

@interface SYPatchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
/// Every patch in the list, in the form a session stores.
- (std::vector<Shirayuki::Session::PatchRecord>)patchRecords;
- (void)restoreAll;
- (BOOL)canUndo;
- (BOOL)canRedo;
- (void)undo;
- (void)redo;
@end

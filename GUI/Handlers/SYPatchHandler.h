#import "SYTabHandler.h"
#import "Session/Session.hpp"
#import <UIKit/UIKit.h>

@interface SYPatchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
/// Every patch in the list, in the form a session stores.
- (std::vector<Shirayuki::Session::PatchRecord>)patchRecords;
/// Write `hex` and list it. Reports failure to the user and returns NO.
- (BOOL)applyHex:(NSString *)hex atAddress:(uintptr_t)address label:(NSString *)label;
/// List a saved patch that checkPatch found to fit at `address`. It is off unless
/// `apply` is set and the patch is marked to be applied at launch.
- (BOOL)addRecord:(const Shirayuki::Session::PatchRecord &)record
        atAddress:(uintptr_t)address
            apply:(BOOL)apply;
- (void)restoreAll;
- (BOOL)canUndo;
- (BOOL)canRedo;
- (void)undo;
- (void)redo;
@end

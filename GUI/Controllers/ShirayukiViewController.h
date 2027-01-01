#import <UIKit/UIKit.h>

@interface ShirayukiViewController : UIViewController
- (void)reloadTable;
- (void)showSearchHistory;
@end

// What a tab can ask of the rest of the panel. Handlers go through these rather than
// holding each other.
@interface ShirayukiViewController (MemoryEditing)
- (void)showModifyAlertForAddress:(uintptr_t)addr type:(NSString *)type;
/// Write a patch and list it on the Patch tab, where it can be undone.
- (BOOL)applyPatch:(NSString *)hex atAddress:(uintptr_t)address label:(NSString *)label;
/// The sheet a long press on this row of the current tab shows.
- (void)showActionsForRow:(NSInteger)row;
/// Browse, disassemble, bookmark and copy. Adds nothing for address 0.
- (void)addActionsForAddress:(uintptr_t)address
                        type:(NSString *)type
                     toSheet:(UIAlertController *)sheet;
- (void)browseAddress:(uintptr_t)address;
- (void)disassembleAddress:(uintptr_t)address;
/// Open the Patch tab with the address filled in.
- (void)preparePatchAtAddress:(uintptr_t)address;
/// Open the Search tab with the search limited to one image.
- (void)searchInImage:(NSString *)path;
@end

// ShirayukiWindow.m is plain Objective-C and imports this file too.
#ifdef __cplusplus
#import "Process/PointerChain.hpp"

@interface ShirayukiViewController (Chains)
/// Edit the value the chain leads to. Freezing, watching or bookmarking it from
/// there keeps following the chain.
- (void)showEditorForChain:(const Shirayuki::PointerChain &)chain type:(NSString *)type;
@end

@interface ShirayukiViewController (Session)
/// Patches from the last session that do not fit the app as it is now. They stay in
/// the session file, because their image may simply not be loaded yet.
- (NSUInteger)unavailablePatchCount;
- (void)retryUnavailablePatches;
- (void)forgetUnavailablePatches;
/// Write the session file now. It is also written when the app goes to the background.
- (BOOL)saveSession;
@end
#endif

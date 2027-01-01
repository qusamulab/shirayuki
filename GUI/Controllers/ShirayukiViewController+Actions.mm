#import "Access/Memory.hpp"
#import "SYBookmarkHandler.h"
#import "SYBrowseHandler.h"
#import "SYDumpHandler.h"
#import "SYFeedback.h"
#import "SYFreezeHandler.h"
#import "SYInput.h"
#import "SYPatchHandler.h"
#import "SYResultCell.h"
#import "SYSearchHandler.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "SYWatchHandler.h"
#import "ShirayukiViewController+Private.h"
#import "UIAlertController+SYActions.h"

using namespace Shirayuki;

static UIAlertController *actionSheet(NSString *title) {
    return [UIAlertController alertControllerWithTitle:title
                                               message:nil
                                        preferredStyle:UIAlertControllerStyleActionSheet];
}

@implementation ShirayukiViewController (Actions)

- (void)presentActionSheet:(UIAlertController *)sheet sourceView:(UIView *)source {
    if (!sheet.actions.count)
        return;
    [sheet sy_addDismissAction:@"Cancel"];
    sheet.popoverPresentationController.sourceView = source;
    sheet.popoverPresentationController.sourceRect = source.bounds;
    [self presentViewController:sheet animated:YES completion:nil];
}

- (void)actionLongPressed:(UILongPressGestureRecognizer *)gesture {
    id<SYTabHandler> h = [self currentHandler];
    if (gesture.state != UIGestureRecognizerStateBegan || [self currentHandlerIsBusy] ||
        ![h respondsToSelector:@selector(addActionsToSheet:)])
        return;
    UIAlertController *sheet = actionSheet([[h tabTitle] stringByAppendingString:@" Actions"]);
    [h addActionsToSheet:sheet];
    [self presentActionSheet:sheet sourceView:self.actionButton];
}

@end

@implementation ShirayukiViewController (MemoryEditing)

- (void)showActionsForRow:(NSInteger)row {
    id<SYTabHandler> h = [self currentHandler];
    if (![h respondsToSelector:@selector(addActionsForRow:toSheet:)])
        return;
    UITableViewCell *cell = [self.tableView cellForRowAtIndexPath:[NSIndexPath indexPathForRow:row
                                                                                     inSection:0]];
    UIAlertController *sheet = actionSheet(
        [cell isKindOfClass:SYResultCell.class] ? ((SYResultCell *)cell).titleLabel.text : nil);
    [h addActionsForRow:row toSheet:sheet];
    [self presentActionSheet:sheet sourceView:cell ?: self.tableView];
}

- (void)addActionsForAddress:(uintptr_t)address
                        type:(NSString *)type
                     toSheet:(UIAlertController *)sheet {
    if (!address)
        return;
    NSString *text = SYFormatAddress(address);
    [sheet sy_addAction:@"Browse Memory"
                handler:^{
                    [self browseAddress:address];
                }];
    [sheet sy_addAction:@"Disassemble"
                handler:^{
                    [self disassembleAddress:address];
                }];
    [sheet sy_addAction:@"Add Bookmark"
                handler:^{
                    [self.bookmarkHandler promptForAddress:address chain:{} type:type];
                }];
    [sheet sy_addAction:@"Copy Address"
                handler:^{
                    SYCopy(text, [NSString stringWithFormat:@"Copied %@", text]);
                }];
}

- (void)browseAddress:(uintptr_t)address {
    [self showTab:self.browseHandler input:SYFormatAddress(address)];
    [self.browseHandler openAddress:address];
}

- (void)disassembleAddress:(uintptr_t)address {
    NSString *command = [SYFormatAddress(address) stringByAppendingString:@" asm"];
    [self showTab:self.dumpHandler input:command];
    [self.dumpHandler performAction:command];
}

- (void)preparePatchAtAddress:(uintptr_t)address {
    [self showTab:self.patchHandler input:[SYFormatAddress(address) stringByAppendingString:@" "]];
    [self.inputField becomeFirstResponder];
}

- (void)searchInImage:(NSString *)path {
    [self.searchHandler limitToImage:path];
    [self showTab:self.searchHandler input:nil];
}

- (BOOL)applyPatch:(NSString *)hex atAddress:(uintptr_t)address label:(NSString *)label {
    return [self.patchHandler applyHex:hex atAddress:address label:label];
}

- (void)showModifyAlertForAddress:(uintptr_t)addr type:(NSString *)type {
    [self showEditorForAddress:addr chain:{} type:type];
}

// Edits `addr`, or wherever `chain` leads if it is not empty.
- (void)showEditorForAddress:(uintptr_t)addr chain:(PointerChain)chain type:(NSString *)type {
    const size_t valSize = valueTypeSize(SYValueTypeUtil::fromString(type));

    // Read first and bail out if it fails. Formatting a zero-filled buffer would
    // prefill the edit field with "0", and accepting that prefill writes a real
    // zero into memory — a failed read turning into actual corruption. The
    // per-type if/else this replaces also treated int16 and every unsigned type
    // as int32.
    uint8_t buf[kMaxValueSize] = {};
    if (Memory::read(addr, buf, valSize) != Status::Success) {
        [SYToast show:[NSString stringWithFormat:@"Cannot read %@", SYFormatAddress(addr)]
                 type:SYToastError];
        return;
    }

    // Plain form for the edit field (re-parseable), annotated form for the label.
    UIAlertController *alert = [UIAlertController
        sy_promptWithTitle:chain.empty() ? SYFormatAddress(addr) : @(chain.toString().c_str())
                   message:[NSString stringWithFormat:@"Current: %@ (%@)",
                                                      SYValueTypeUtil::displayValue(buf, type),
                                                      type]
                      text:SYValueTypeUtil::formatValue(buf, type)
               placeholder:nil];
    __weak UIAlertController *prompt = alert;

    [alert sy_addAction:@"Write"
                handler:^{
                    // The object may have moved while the alert was open.
                    [self writeValue:[prompt sy_promptText]
                           toAddress:chain.empty() ? addr : chain.resolve()
                                type:type];
                }];
    [alert sy_addAction:@"Freeze"
                handler:^{
                    [self.freezeHandler freezeAddress:addr
                                                chain:chain
                                                value:[prompt sy_promptText]
                                                 type:type
                                            condition:nil];
                }];
    [alert sy_addAction:@"Watch"
                handler:^{
                    [self.watchHandler watchAddress:addr chain:chain type:type condition:nil];
                }];
    [alert sy_addAction:@"Bookmark"
                handler:^{
                    [self.bookmarkHandler promptForAddress:addr chain:chain type:type];
                }];
    [alert sy_addAction:@"Browse"
                handler:^{
                    [self browseAddress:addr];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)writeValue:(NSString *)value toAddress:(uintptr_t)addr type:(NSString *)type {
    uint8_t bytes[kMaxValueSize] = {};
    const size_t size = SYValueTypeUtil::parseValue(value, type, bytes);
    if (!size) {
        [SYToast show:[NSString stringWithFormat:@"Invalid %@ value", type] type:SYToastError];
        return;
    }
    if (Memory::write(addr, bytes, size) != Status::Success) {
        [SYToast show:@"Write failed" type:SYToastError];
        return;
    }
    [SYToast show:@"Written" type:SYToastSuccess];
    [self reloadTable];
}

@end

@implementation ShirayukiViewController (Chains)

- (void)showEditorForChain:(const PointerChain &)chain type:(NSString *)type {
    const uintptr_t address = chain.resolve();
    if (address)
        [self showEditorForAddress:address chain:chain type:type];
    else
        [SYToast show:@"The chain leads nowhere right now" type:SYToastWarning];
}

@end

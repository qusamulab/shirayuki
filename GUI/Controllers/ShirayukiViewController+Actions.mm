#import "Access/Memory.hpp"
#import "SYFreezeHandler.h"
#import "SYInput.h"
#import "SYPatchHandler.h"
#import "SYSearchHandler.h"
#import "SYTheme.h"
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
    sheet.popoverPresentationController.sourceView = source;
    sheet.popoverPresentationController.sourceRect = source.bounds;
    [self presentViewController:sheet animated:YES completion:nil];
}

- (void)actionLongPressed:(UILongPressGestureRecognizer *)gesture {
    if (gesture.state != UIGestureRecognizerStateBegan || [self currentHandlerIsBusy])
        return;
    if ([self currentHandler] == self.searchHandler && self.searchHandler.hasResults)
        [self showSearchActions];
    else if ([self currentHandler] == self.patchHandler)
        [self showPatchActions];
}

- (void)showSearchActions {
    UIAlertController *sheet = actionSheet(@"Search Actions");
    [sheet sy_addAction:@"Export to JSON"
                handler:^{
                    [self exportSearchResults];
                }];
    if ([self.searchHandler isNumericType]) {
        [sheet sy_addAction:@"Batch Modify"
                    handler:^{
                        [self showBatchModifyAlert];
                    }];
    }
    [sheet sy_addAction:@"New Search"
                handler:^{
                    [self.searchHandler resetSearch];
                }];
    [sheet sy_addDismissAction:@"Cancel"];
    [self presentActionSheet:sheet sourceView:self.actionButton];
}

- (void)exportSearchResults {
    NSString *path = [self.searchHandler exportResultsAsJSON];
    if (path)
        [SYToast show:[NSString stringWithFormat:@"Saved: %@", path.lastPathComponent]
                 type:SYToastSuccess];
    else
        [SYToast show:@"Export failed" type:SYToastError];
}

- (void)showPatchActions {
    UIAlertController *sheet = actionSheet(@"Patch Actions");
    if ([self.patchHandler canUndo]) {
        [sheet sy_addAction:@"Undo"
                    handler:^{
                        [self.patchHandler undo];
                    }];
    }
    if ([self.patchHandler canRedo]) {
        [sheet sy_addAction:@"Redo"
                    handler:^{
                        [self.patchHandler redo];
                    }];
    }
    [sheet sy_addDismissAction:@"Cancel"];
    [self presentActionSheet:sheet sourceView:self.actionButton];
}

- (void)showFreezeOptionsForRow:(NSInteger)row sourceView:(UIView *)source {
    UIAlertController *sheet = actionSheet(@"Freeze Options");
    [sheet sy_addAction:@"Toggle Auto-Increment"
                handler:^{
                    [self.freezeHandler toggleAutoIncrementForRow:row];
                }];
    [sheet sy_addAction:@"Copy Address"
                handler:^{
                    [self.freezeHandler didLongPressRow:row];
                }];
    [sheet sy_addDismissAction:@"Cancel"];
    [self presentActionSheet:sheet sourceView:source];
}

- (void)showBatchModifyAlert {
    UIAlertController *alert =
        [UIAlertController alertControllerWithTitle:@"Batch Modify"
                                            message:@"Set all results to value"
                                     preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField *tf) {
        tf.placeholder = @"value";
        tf.keyboardType = UIKeyboardTypeASCIICapable;
        tf.font = [SYTheme monoMedium];
    }];
    [alert sy_addAction:@"Apply"
                handler:^{
                    NSString *value = alert.textFields.firstObject.text;
                    if (value.length)
                        [self.searchHandler batchModify:value];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)showModifyAlertForAddress:(uintptr_t)addr type:(NSString *)type {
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
    NSString *editStr = SYValueTypeUtil::formatValue(buf, type);
    NSString *displayStr = SYValueTypeUtil::displayValue(buf, type);

    UIAlertController *alert = [UIAlertController
        alertControllerWithTitle:SYFormatAddress(addr)
                         message:[NSString stringWithFormat:@"Current: %@ (%@)", displayStr, type]
                  preferredStyle:UIAlertControllerStyleAlert];

    [alert addTextFieldWithConfigurationHandler:^(UITextField *tf) {
        tf.text = editStr;
        tf.font = [SYTheme monoMedium];
        // Not DecimalPad: negative values, hex entry and exponents all need the
        // full keyboard, and every type is parsed through ValueFormat anyway.
        tf.keyboardType = UIKeyboardTypeASCIICapable;
        tf.autocorrectionType = UITextAutocorrectionTypeNo;
        tf.autocapitalizationType = UITextAutocapitalizationTypeNone;
        tf.clearButtonMode = UITextFieldViewModeAlways;
    }];

    [alert sy_addAction:@"Write"
                handler:^{
                    [self writeValue:alert.textFields.firstObject.text toAddress:addr type:type];
                }];
    [alert sy_addAction:@"Freeze"
                handler:^{
                    NSString *value = alert.textFields.firstObject.text;
                    [self.freezeHandler
                        performAction:[NSString stringWithFormat:@"%@ %@ %@", SYFormatAddress(addr),
                                                                 value, type]];
                }];
    [alert sy_addAction:@"Watch"
                handler:^{
                    [self.watchHandler
                        performAction:[NSString
                                          stringWithFormat:@"%@ %@", SYFormatAddress(addr), type]];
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

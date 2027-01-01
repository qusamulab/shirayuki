#import "SYDumpHandler.h"
#import "Access/Hex.hpp"
#import "Process/Disasm.hpp"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import <vector>

using namespace Shirayuki;

@interface SYDumpHandler () {
    std::vector<Disasm::Instruction> _instructions;
}
@end

@implementation SYDumpHandler

- (NSString *)tabTitle {
    return @"Dump";
}
- (NSString *)tabIcon {
    return @"doc.text";
}
- (NSString *)placeholder {
    return @"0xADDR [len|asm] (asm = disassemble)";
}
- (NSString *)typeLabel {
    return @"raw";
}
- (NSString *)actionIcon {
    return @"eye.fill";
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }

    const BOOL disassemble = [[command argAt:0].lowercaseString isEqualToString:@"asm"];
    const size_t count =
        [command integerArgAt:disassemble ? 1 : 0
                     fallback:disassemble ? kDefaultDisasmCount : kDefaultDumpLength
                          min:1
                          max:kMaxDumpLength];
    if (disassemble)
        [self showDisassembly:command.address count:count];
    else
        [self showHexDump:command.address length:count];
}

- (void)showHexDump:(uintptr_t)addr length:(size_t)len {
    NSString *dump = @(Hex::dump(addr, len).c_str());

    UIAlertController *alert = [UIAlertController
        alertControllerWithTitle:[NSString
                                     stringWithFormat:@"%@ (%zu bytes)", SYFormatAddress(addr), len]
                         message:nil
                  preferredStyle:UIAlertControllerStyleAlert];

    NSMutableAttributedString *attrMsg = [[NSMutableAttributedString alloc]
        initWithString:dump
            attributes:@{
                NSFontAttributeName : [SYTheme monoSmall],
                NSForegroundColorAttributeName : [SYTheme textPrimary]
            }];
    [alert setValue:attrMsg forKey:@"attributedMessage"];

    [alert sy_addAction:@"Copy"
                handler:^{
                    SYCopy(dump, @"Copied");
                }];
    [alert sy_addDismissAction:@"OK"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

- (void)showDisassembly:(uintptr_t)addr count:(size_t)count {
    _instructions = Disasm::disassemble(addr, count);
    [SYToast show:[NSString stringWithFormat:@"%zu instructions", _instructions.size()]
             type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return _instructions.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];

    const Disasm::Instruction &instruction = _instructions[row];
    NSString *mnemonic = @(instruction.mnemonic.c_str());

    // Calls before the "b" prefix, which would otherwise claim "bl" as well.
    UIColor *iconColor = [SYTheme textSecondary];
    NSString *iconName = @"chevron.right";
    if ([mnemonic isEqualToString:@"bl"]) {
        iconColor = [SYTheme info];
        iconName = @"arrow.right.circle";
    } else if ([mnemonic hasPrefix:@"b"] || [mnemonic isEqualToString:@"ret"]) {
        iconColor = [SYTheme warning];
        iconName = @"arrow.turn.down.right";
    } else if ([mnemonic isEqualToString:@"nop"]) {
        iconColor = [SYTheme textMuted];
    }

    [cell configureWithIcon:[SYTheme icon:iconName size:12 color:iconColor]
                      title:@(Disasm::formatInstruction(instruction).c_str())
                     detail:nil
                      badge:nil
                 badgeColor:nil];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    SYCopy(@(Disasm::formatInstruction(_instructions[row]).c_str()), @"Copied");
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    const Disasm::Instruction instruction = _instructions[row];
    [sheet sy_addAction:@"Replace with NOP"
                handler:^{
                    NSString *label =
                        [@"NOP " stringByAppendingString:@(instruction.mnemonic.c_str())];
                    if ([self.viewController applyPatch:@"1F 20 03 D5"
                                              atAddress:instruction.address
                                                  label:label])
                        [self refreshDisassembly];
                }];
    [sheet sy_addAction:@"Patch…"
                handler:^{
                    [self.viewController preparePatchAtAddress:instruction.address];
                }];
    [self.viewController addActionsForAddress:instruction.address type:@"uint32" toSheet:sheet];
}

// Read the same instructions again.
- (void)refreshDisassembly {
    if (_instructions.empty())
        return;
    _instructions = Disasm::disassemble(_instructions.front().address, _instructions.size());
    [self.viewController reloadTable];
}

- (CGFloat)rowHeight {
    return 36;
}

@end

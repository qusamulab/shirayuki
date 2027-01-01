#import "SYFreezeHandler.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import "Values/ValueQuery.hpp"
#import "Workers/Freeze.hpp"

using namespace Shirayuki;

// FreezeManager owns the entries. The rows show its list directly rather than a
// copy that could disagree with what the worker is writing.
@implementation SYFreezeHandler

- (NSString *)tabTitle {
    return @"Freeze";
}
- (NSString *)tabIcon {
    return @"lock.fill";
}
- (NSString *)placeholder {
    return @"0xADDR VALUE [type] [>N|<N]";
}
- (NSString *)typeLabel {
    return @"frz";
}
- (NSString *)actionIcon {
    return @"lock.fill";
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:1];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }
    NSString *type = @"i32", *condition = nil;
    for (NSString *arg in [command.args subarrayWithRange:NSMakeRange(1, command.args.count - 1)]) {
        if ([arg hasPrefix:@">"] || [arg hasPrefix:@"<"])
            condition = arg;
        else
            type = arg;
    }
    [self freezeAddress:command.address
                  chain:{}
                  value:[command argAt:0]
                   type:type
              condition:condition];
}

- (BOOL)freezeAddress:(uintptr_t)address
                chain:(const PointerChain &)chain
                value:(NSString *)value
                 type:(NSString *)type
            condition:(NSString *)condition {
    // Report an unknown tag. Falling back to int32 would freeze the address as a
    // type the user did not ask for.
    FreezeEntry entry{};
    if (!SYValueTypeUtil::tryFromString(type, entry.type)) {
        [SYToast show:[NSString stringWithFormat:@"Unknown type: %@", type] type:SYToastError];
        return NO;
    }
    uint8_t bytes[kMaxValueSize] = {};
    const size_t size = ValueFormat::parse(value.UTF8String ?: "", entry.type, bytes);
    ValueQuery query;
    if (!size || (condition && !ValueQuery::parse(condition.UTF8String, entry.type, query))) {
        [SYToast show:[NSString stringWithFormat:@"Invalid %@ value",
                                                 SYValueTypeUtil::canonicalTag(entry.type)]
                 type:SYToastError];
        return NO;
    }
    entry.address = address;
    entry.chain = chain;
    entry.value.assign(bytes, bytes + size);
    entry.active = true;
    if (condition) {
        entry.hasCondition = true;
        entry.condition = query.mode;
        entry.threshold.assign(query.target.begin(), query.target.begin() + size);
    }

    auto &fm = FreezeManager::shared();
    fm.add(entry);
    if (!fm.isRunning())
        fm.start(kFreezeIntervalMs);

    [SYToast show:[NSString stringWithFormat:@"Frozen %@ = %@", SYFormatAddress(address), value]
             type:SYToastSuccess];
    [self.viewController reloadTable];
    return YES;
}

- (void)removeAll {
    FreezeManager::shared().removeAll();
    [SYToast show:@"All freezes removed" type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return FreezeManager::shared().count();
}

- (std::optional<FreezeEntry>)entryForRow:(NSInteger)row {
    auto entries = FreezeManager::shared().entries();
    if (row < 0 || row >= (NSInteger)entries.size())
        return std::nullopt;
    return entries[row];
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    auto entry = [self entryForRow:row];
    if (!entry)
        return cell;

    NSString *badge = @"PAUSED";
    NSString *icon = @"lock.open";
    UIColor *color = [SYTheme textMuted];
    if (!entry->address) {
        badge = @"NO TARGET";
        icon = @"questionmark.circle";
    } else if (entry->active && entry->autoIncrement && !entry->hasCondition) {
        badge = @"INC";
        icon = @"arrow.up.circle.fill";
        color = [SYTheme warning];
    } else if (entry->active) {
        badge = @"FROZEN";
        icon = @"lock.fill";
        color = [SYTheme accent];
    }

    NSString *type = SYValueTypeUtil::canonicalTag(entry->type);
    NSString *value = SYValueTypeUtil::formatValue(entry->value.data(), type);
    NSString *condition = @"";
    if (entry->hasCondition)
        condition =
            [NSString stringWithFormat:@" if %@ %@",
                                       entry->condition == CompareMode::GreaterThan ? @">" : @"<",
                                       SYValueTypeUtil::formatValue(entry->threshold.data(), type)];
    [cell configureWithIcon:[SYTheme icon:icon size:14 color:color]
                      title:entry->chain.empty() ? SYFormatAddress(entry->address)
                                                 : @(entry->chain.toString().c_str())
                     detail:[NSString stringWithFormat:@"= %@ (%@)%@", value, type, condition]
                      badge:badge
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    auto entry = [self entryForRow:row];
    if (!entry)
        return;
    auto &fm = FreezeManager::shared();
    fm.setActive(entry->id, !entry->active);
    // Entries restored from a session are paused, with the worker not started yet.
    if (!entry->active && !fm.isRunning())
        fm.start(kFreezeIntervalMs);
    SYHaptic(UIImpactFeedbackStyleLight);
    [self.viewController reloadTable];
}

- (BOOL)canDeleteRow:(NSInteger)row {
    return YES;
}
- (void)deleteRow:(NSInteger)row {
    if (auto entry = [self entryForRow:row])
        FreezeManager::shared().remove(entry->id);
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    auto entry = [self entryForRow:row];
    if (!entry)
        return;
    const uint64_t identifier = entry->id;
    const BOOL increment = !entry->autoIncrement;
    [sheet sy_addAction:increment ? @"Add 1 on Every Write" : @"Hold a Fixed Value"
                handler:^{
                    FreezeManager::shared().setAutoIncrement(identifier, increment, 1);
                    [self.viewController reloadTable];
                }];
    const ValueType type = entry->type;
    [sheet sy_addAction:@"Only While Above…"
                handler:^{
                    [self promptForCondition:CompareMode::GreaterThan entry:identifier type:type];
                }];
    [sheet sy_addAction:@"Only While Below…"
                handler:^{
                    [self promptForCondition:CompareMode::LessThan entry:identifier type:type];
                }];
    if (entry->hasCondition) {
        [sheet sy_addAction:@"Remove Condition"
                    handler:^{
                        FreezeManager::shared().clearCondition(identifier);
                        [self.viewController reloadTable];
                    }];
    }
    [self.viewController addActionsForAddress:entry->address
                                         type:SYValueTypeUtil::canonicalTag(type)
                                      toSheet:sheet];
}

- (void)promptForCondition:(CompareMode)mode entry:(uint64_t)identifier type:(ValueType)type {
    UIAlertController *alert = [UIAlertController
        sy_promptWithTitle:mode == CompareMode::GreaterThan ? @"Only While Above"
                                                            : @"Only While Below"
                   message:@"The value is written only while memory holds more, or less, than this."
                      text:nil
               placeholder:SYValueTypeUtil::canonicalTag(type)];
    __weak UIAlertController *prompt = alert;
    [alert sy_addAction:@"Set"
                handler:^{
                    uint8_t bytes[kMaxValueSize] = {};
                    const size_t size =
                        ValueFormat::parse([prompt sy_promptText].UTF8String, type, bytes);
                    if (size)
                        FreezeManager::shared().setCondition(identifier, mode, bytes, size);
                    else
                        [SYToast show:@"Invalid value" type:SYToastError];
                    [self.viewController reloadTable];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    if (![self numberOfRows])
        return;
    [sheet sy_addAction:@"Remove All"
                handler:^{
                    [self removeAll];
                }];
}

@end

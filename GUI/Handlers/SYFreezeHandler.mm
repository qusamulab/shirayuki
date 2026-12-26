#import "SYFreezeHandler.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiViewController.h"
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
    return @"0xADDR VALUE [type:i32|f32]";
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
    NSString *valStr = [command argAt:0];
    NSString *typeStr = [command argAt:1 or:@"i32"];

    // Report an unknown tag. Falling back to int32 would freeze the address as a
    // type the user did not ask for.
    ValueType vtype = ValueType::Int32;
    if (!SYValueTypeUtil::tryFromString(typeStr, vtype)) {
        [SYToast show:[NSString stringWithFormat:@"Unknown type: %@", typeStr] type:SYToastError];
        return;
    }
    NSString *canonicalType = SYValueTypeUtil::canonicalTag(vtype);

    uint8_t buf[kMaxValueSize] = {};
    size_t valSize = SYValueTypeUtil::parseValue(valStr, canonicalType, buf);
    if (!valSize) {
        [SYToast show:[NSString stringWithFormat:@"Invalid %@ value", canonicalType]
                 type:SYToastError];
        return;
    }

    auto &fm = FreezeManager::shared();
    uint64_t fid = fm.add(command.address, buf, valSize, vtype, "");
    // IDs start at 1, so 0 means the entry was not added.
    if (fid == 0) {
        [SYToast show:@"Could not add freeze" type:SYToastError];
        return;
    }

    if (!fm.isRunning())
        fm.start(kFreezeIntervalMs);

    [SYToast
        show:[NSString stringWithFormat:@"Frozen %@ = %@", SYFormatAddress(command.address), valStr]
        type:SYToastSuccess];
    [self.viewController reloadTable];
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
    if (entry->autoIncrement) {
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
    [cell configureWithIcon:[SYTheme icon:icon size:14 color:color]
                      title:SYFormatAddress(entry->address)
                     detail:[NSString stringWithFormat:@"= %@ (%@)", value, type]
                      badge:badge
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    auto entry = [self entryForRow:row];
    if (!entry)
        return;
    FreezeManager::shared().setActive(entry->id, !entry->active);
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

- (void)didLongPressRow:(NSInteger)row {
    if (auto entry = [self entryForRow:row])
        SYCopy(SYFormatAddress(entry->address), @"Address copied");
}

- (void)toggleAutoIncrementForRow:(NSInteger)row {
    auto entry = [self entryForRow:row];
    if (!entry)
        return;
    const BOOL enable = !entry->autoIncrement;
    FreezeManager::shared().setAutoIncrement(entry->id, enable, 1);
    [SYToast show:enable ? @"Auto-increment ON" : @"Auto-increment OFF"
             type:enable ? SYToastSuccess : SYToastInfo];
    [self.viewController reloadTable];
}

@end

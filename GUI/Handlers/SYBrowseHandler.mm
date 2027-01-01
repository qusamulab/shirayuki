#import "SYBrowseHandler.h"
#import "Access/Memory.hpp"
#import "Access/Snapshot.hpp"
#import "SYInput.h"
#import "SYMenu.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import <cstring>
#import <vector>

using namespace Shirayuki;

// One page of memory, a value per row. Rows read memory when they are drawn, so
// scrolling or tapping the action button shows current values.
@interface SYBrowseHandler () {
    uintptr_t _address; // 0 until something is opened
    size_t _length;
    std::vector<uintptr_t> _back;
    MemorySnapshot _snapshot;     // empty unless taken; covers this page exactly
    std::vector<size_t> _changed; // rows that differ from it, while _onlyChanged
    BOOL _onlyChanged;
}
@property (nonatomic, copy) NSString *type;
@end

@implementation SYBrowseHandler

- (instancetype)init {
    self = [super init];
    if (self) {
        _type = @"int32";
        _length = kDefaultBrowseLength;
    }
    return self;
}

- (NSString *)tabTitle {
    return @"Browse";
}
- (NSString *)tabIcon {
    return @"list.bullet.rectangle";
}
- (NSString *)placeholder {
    return @"0xADDR [bytes]";
}
- (NSString *)typeLabel {
    return SYValueTypeUtil::shortLabel([self valueType]);
}
- (NSString *)actionIcon {
    return @"arrow.clockwise";
}

- (ValueType)valueType {
    return SYValueTypeUtil::fromString(_type);
}

- (size_t)width {
    return valueTypeSize([self valueType]);
}

- (UIMenu *)typeMenu {
    __weak typeof(self) weakSelf = self;
    return
        [UIMenu menuWithTitle:@"Show values as"
                     children:SYChoiceActions(SYValueTypeUtil::allTags(), _type, ^(NSString *type) {
                         [weakSelf selectType:type];
                     })];
}

- (void)selectType:(NSString *)type {
    _type = [type copy];
    [self refresh];
}

- (NSString *)statusText {
    if (!_address)
        return @"";
    NSMutableString *text =
        [NSMutableString stringWithFormat:@"%@ · %zu bytes", SYFormatAddress(_address), _length];
    if (_onlyChanged)
        [text appendFormat:@" · %zu changed", _changed.size()];
    else if (!_snapshot.bytes.empty())
        [text appendString:@" · comparing"];
    return text;
}

- (NSString *)emptyStateMessage {
    return _onlyChanged ? @"Nothing changed since the snapshot"
                        : @"Look around an address\nEnter one, then tap the button.";
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }
    const size_t length = [command integerArgAt:0
                                       fallback:kDefaultBrowseLength
                                            min:kMaxValueSize
                                            max:kMaxBrowseLength];
    if (command.address == _address && length == _length) {
        [self refresh]; // keep the snapshot
        return;
    }
    _length = length;
    [self openAddress:command.address];
}

- (void)openAddress:(uintptr_t)address {
    if (_address && _address != address)
        _back.push_back(_address);
    [self showAddress:address];
}

- (void)showAddress:(uintptr_t)address {
    _address = address;
    _snapshot = {};
    _onlyChanged = NO;
    [self refresh];
}

// Work out which rows changed, if only those are shown, and redraw.
- (void)refresh {
    _changed.clear();
    if (_onlyChanged) {
        const auto now = SnapshotManager::capture(_address, _length, "");
        const size_t width = [self width];
        for (const auto &diff : SnapshotManager::diff(_snapshot, now, _length)) {
            const size_t row = (diff.address - _address) / width;
            if (row < _length / width && (_changed.empty() || _changed.back() != row))
                _changed.push_back(row);
        }
    }
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    if (!_address)
        return 0;
    return _onlyChanged ? _changed.size() : _length / [self width];
}

- (size_t)offsetOfRow:(NSInteger)row {
    return (_onlyChanged ? _changed[row] : (size_t)row) * [self width];
}

// The readable address stored at `address`, or 0 if there is none.
- (uintptr_t)pointerAt:(uintptr_t)address {
    uintptr_t target = 0;
    uint8_t byte = 0;
    if (address % sizeof(target) || Memory::readValue(address, target) != Status::Success ||
        Memory::readValue(target, byte) != Status::Success)
        return 0;
    return target;
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    const size_t offset = [self offsetOfRow:row], width = [self width];
    const uintptr_t address = _address + offset;

    NSString *value = @"<unreadable>", *badge = nil;
    UIColor *color = [SYTheme accentDim];
    uint8_t bytes[kMaxValueSize] = {};
    if (Memory::read(address, bytes, width) == Status::Success) {
        value = SYValueTypeUtil::displayValue(bytes, _type);
        if (!_snapshot.bytes.empty() &&
            std::memcmp(_snapshot.bytes.data() + offset, bytes, width) != 0) {
            NSString *before = SYValueTypeUtil::formatValue(_snapshot.bytes.data() + offset, _type);
            value = [NSString stringWithFormat:@"%@ → %@", before, value];
            badge = @"CHANGED";
            color = [SYTheme warning];
        } else if (const uintptr_t target = [self pointerAt:address]) {
            value = [NSString stringWithFormat:@"%@  ptr %@", value, SYFormatAddress(target)];
            badge = @"PTR";
        }
    }
    [cell configureWithIcon:[SYTheme icon:@"memorychip" size:14]
                      title:[NSString
                                stringWithFormat:@"%@  +0x%zX", SYFormatAddress(address), offset]
                     detail:value
                      badge:badge
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    [self.viewController showModifyAlertForAddress:_address + [self offsetOfRow:row] type:_type];
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    const uintptr_t address = _address + [self offsetOfRow:row];
    if (const uintptr_t target = [self pointerAt:address]) {
        [sheet sy_addAction:[@"Follow Pointer to " stringByAppendingString:SYFormatAddress(target)]
                    handler:^{
                        [self openAddress:target];
                    }];
    }
    [self.viewController addActionsForAddress:address type:_type toSheet:sheet];
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    if (!_address)
        return;
    if (!_back.empty()) {
        [sheet sy_addAction:[@"Back to " stringByAppendingString:SYFormatAddress(_back.back())]
                    handler:^{
                        const uintptr_t address = self->_back.back();
                        self->_back.pop_back();
                        [self showAddress:address];
                    }];
    }
    [sheet sy_addAction:@"Take Snapshot"
                handler:^{
                    [self takeSnapshot];
                }];
    if (!_snapshot.bytes.empty()) {
        [sheet sy_addAction:_onlyChanged ? @"Show Everything" : @"Show Only Changes"
                    handler:^{
                        self->_onlyChanged = !self->_onlyChanged;
                        [self refresh];
                    }];
    }
    if (_address > _length) {
        [sheet sy_addAction:@"Previous Page"
                    handler:^{
                        [self showAddress:self->_address - self->_length];
                    }];
    }
    [sheet sy_addAction:@"Next Page"
                handler:^{
                    [self showAddress:self->_address + self->_length];
                }];
}

- (void)takeSnapshot {
    _onlyChanged = NO;
    _snapshot = SnapshotManager::capture(_address, _length, "browse");
    if (_snapshot.bytes.empty())
        [SYToast show:@"Part of this page cannot be read. Try fewer bytes." type:SYToastError];
    else
        [SYToast show:@"Snapshot taken. Change something in the app, then refresh."
                 type:SYToastSuccess];
    [self refresh];
}

@end

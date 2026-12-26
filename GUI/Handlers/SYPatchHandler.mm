#import "SYPatchHandler.h"
#import "Access/Patch.hpp"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiViewController.h"
#import <algorithm>
#import <memory>
#import <vector>

using namespace Shirayuki;

namespace {

// Shared with the undo and redo stacks, so a step keeps pointing at its patch
// however the rows are deleted or reordered.
using PatchRef = std::shared_ptr<Patch>;

// One user action. Undo reverses it and redo repeats it.
struct PatchStep {
    enum Kind { Added, Enabled, Disabled };
    Kind kind;
    PatchRef patch;
};

BOOL isHexByte(NSString *text) {
    NSCharacterSet *nonHex =
        [NSCharacterSet characterSetWithCharactersInString:@"0123456789ABCDEFabcdef"].invertedSet;
    return text.length <= 2 && [text rangeOfCharacterFromSet:nonHex].location == NSNotFound;
}

BOOL setEnabled(Patch &patch, BOOL enabled) {
    if (enabled ? patch.apply() : patch.restore())
        return YES;
    [SYToast show:@"Write failed" type:SYToastError];
    return NO;
}

} // namespace

@interface SYPatchHandler () {
    std::vector<PatchRef> _patches;
    std::vector<PatchStep> _undoStack;
    std::vector<PatchStep> _redoStack;
}
@end

@implementation SYPatchHandler

- (NSString *)tabTitle {
    return @"Patch";
}
- (NSString *)tabIcon {
    return @"wrench.and.screwdriver";
}
- (NSString *)placeholder {
    return @"0xADDR HEXBYTES [label]";
}
- (NSString *)typeLabel {
    return @"hex";
}
- (NSString *)actionIcon {
    return @"hammer.fill";
}

- (std::vector<Session::PatchRecord>)patchRecords {
    std::vector<Session::PatchRecord> records;
    records.reserve(_patches.size());
    for (const auto &patch : _patches)
        records.push_back({patch->address(), patch->patchHex(), patch->originalHex(),
                           patch->label(), /*autoApply=*/false});
    return records;
}

- (void)recordStep:(PatchStep)step {
    _undoStack.push_back(std::move(step));
    _redoStack.clear();
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }
    NSArray<NSString *> *args = command.args;
    if (!args.count) {
        [SYToast show:@"Format: 0xADDR HEX [label]" type:SYToastWarning];
        return;
    }

    // The first argument is always hex, either "1F2003D5" or "1F". Single bytes
    // may follow it; everything after those is the label.
    NSUInteger hexCount = 1;
    while (hexCount < args.count && isHexByte(args[hexCount]))
        hexCount++;
    NSString *hex =
        [[args subarrayWithRange:NSMakeRange(0, hexCount)] componentsJoinedByString:@" "];
    NSString *label = [[args subarrayWithRange:NSMakeRange(hexCount, args.count - hexCount)]
        componentsJoinedByString:@" "];

    auto patch = std::make_shared<Patch>(Patch::createWithHex(command.address, [hex UTF8String]));
    if (patch->apply()) {
        patch->setLabel([label UTF8String]);
        _patches.push_back(patch);
        [self recordStep:{PatchStep::Added, patch}];
        [SYToast show:[NSString stringWithFormat:@"Patched %@", SYFormatAddress(command.address)]
                 type:SYToastSuccess];
    } else {
        [SYToast show:@"Patch failed" type:SYToastError];
    }
    [self.viewController reloadTable];
}

- (void)restoreAll {
    BOOL ok = YES;
    for (const auto &patch : _patches)
        ok = patch->restore() && ok;
    [SYToast show:ok ? @"All patches restored" : @"Some patches could not be restored"
             type:ok ? SYToastSuccess : SYToastError];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return _patches.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];

    const Patch &patch = *_patches[row];
    UIColor *color = patch.isEnabled() ? [SYTheme success] : [SYTheme textMuted];
    NSString *label = @(patch.label().c_str());
    [cell configureWithIcon:[SYTheme icon:@"wrench.fill" size:14 color:color]
                      title:label.length ? label : SYFormatAddress(patch.address())
                     detail:[NSString stringWithFormat:@"%s → %s", patch.originalHex().c_str(),
                                                       patch.patchHex().c_str()]
                      badge:patch.isEnabled() ? @"ON" : @"OFF"
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    PatchRef patch = _patches[row];
    const BOOL enable = !patch->isEnabled();
    if (setEnabled(*patch, enable)) {
        [self recordStep:{enable ? PatchStep::Enabled : PatchStep::Disabled, patch}];
        [SYToast show:enable ? @"Re-applied" : @"Restored"
                 type:enable ? SYToastSuccess : SYToastInfo];
    }
    [self.viewController reloadTable];
}

- (BOOL)canDeleteRow:(NSInteger)row {
    return YES;
}

- (void)deleteRow:(NSInteger)row {
    PatchRef patch = _patches[row];
    setEnabled(*patch, NO);
    _patches.erase(_patches.begin() + row);

    // Deleting is not undoable, so steps on this patch have nothing to act on.
    for (auto *stack : {&_undoStack, &_redoStack}) {
        stack->erase(std::remove_if(stack->begin(), stack->end(),
                                    [&](const PatchStep &step) { return step.patch == patch; }),
                     stack->end());
    }
}

- (void)didLongPressRow:(NSInteger)row {
    SYCopy(SYFormatAddress(_patches[row]->address()), @"Address copied");
}

- (BOOL)canUndo {
    return !_undoStack.empty();
}
- (BOOL)canRedo {
    return !_redoStack.empty();
}

- (void)undo {
    if (_undoStack.empty())
        return;
    PatchStep step = _undoStack.back();
    // On failure the step stays on the stack, so it can be tried again.
    if (!setEnabled(*step.patch, step.kind == PatchStep::Disabled))
        return;

    if (step.kind == PatchStep::Added)
        _patches.erase(std::remove(_patches.begin(), _patches.end(), step.patch), _patches.end());
    _undoStack.pop_back();
    _redoStack.push_back(std::move(step));
    [SYToast show:@"Undone" type:SYToastInfo];
    [self.viewController reloadTable];
}

- (void)redo {
    if (_redoStack.empty())
        return;
    PatchStep step = _redoStack.back();
    if (!setEnabled(*step.patch, step.kind != PatchStep::Disabled))
        return;

    if (step.kind == PatchStep::Added)
        _patches.push_back(step.patch);
    _redoStack.pop_back();
    _undoStack.push_back(std::move(step));
    [SYToast show:@"Redone" type:SYToastSuccess];
    [self.viewController reloadTable];
}

@end

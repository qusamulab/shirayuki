#import "SYWatchHandler.h"

#import "Process/AccessTracer.hpp"
#import "SYDispatchUtil.h"
#import "SYDragButton.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import "Values/ValueQuery.hpp"
#import "Workers/Watchpoint.hpp"
#import <algorithm>
#import <optional>

using namespace Shirayuki;

static const NSTimeInterval kRefreshInterval = 0.5;

@interface SYWatchHandler ()
@property (nonatomic, strong) NSTimer *refreshTimer;
@end

@implementation SYWatchHandler

- (instancetype)init {
    self = [super init];
    if (self) {
        // The timer captures self weakly. Capturing it strongly created a cycle
        // — self owns the timer, the run loop owns the timer, and the block owned
        // self — so dealloc never ran, the invalidate below never executed, and
        // the 500 ms refresh kept firing for the life of the process.
        __weak __typeof__(self) weakSelf = self;
        _refreshTimer = [NSTimer
            scheduledTimerWithTimeInterval:kRefreshInterval
                                   repeats:YES
                                     block:^(NSTimer *timer) {
                                         __strong __typeof__(weakSelf) strongSelf = weakSelf;
                                         if (!strongSelf) {
                                             [timer invalidate];
                                             return;
                                         }
                                         // NSTimer block callbacks already run on
                                         // the scheduling run loop, which is main.
                                         if (WatchManager::shared().count() > 0)
                                             [strongSelf.viewController reloadTable];
                                     }];
    }
    return self;
}

- (void)dealloc {
    [_refreshTimer invalidate];
}

- (NSString *)tabTitle {
    return @"Watch";
}
- (NSString *)tabIcon {
    return @"eye";
}
- (NSString *)placeholder {
    return @"0xADDR [type] [>N|<N|=N]";
}
- (NSString *)typeLabel {
    return @"eye";
}
- (NSString *)actionIcon {
    return @"plus.circle.fill";
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }

    NSString *type = @"i32", *condition = nil;
    for (NSString *arg in command.args) {
        if ([arg hasPrefix:@">"] || [arg hasPrefix:@"<"] || [arg hasPrefix:@"="])
            condition = arg;
        else
            type = arg;
    }
    [self watchAddress:command.address chain:{} type:type condition:condition];
}

- (BOOL)watchAddress:(uintptr_t)address
               chain:(const PointerChain &)chain
                type:(NSString *)typeTag
           condition:(NSString *)condition {
    ValueType type = ValueType::Int32;
    if (!SYValueTypeUtil::tryFromString(typeTag, type)) {
        [SYToast show:[NSString stringWithFormat:@"Unknown type: %@", typeTag] type:SYToastError];
        return NO;
    }
    ValueQuery query;
    if (condition && ![self parseCondition:condition type:type into:query])
        return NO;

    auto &wm = WatchManager::shared();
    const uint64_t identifier = chain.empty() ? wm.add(address, type) : wm.add(chain, type);
    if (condition)
        [self notifyWhen:query entry:identifier type:type];
    if (!wm.isRunning())
        wm.start(kWatchIntervalMs);

    [SYToast show:@"Watchpoint added" type:SYToastSuccess];
    [self.viewController reloadTable];
    return YES;
}

// "=5" is how an exact condition is told apart from a type; ValueQuery spells it "5".
- (BOOL)parseCondition:(NSString *)text type:(ValueType)type into:(ValueQuery &)query {
    NSString *plain = [text hasPrefix:@"="] ? [text substringFromIndex:1] : text;
    if (ValueQuery::parse(plain.UTF8String, type, query) && !query.any)
        return YES;
    [SYToast show:[NSString stringWithFormat:@"Invalid condition: %@", text] type:SYToastError];
    return NO;
}

// Once, because a condition such as ">100" would otherwise fire on every poll.
- (void)notifyWhen:(ValueQuery)query entry:(uint64_t)identifier type:(ValueType)type {
    const BOOL onChange = query.mode == CompareMode::Changed;
    WatchManager::shared().setTrigger(
        identifier, query.mode, onChange ? nullptr : query.target.data(),
        onChange ? 0 : valueTypeSize(type), /*oneShot=*/true, [](const WatchEntry &entry) {
            NSString *message =
                [NSString stringWithFormat:@"%@ is now %s", SYFormatAddress(entry.address),
                                           WatchManager::formatValue(entry).c_str()];
            SYOnMain(^{
                // The panel is usually closed while playing, and then a toast is not
                // shown. The button listens for this and draws attention instead.
                [NSNotificationCenter.defaultCenter postNotificationName:SYAttentionNotification
                                                                  object:nil];
                [SYToast show:message type:SYToastWarning];
            });
        });
}

- (void)removeAll {
    WatchManager::shared().removeAll();
    [SYToast show:@"All watches removed" type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return WatchManager::shared().count();
}

- (std::optional<WatchEntry>)entryForRow:(NSInteger)row {
    auto entries = WatchManager::shared().entries();
    if (row < 0 || row >= (NSInteger)entries.size())
        return std::nullopt;
    return entries[row];
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    auto entry = [self entryForRow:row];
    if (!entry)
        return cell;

    // After a change, show it as "previous → current [type]".
    NSString *value = @(WatchManager::formatValue(*entry).c_str());
    NSString *change = [@"= " stringByAppendingString:value];
    if (entry->hasChanged) {
        const auto previous = ValueFormat::format(entry->previousValue.data(), entry->type);
        change = [NSString stringWithFormat:@"%s → %@", previous.c_str(), value];
    }

    NSString *trigger = entry->hasTrigger     ? @" · will notify"
                        : entry->triggerCount ? @" · condition met"
                                              : @"";
    [cell
        configureWithIcon:[SYTheme icon:entry->hasChanged ? @"bolt.fill" : @"eye.fill"
                                   size:14
                                  color:entry->hasChanged ? [SYTheme warning] : [SYTheme success]]
                    title:entry->chain.empty() ? SYFormatAddress(entry->address)
                                               : @(entry->chain.toString().c_str())
                   detail:[NSString
                              stringWithFormat:@"%@ [%@]%@", entry->address ? change : @"no target",
                                               SYValueTypeUtil::shortLabel(entry->type), trigger]
                    badge:entry->changeCount > 0
                              ? [NSString stringWithFormat:@"%llu", entry->changeCount]
                              : nil
               badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    if (auto entry = [self entryForRow:row])
        SYCopy(SYFormatAddress(entry->address), @"Address copied");
}

- (BOOL)canDeleteRow:(NSInteger)row {
    return YES;
}
- (void)deleteRow:(NSInteger)row {
    if (auto entry = [self entryForRow:row])
        WatchManager::shared().remove(entry->id);
}

- (NSString *)statusText {
    NSString *text = [NSString stringWithFormat:@"%ld entries", (long)[self numberOfRows]];
    auto &tracer = AccessTracer::shared();
    if (!tracer.isRunning())
        return text;
    return [text stringByAppendingFormat:@" · tracing %@: %zu writers",
                                         SYFormatAddress(tracer.address()), tracer.hits().size()];
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    auto entry = [self entryForRow:row];
    if (!entry)
        return;
    const uint64_t identifier = entry->id;
    const ValueType type = entry->type;
    if (entry->hasTrigger) {
        [sheet sy_addAction:@"Cancel Notification"
                    handler:^{
                        WatchManager::shared().clearTrigger(identifier);
                        [self.viewController reloadTable];
                    }];
    } else {
        [sheet sy_addAction:@"Notify When…"
                    handler:^{
                        [self promptForCondition:identifier type:type];
                    }];
        [sheet sy_addAction:@"Notify on Next Change"
                    handler:^{
                        [self notifyWhen:ValueQuery::sinceLastScan(CompareMode::Changed)
                                   entry:identifier
                                    type:type];
                        [self.viewController reloadTable];
                    }];
    }
    const uintptr_t address = entry->address;
    if (address && !AccessTracer::shared().isRunning()) {
        [sheet sy_addAction:@"Find What Writes Here"
                    handler:^{
                        [self traceAddress:address size:valueTypeSize(type)];
                    }];
    }
    [self addTracerActionsToSheet:sheet];
    [self.viewController addActionsForAddress:address
                                         type:SYValueTypeUtil::canonicalTag(type)
                                      toSheet:sheet];
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    [self addTracerActionsToSheet:sheet];
    if ([self numberOfRows]) {
        [sheet sy_addAction:@"Remove All"
                    handler:^{
                        [self removeAll];
                    }];
    }
}

- (void)promptForCondition:(uint64_t)identifier type:(ValueType)type {
    UIAlertController *alert =
        [UIAlertController sy_promptWithTitle:@"Notify When"
                                      message:@"100 for exactly 100, >100 above, <100 below."
                                         text:nil
                                  placeholder:SYValueTypeUtil::canonicalTag(type)];
    __weak UIAlertController *prompt = alert;
    [alert sy_addAction:@"Set"
                handler:^{
                    ValueQuery query;
                    NSString *text = [prompt sy_promptText];
                    if (![self parseCondition:text type:type into:query])
                        return;
                    // The trigger has one threshold, so it cannot hold a range.
                    if (query.mode == CompareMode::Between) {
                        [SYToast show:@"Ranges are not supported here" type:SYToastError];
                        return;
                    }
                    [self notifyWhen:query entry:identifier type:type];
                    [self.viewController reloadTable];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

#pragma mark - Finding writers

- (void)traceAddress:(uintptr_t)address size:(size_t)size {
    __block std::string error;
    __block bool started = false;
    SYAsync(
        ^{
            started = AccessTracer::shared().start(address, size, &error);
        },
        ^{
            if (started)
                [SYToast show:@"Tracing. Now make the value change in the app." type:SYToastInfo];
            else
                [SYToast show:@(error.c_str()) type:SYToastError];
            [self.viewController reloadTable];
        });
}

- (void)addTracerActionsToSheet:(UIAlertController *)sheet {
    auto &tracer = AccessTracer::shared();
    const size_t count = tracer.hits().size();
    if (count) {
        [sheet sy_addAction:[NSString stringWithFormat:@"Show %zu Writers", count]
                    handler:^{
                        [self showWriters];
                    }];
    }
    if (tracer.isRunning()) {
        [sheet sy_addAction:@"Stop Tracing"
                    handler:^{
                        // Waits for stopped threads, which may include this one.
                        SYAsync(
                            ^{
                                AccessTracer::shared().stop();
                            },
                            ^{
                                [self.viewController reloadTable];
                            });
                    }];
    }
}

- (void)showWriters {
    static const size_t kMaxListed = 10;
    auto &tracer = AccessTracer::shared();
    UIAlertController *alert = [UIAlertController
        alertControllerWithTitle:[@"Writers of "
                                     stringByAppendingString:SYFormatAddress(tracer.address())]
                         message:@"Tap one to disassemble it."
                  preferredStyle:UIAlertControllerStyleAlert];
    const auto hits = tracer.hits();
    for (size_t i = 0; i < std::min(hits.size(), kMaxListed); i++) {
        const uintptr_t pc = hits[i].pc;
        const PointerChain place = PointerChain::forAddress(pc);
        NSString *name = place.empty() ? SYFormatAddress(pc) : @(place.toString().c_str());
        [alert sy_addAction:[NSString stringWithFormat:@"%@  ×%llu", name, hits[i].count]
                    handler:^{
                        [self.viewController disassembleAddress:pc];
                    }];
    }
    [alert sy_addDismissAction:@"Close"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

@end

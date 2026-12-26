#import "SYWatchHandler.h"

#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "Workers/Watchpoint.hpp"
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
    return @"0xADDR [type:i32|f32|i64]";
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

    NSString *typeTag = [command argAt:0 or:@"i32"];
    ValueType type = ValueType::Int32;
    if (!SYValueTypeUtil::tryFromString(typeTag, type)) {
        [SYToast show:[NSString stringWithFormat:@"Unknown type: %@", typeTag] type:SYToastError];
        return;
    }

    auto &wm = WatchManager::shared();
    wm.add(command.address, type, "");
    if (!wm.isRunning())
        wm.start(kWatchIntervalMs);

    [SYToast show:@"Watchpoint added" type:SYToastSuccess];
    [self.viewController reloadTable];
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

    [cell configureWithIcon:[SYTheme icon:entry->hasChanged ? @"bolt.fill" : @"eye.fill"
                                     size:14
                                    color:entry->hasChanged ? [SYTheme warning] : [SYTheme success]]
                      title:SYFormatAddress(entry->address)
                     detail:[NSString stringWithFormat:@"%@ [%@]", change,
                                                       SYValueTypeUtil::shortLabel(entry->type)]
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

@end

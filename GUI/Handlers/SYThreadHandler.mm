#import "SYThreadHandler.h"
#import "Process/ThreadList.hpp"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiViewController.h"
#import <vector>

using namespace Shirayuki;

@interface SYThreadHandler () {
    std::vector<ThreadInfo> _threads;
}
@end

@implementation SYThreadHandler

- (NSString *)tabTitle {
    return @"Threads";
}
- (NSString *)tabIcon {
    return @"cpu";
}
- (NSString *)placeholder {
    return @"tap → refresh";
}
- (NSString *)typeLabel {
    return @"thr";
}
- (NSString *)actionIcon {
    return @"arrow.clockwise";
}

- (void)performAction:(NSString *)input {
    [self refresh];
}

- (void)refresh {
    _threads = ThreadList::all();
    [SYToast show:[NSString stringWithFormat:@"%zu threads", _threads.size()] type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return _threads.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    const ThreadInfo &thread = _threads[row];
    [cell configureWithIcon:[SYTheme icon:@"cpu.fill" size:14 color:[SYTheme accent]]
                      title:[NSString stringWithFormat:@"tid %llu", thread.tid]
                     detail:[NSString stringWithFormat:@"pc=%@  sp=%@", SYFormatAddress(thread.pc),
                                                       SYFormatAddress(thread.sp)]
                      badge:@(thread.state.c_str())
                 badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    NSString *pc = SYFormatAddress(_threads[row].pc);
    SYCopy(pc, [NSString stringWithFormat:@"Copied %@", pc]);
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    [self.viewController addActionsForAddress:_threads[row].pc type:@"int32" toSheet:sheet];
}

@end

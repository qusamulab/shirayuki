#import "SYPointerHandler.h"
#import "SYDispatchUtil.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "Scan/PointerScan.hpp"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import <vector>

using namespace Shirayuki;

namespace {

struct ChainRow {
    PointerChain chain;
    bool valid; // still resolved to the target right after the scan
};

} // namespace

@interface SYPointerHandler () {
    std::vector<ChainRow> _rows;
}
@property (nonatomic, assign) BOOL scanning;
@end

@implementation SYPointerHandler

- (NSString *)tabTitle {
    return @"Ptr";
}
- (NSString *)tabIcon {
    return @"arrow.triangle.branch";
}
- (NSString *)placeholder {
    return @"0xTARGET [depth] [offset]";
}
- (NSString *)typeLabel {
    return @"ptr";
}
- (NSString *)actionIcon {
    return @"magnifyingglass.circle.fill";
}

- (BOOL)isBusy {
    return _scanning;
}

- (NSString *)statusText {
    return _scanning ? @"Scanning pointers…"
                     : [NSString stringWithFormat:@"%lu chains", (unsigned long)_rows.size()];
}

- (void)performAction:(NSString *)input {
    if (_scanning)
        return;
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }

    PointerScanConfig config;
    config.targetAddress = command.address;
    config.maxDepth = (uint32_t)[command integerArgAt:0 fallback:3 min:1 max:kPointerScanMaxDepth];
    config.maxResults = 50;
    if (NSString *offsetArg = [command argAt:1]) {
        uintptr_t offset = 0;
        if (!SYParseAddress(offsetArg, &offset) || offset > INT64_MAX) {
            [SYToast show:[NSString stringWithFormat:@"Invalid offset: %@", offsetArg]
                     type:SYToastError];
            return;
        }
        config.maxOffset = (int64_t)offset;
    }

    _scanning = YES;
    _rows.clear();
    [self.viewController reloadTable];
    [SYToast show:@"Scanning pointers..." type:SYToastInfo];

    __block std::vector<ChainRow> rows;
    SYAsync(
        ^{
            for (auto &chain : PointerScanner::scan(config)) {
                const bool valid = PointerScanner::validate(chain, config.targetAddress);
                rows.push_back({std::move(chain), valid});
            }
        },
        ^{
            self->_rows = std::move(rows);
            self.scanning = NO;
            [SYToast show:[NSString stringWithFormat:@"%zu chains", self->_rows.size()]
                     type:SYToastSuccess];
            [self.viewController reloadTable];
        });
}

- (NSInteger)numberOfRows {
    return _rows.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];

    const ChainRow &entry = _rows[row];
    UIColor *color = entry.valid ? [SYTheme success] : [SYTheme warning];
    [cell configureWithIcon:[SYTheme icon:@"arrow.triangle.branch" size:14 color:color]
                      title:@(entry.chain.toString().c_str())
                     detail:[NSString stringWithFormat:@"Depth %zu", entry.chain.offsets.size()]
                      badge:entry.valid ? @"OK" : @"??"
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    SYCopy(@(_rows[row].chain.toString().c_str()), @"Chain copied");
}

- (void)didLongPressRow:(NSInteger)row {
    [self didSelectRow:row];
}

@end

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
#import "UIAlertController+SYActions.h"
#import <vector>

using namespace Shirayuki;

namespace {

struct ChainRow {
    PointerChain chain;
    bool valid; // led to the target after the scan, or anywhere after a relaunch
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

- (std::vector<PointerChain>)chains {
    std::vector<PointerChain> chains;
    for (const auto &row : _rows)
        chains.push_back(row.chain);
    return chains;
}

- (void)restoreChains:(const std::vector<PointerChain> &)chains {
    _rows.clear();
    for (const auto &chain : chains)
        _rows.push_back({chain, chain.resolve() != 0});
}

- (void)didSelectRow:(NSInteger)row {
    [self.viewController showActionsForRow:row];
}

- (BOOL)canDeleteRow:(NSInteger)row {
    return YES;
}

- (void)deleteRow:(NSInteger)row {
    _rows.erase(_rows.begin() + row);
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    const PointerChain chain = _rows[row].chain;
    // The scan knows where the value is but not what it is.
    for (NSString *type in @[ @"int32", @"int64", @"float", @"double" ]) {
        [sheet sy_addAction:[NSString stringWithFormat:@"Edit as %@", type]
                    handler:^{
                        [self.viewController showEditorForChain:chain type:type];
                    }];
    }
    [sheet sy_addAction:@"Copy Chain"
                handler:^{
                    SYCopy(@(chain.toString().c_str()), @"Chain copied");
                }];
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    if (_rows.empty())
        return;
    [sheet sy_addAction:@"Keep Chains Leading to…"
                handler:^{
                    [self promptForTarget];
                }];
    [sheet sy_addAction:@"Remove All"
                handler:^{
                    self->_rows.clear();
                    [self.viewController reloadTable];
                }];
}

// Many chains fit by coincidence. Only real ones still lead to the value after the app
// has been relaunched and the value found again.
- (void)promptForTarget {
    UIAlertController *alert = [UIAlertController
        sy_promptWithTitle:@"Keep Chains Leading to"
                   message:@"After a relaunch, find the value again and enter its address."
                      text:nil
               placeholder:@"0xADDR"];
    __weak UIAlertController *prompt = alert;
    [alert sy_addAction:@"Keep"
                handler:^{
                    uintptr_t target = 0;
                    if (!SYParseAddress([prompt sy_promptText], &target) || !target) {
                        [SYToast show:@"Invalid address" type:SYToastError];
                        return;
                    }
                    std::vector<ChainRow> kept;
                    for (const auto &row : self->_rows) {
                        if (PointerScanner::validate(row.chain, target))
                            kept.push_back({row.chain, true});
                    }
                    // More likely a mistyped address than no good chain at all.
                    if (kept.empty()) {
                        [SYToast show:@"No chain leads there. Nothing was removed."
                                 type:SYToastWarning];
                        return;
                    }
                    self->_rows = std::move(kept);
                    [SYToast show:[NSString stringWithFormat:@"%zu chains kept", self->_rows.size()]
                             type:SYToastSuccess];
                    [self.viewController reloadTable];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

@end

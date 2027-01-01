#import "SYSpeedHandler.h"
#import "Process/Speedhack.hpp"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "Values/ValueFormat.hpp"
#import <cstring>
#import <iterator>

using namespace Shirayuki;

static const double kPresets[] = {0.25, 0.5, 1, 1.5, 2, 3, 5, 10};

@implementation SYSpeedHandler

- (NSString *)tabTitle {
    return @"Speed";
}
- (NSString *)tabIcon {
    return @"speedometer";
}
- (NSString *)placeholder {
    return @"Speed, such as 2 or 0.5";
}
- (NSString *)typeLabel {
    return @"×";
}
- (NSString *)actionIcon {
    return @"checkmark";
}

- (NSString *)statusText {
    if (!Speedhack::isInstalled())
        return @"Normal speed";
    if (!Speedhack::hookCount())
        return @"No effect: this app reads the time another way";
    return [NSString stringWithFormat:@"%g× · %zu time functions replaced", Speedhack::scale(),
                                      Speedhack::hookCount()];
}

- (void)performAction:(NSString *)input {
    uint8_t bytes[kMaxValueSize] = {};
    double scale = 0;
    if (ValueFormat::parse(input.UTF8String, ValueType::Float64, bytes))
        std::memcpy(&scale, bytes, sizeof(scale));
    // Written so that NaN is refused too.
    if (!(scale >= kMinSpeedScale && scale <= kMaxSpeedScale)) {
        [SYToast show:[NSString stringWithFormat:@"Enter a speed from %g to %g", kMinSpeedScale,
                                                 kMaxSpeedScale]
                 type:SYToastError];
        return;
    }
    [self setScale:scale];
}

- (void)setScale:(double)scale {
    // Never uninstalled again: going back to real time would turn the app's clocks
    // back. Speed 1 leaves them where they are.
    if (scale != 1 || Speedhack::isInstalled()) {
        if (!Speedhack::install()) {
            [SYToast show:@"Could not replace the time functions" type:SYToastError];
            return;
        }
        Speedhack::setScale(scale);
    }
    [SYToast show:[self statusText] type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return std::size(kPresets);
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    const double scale = kPresets[row];
    const BOOL current = scale == Speedhack::scale();
    UIColor *color = current ? [SYTheme success] : [SYTheme textMuted];
    [cell configureWithIcon:[SYTheme icon:scale < 1 ? @"tortoise.fill" : @"hare.fill"
                                     size:14
                                    color:color]
                      title:[NSString stringWithFormat:@"%g×", scale]
                     detail:scale == 1 ? @"Normal speed" : nil
                      badge:current ? @"ON" : nil
                 badgeColor:color];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    [self setScale:kPresets[row]];
}

@end

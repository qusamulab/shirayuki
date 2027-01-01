#import "SYModuleHandler.h"
#import "Process/Image.hpp"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import <vector>

using namespace Shirayuki;

@interface SYModuleHandler () {
    std::vector<ImageInfo> _images;
}
@property (nonatomic, copy) NSString *filter;
@end

@implementation SYModuleHandler

- (instancetype)init {
    self = [super init];
    if (self) {
        [self refresh];
    }
    return self;
}

- (NSString *)tabTitle {
    return @"Modules";
}
- (NSString *)tabIcon {
    return @"square.stack.3d.up";
}
- (NSString *)placeholder {
    return @"Filter substring...";
}
- (NSString *)typeLabel {
    return @"mod";
}
- (NSString *)actionIcon {
    return @"arrow.clockwise";
}

- (void)performAction:(NSString *)input {
    _filter = input;
    [self refresh];
}

- (void)refresh {
    _images.clear();
    for (auto &image : Image::listAll()) {
        if (_filter.length && [@(image.name.c_str()) rangeOfString:_filter
                                                           options:NSCaseInsensitiveSearch]
                                      .location == NSNotFound)
            continue;
        _images.push_back(std::move(image));
    }
    [SYToast show:[NSString stringWithFormat:@"%zu modules", _images.size()] type:SYToastInfo];
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return _images.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    const ImageInfo &image = _images[row];
    [cell configureWithIcon:[SYTheme icon:@"square.stack.3d.up.fill" size:14 color:[SYTheme accent]]
                      title:@(image.name.c_str()).lastPathComponent
                     detail:[NSString stringWithFormat:@"base=%@  slide=%@",
                                                       SYFormatAddress(image.base),
                                                       SYFormatAddress(image.slide)]
                      badge:nil
                 badgeColor:nil];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    NSString *base = SYFormatAddress(_images[row].base);
    SYCopy(base, [NSString stringWithFormat:@"Base %@", base]);
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    NSString *path = @(_images[row].name.c_str());
    [sheet sy_addAction:@"Search in This Module"
                handler:^{
                    [self.viewController searchInImage:path];
                }];
    [sheet sy_addAction:@"Copy Path"
                handler:^{
                    SYCopy(path, @"Path copied");
                }];
    [self.viewController addActionsForAddress:_images[row].base type:@"int32" toSheet:sheet];
}

@end

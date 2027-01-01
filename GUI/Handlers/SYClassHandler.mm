#import "SYClassHandler.h"
#import "SYClassList.hpp"
#import "SYDispatchUtil.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import <string>
#import <vector>

// A list of classes, or the members of one of them. Its first row then leads back.
@interface SYClassHandler () {
    std::vector<std::string> _names;
    std::string _open; // empty while the classes are listed
    std::vector<SYClassMember> _members;
}
@property (nonatomic, assign) BOOL loading;
@end

@implementation SYClassHandler

- (NSString *)tabTitle {
    return @"Classes";
}
- (NSString *)tabIcon {
    return @"curlybraces";
}
- (NSString *)placeholder {
    return @"Part of a class name; empty = all";
}
- (NSString *)typeLabel {
    return @"cls";
}
- (NSString *)actionIcon {
    return @"magnifyingglass";
}

- (BOOL)isBusy {
    return _loading;
}

- (NSString *)statusText {
    if (_loading)
        return @"Listing classes…";
    if (_open.empty())
        return [NSString stringWithFormat:@"%zu classes", _names.size()];
    const std::string parent = SYSuperclassName(_open);
    NSString *members = [NSString stringWithFormat:@"%zu members", _members.size()];
    return parent.empty() ? members
                          : [members stringByAppendingFormat:@" · inherits %@", @(parent.c_str())];
}

- (NSString *)emptyStateMessage {
    return @"The app's Objective-C classes\nEnter part of a name, or leave it empty for all.\n"
           @"A system class needs its full name.";
}

- (void)performAction:(NSString *)input {
    if (_loading)
        return;
    _loading = YES;
    _open.clear();
    [self.viewController reloadTable];
    const std::string filter =
        [input stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].UTF8String;
    __block std::vector<std::string> names;
    SYAsync(
        ^{
            names = SYClassNames(filter);
        },
        ^{
            self->_names = std::move(names);
            self.loading = NO;
            [self.viewController reloadTable];
        });
}

- (void)openClass:(const std::string &)name {
    _open = name;
    _members = name.empty() ? std::vector<SYClassMember>{} : SYClassMembers(name);
    [self.viewController reloadTable];
}

- (NSInteger)numberOfRows {
    return _open.empty() ? _names.size() : _members.size() + 1;
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    if (_open.empty() || row == 0) {
        const BOOL back = !_open.empty();
        [cell configureWithIcon:[SYTheme icon:back ? @"chevron.left" : @"curlybraces"
                                         size:14
                                        color:[SYTheme accent]]
                          title:@((back ? _open : _names[row]).c_str())
                         detail:back ? @"Back to the list" : nil
                          badge:nil
                     badgeColor:nil];
        return cell;
    }

    const SYClassMember &member = _members[row - 1];
    const BOOL ivar = member.kind == SYClassMember::Ivar;
    NSString *prefix = ivar ? @"" : member.kind == SYClassMember::ClassMethod ? @"+ " : @"- ";
    [cell configureWithIcon:[SYTheme icon:ivar ? @"tag" : @"function"
                                     size:14
                                    color:ivar ? [SYTheme info] : [SYTheme success]]
                      title:[prefix stringByAppendingString:@(member.name.c_str())]
                     detail:[NSString
                                stringWithFormat:@"%@  %s",
                                                 ivar ? [NSString stringWithFormat:@"+0x%tX",
                                                                                   member.offset]
                                                      : SYFormatAddress(member.address),
                                                 member.type.c_str()]
                      badge:ivar ? @"IVAR" : nil
                 badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    if (_open.empty()) {
        [self openClass:std::string(_names[row])];
    } else if (row == 0) {
        [self openClass:""];
    } else {
        [self.viewController showActionsForRow:row];
    }
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    if (!_open.empty() && row > 0) {
        const SYClassMember member = _members[row - 1];
        if (member.address) {
            [sheet sy_addAction:@"Patch…"
                        handler:^{
                            [self.viewController preparePatchAtAddress:member.address];
                        }];
            [self.viewController addActionsForAddress:member.address type:@"uint32" toSheet:sheet];
        }
        [sheet sy_addAction:@"Copy Name"
                    handler:^{
                        SYCopy(@(member.name.c_str()), @"Name copied");
                    }];
        return;
    }
    NSString *name = @((_open.empty() ? _names[row] : _open).c_str());
    [sheet sy_addAction:@"Copy Name"
                handler:^{
                    SYCopy(name, @"Name copied");
                }];
}

@end

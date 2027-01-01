#import "SYBookmarkHandler.h"
#import "Access/Memory.hpp"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"

using namespace Shirayuki;

@interface SYBookmarkHandler () {
    std::vector<Bookmark> _bookmarks;
}
@end

@implementation SYBookmarkHandler

- (NSString *)tabTitle {
    return @"Saved";
}
- (NSString *)tabIcon {
    return @"bookmark.fill";
}
- (NSString *)placeholder {
    return @"0xADDR [type] [name]";
}
- (NSString *)typeLabel {
    return @"sav";
}
- (NSString *)actionIcon {
    return @"plus";
}

- (std::vector<Bookmark>)bookmarks {
    return _bookmarks;
}

- (void)restoreBookmarks:(const std::vector<Bookmark> &)bookmarks {
    _bookmarks = bookmarks;
}

- (void)performAction:(NSString *)input {
    SYCommand *command = [SYCommand parse:input minArgs:0];
    if (!command.ok) {
        [SYToast show:command.error type:SYToastError];
        return;
    }
    // The type may be left out, so an unknown one is taken as part of the name.
    ValueType type = ValueType::Int32;
    const NSUInteger nameStart = SYValueTypeUtil::tryFromString([command argAt:0], type) ? 1 : 0;
    NSArray *words =
        [command.args subarrayWithRange:NSMakeRange(nameStart, command.args.count - nameStart)];
    [self addAddress:command.address chain:{} type:type name:[words componentsJoinedByString:@" "]];
}

- (void)addAddress:(uintptr_t)address
             chain:(const PointerChain &)chain
              type:(ValueType)type
              name:(NSString *)name {
    Bookmark bookmark;
    bookmark.name = name.UTF8String;
    bookmark.address = address;
    bookmark.type = type;
    bookmark.chain = chain;
    _bookmarks.push_back(std::move(bookmark));
    [SYToast show:@"Bookmark added" type:SYToastSuccess];
    [self.viewController reloadTable];
}

- (void)promptForAddress:(uintptr_t)address
                   chain:(const PointerChain &)chain
                    type:(NSString *)type {
    const PointerChain saved = chain;
    const BOOL portable = !chain.empty() || !PointerChain::forAddress(address).empty();
    UIAlertController *alert = [UIAlertController
        sy_promptWithTitle:@"Add Bookmark"
                   message:portable ? @"This address can be found again after a relaunch."
                                    : @"This address is valid until the app quits. Bookmark a "
                                      @"pointer chain to it to keep it longer."
                      text:nil
               placeholder:@"name"];
    __weak UIAlertController *prompt = alert;
    [alert sy_addAction:@"Add"
                handler:^{
                    [self addAddress:address
                               chain:saved
                                type:SYValueTypeUtil::fromString(type)
                                name:[prompt sy_promptText]];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

- (NSInteger)numberOfRows {
    return _bookmarks.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];
    const Bookmark &bookmark = _bookmarks[row];
    const uintptr_t address = bookmark.resolve();

    NSString *place =
        bookmark.chain.empty() ? SYFormatAddress(address) : @(bookmark.chain.toString().c_str());
    NSString *value = @"<unreadable>";
    uint8_t bytes[kMaxValueSize] = {};
    if (!address)
        value = bookmark.chain.empty() ? @"from an earlier launch" : @"no target right now";
    else if (Memory::read(address, bytes, valueTypeSize(bookmark.type)) == Status::Success)
        value = @(ValueFormat::formatDisplay(bytes, bookmark.type).c_str());

    UIColor *color = address ? [SYTheme accent] : [SYTheme textMuted];
    [cell configureWithIcon:[SYTheme icon:@"bookmark.fill" size:14 color:color]
                      title:bookmark.name.empty() ? place : @(bookmark.name.c_str())
                     detail:address && !bookmark.name.empty()
                                ? [NSString stringWithFormat:@"%@  %@", value, place]
                                : value
                      badge:SYValueTypeUtil::shortLabel(bookmark.type)
                 badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    const Bookmark bookmark = _bookmarks[row];
    NSString *type = SYValueTypeUtil::canonicalTag(bookmark.type);
    if (!bookmark.chain.empty())
        [self.viewController showEditorForChain:bookmark.chain type:type];
    else if (bookmark.address)
        [self.viewController showModifyAlertForAddress:bookmark.address type:type];
    else
        [SYToast show:@"Find this value again and bookmark it" type:SYToastWarning];
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    [self.viewController addActionsForAddress:_bookmarks[row].resolve()
                                         type:SYValueTypeUtil::canonicalTag(_bookmarks[row].type)
                                      toSheet:sheet];
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    [sheet sy_addAction:@"Save Session Now"
                handler:^{
                    const BOOL saved = [self.viewController saveSession];
                    [SYToast show:saved ? @"Session saved" : @"Could not save the session"
                             type:saved ? SYToastSuccess : SYToastError];
                }];
}

- (BOOL)canDeleteRow:(NSInteger)row {
    return YES;
}

- (void)deleteRow:(NSInteger)row {
    _bookmarks.erase(_bookmarks.begin() + row);
}

@end

#import <UIKit/UIKit.h>

@class ShirayukiViewController;

@protocol SYTabHandler <NSObject>
@required
// The panel, set once before the handler is used.
@property (nonatomic, weak) ShirayukiViewController *viewController;

- (NSString *)tabTitle;
- (NSString *)tabIcon; // SF Symbol name
- (NSString *)placeholder;
- (NSString *)typeLabel;
- (NSString *)actionIcon; // SF Symbol for action button

- (void)performAction:(NSString *)input;
- (NSInteger)numberOfRows;
- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView;

@optional
- (BOOL)isBusy;
- (NSString *)statusText;
- (NSString *)emptyStateMessage;
- (void)didSelectRow:(NSInteger)row;
- (BOOL)canDeleteRow:(NSInteger)row;
- (void)deleteRow:(NSInteger)row;
- (void)didLongPressRow:(NSInteger)row;
- (CGFloat)rowHeight;
/// Menu of the type button, rebuilt whenever the panel refreshes. Without one the
/// button only shows typeLabel.
- (UIMenu *)typeMenu;
/// Actions for a long press on a row, used instead of didLongPressRow:. The list may
/// change while the sheet is open, so capture the item rather than its row.
- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet;
/// Actions for a long press on the action button. Nothing is shown if none are added.
- (void)addActionsToSheet:(UIAlertController *)sheet;
@end

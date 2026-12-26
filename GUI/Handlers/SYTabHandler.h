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
@end

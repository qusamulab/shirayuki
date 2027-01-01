#pragma once

#import "SYTabHandler.h"
#import "Session/Session.hpp"
#import "ShirayukiViewController.h"

// Tag of the narrow bar's Reset button. The others carry their CompareMode.
static const NSInteger kNarrowResetTag = -1;

// Used by tabs that do not implement rowHeight.
static const CGFloat kDefaultRowHeight = 56;

@class SYPanelTabBar, SYSearchHandler, SYPatchHandler, SYFreezeHandler, SYWatchHandler,
    SYPointerHandler, SYBookmarkHandler, SYBrowseHandler, SYDumpHandler, SYSearchHistoryView;

@interface ShirayukiViewController () <UITableViewDelegate, UITableViewDataSource,
                                       UITextFieldDelegate>
@property (nonatomic, strong) UIView *headerView;
@property (nonatomic, strong) SYPanelTabBar *tabBar;
@property (nonatomic, strong) UIView *inputContainer;
@property (nonatomic, strong) UITextField *inputField;
@property (nonatomic, strong) UIButton *actionButton;
@property (nonatomic, strong) UIButton *typeButton;
@property (nonatomic, strong) UIScrollView *narrowBar; // for search narrowing buttons
@property (nonatomic, strong) UILabel *statusLabel;
@property (nonatomic, strong) UITableView *tableView;
@property (nonatomic, strong) SYSearchHistoryView *historyView;
@property (nonatomic, strong) UIActivityIndicatorView *activityIndicator;
@property (nonatomic, strong) UILabel *emptyStateLabel;
@property (nonatomic, strong) NSLayoutConstraint *narrowHeightConstraint;
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, NSString *> *inputDrafts;

@property (nonatomic, strong) NSArray<id<SYTabHandler>> *handlers;
@property (nonatomic, assign) NSInteger currentTabIndex;

@property (nonatomic, strong) SYSearchHandler *searchHandler;
@property (nonatomic, strong) SYPatchHandler *patchHandler;
@property (nonatomic, strong) SYFreezeHandler *freezeHandler;
@property (nonatomic, strong) SYWatchHandler *watchHandler;
@property (nonatomic, strong) SYPointerHandler *pointerHandler;
@property (nonatomic, strong) SYBookmarkHandler *bookmarkHandler;
@property (nonatomic, strong) SYBrowseHandler *browseHandler;
@property (nonatomic, strong) SYDumpHandler *dumpHandler;

@property (nonatomic, assign) std::vector<Shirayuki::Session::PatchRecord> unavailablePatches;
// What restoring the session did, shown when the panel first appears.
@property (nonatomic, copy) NSString *restoreMessage;

- (id<SYTabHandler>)currentHandler;
- (BOOL)currentHandlerIsBusy;
- (void)closeTapped;
- (void)tabTapped:(UIButton *)sender;
- (void)showTab:(id<SYTabHandler>)handler input:(NSString *)input;
- (void)updateTypeMenu;
- (void)dismissHistory;
- (void)actionTapped;
- (void)narrowTapped:(UIButton *)sender;
- (void)handleDrag:(UIPanGestureRecognizer *)gesture;
- (void)handleLongPress:(UILongPressGestureRecognizer *)gesture;
@end

@interface ShirayukiViewController (Layout)
- (void)buildHeader;
- (void)buildTabBar;
- (void)buildInputArea;
- (void)buildNarrowBar;
- (void)buildTableView;
- (void)setupGestures;
@end

@interface ShirayukiViewController (Actions)
- (void)actionLongPressed:(UILongPressGestureRecognizer *)gesture;
@end

@interface ShirayukiViewController (SessionRestore)
/// Load what the last launch saved. Writes no memory, except for patches marked to
/// be applied at launch.
- (void)restoreSession;
@end

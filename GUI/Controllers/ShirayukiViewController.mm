#import "SYBookmarkHandler.h"
#import "SYBrowseHandler.h"
#import "SYClassHandler.h"
#import "SYDumpHandler.h"
#import "SYFeedback.h"
#import "SYFreezeHandler.h"
#import "SYModuleHandler.h"
#import "SYPanelTabBar.h"
#import "SYPatchHandler.h"
#import "SYPointerHandler.h"
#import "SYSearchHandler.h"
#import "SYSearchHistoryView.h"
#import "SYSpeedHandler.h"
#import "SYTabHandler.h"
#import "SYTheme.h"
#import "SYThreadHandler.h"
#import "SYToast.h"
#import "SYWatchHandler.h"
#import "ShirayukiViewController+Private.h"
#import "ShirayukiWindow.h"

using namespace Shirayuki;

@implementation ShirayukiViewController

- (void)viewDidLoad {
    [super viewDidLoad];

    self.view.backgroundColor = [SYTheme bgPrimary];
    self.view.layer.cornerRadius = [SYTheme radiusLarge];
    self.view.clipsToBounds = YES;
    self.view.layer.borderColor = [SYTheme border].CGColor;
    self.view.layer.borderWidth = 0.5;

    [SYToast setPresentationView:self.view];
    _inputDrafts = [NSMutableDictionary new];
    [self setupHandlers];
    [self buildHeader];
    [self buildTabBar];
    [self buildInputArea];
    [self buildNarrowBar];
    [self buildTableView];
    [self setupGestures];
    [self restoreSession];
    [self updateForCurrentTab:NO];

    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(appDidEnterBackground)
                                                 name:UIApplicationDidEnterBackgroundNotification
                                               object:nil];
}

- (void)dealloc {
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_restoreMessage)
        [SYToast show:_restoreMessage type:SYToastInfo duration:4];
    _restoreMessage = nil;
}

- (void)appDidEnterBackground {
    [self saveSession];
}

- (void)setupHandlers {
    // Handlers the panel addresses by name; the rest are only reached as tabs.
    _searchHandler = [SYSearchHandler new];
    _patchHandler = [SYPatchHandler new];
    _freezeHandler = [SYFreezeHandler new];
    _watchHandler = [SYWatchHandler new];
    _pointerHandler = [SYPointerHandler new];
    _bookmarkHandler = [SYBookmarkHandler new];
    _browseHandler = [SYBrowseHandler new];
    _dumpHandler = [SYDumpHandler new];

    _handlers = @[
        _searchHandler, _patchHandler, _freezeHandler, _watchHandler, _pointerHandler,
        _bookmarkHandler, _browseHandler, _dumpHandler, [SYClassHandler new], [SYSpeedHandler new],
        [SYThreadHandler new], [SYModuleHandler new]
    ];
    for (id<SYTabHandler> handler in _handlers)
        handler.viewController = self;
    _currentTabIndex = [_handlers indexOfObject:_searchHandler];
}

- (id<SYTabHandler>)currentHandler {
    return _handlers[_currentTabIndex];
}

- (BOOL)currentHandlerIsBusy {
    id<SYTabHandler> handler = [self currentHandler];
    return [handler respondsToSelector:@selector(isBusy)] && [handler isBusy];
}

#pragma mark - Tab

- (void)tabTapped:(UIButton *)sender {
    if (sender.tag != _currentTabIndex)
        [self selectTab:sender.tag];
}

- (void)showTab:(id<SYTabHandler>)handler input:(NSString *)input {
    [self selectTab:[_handlers indexOfObject:handler]];
    if (input)
        _inputField.text = input;
}

- (void)selectTab:(NSInteger)index {
    _inputDrafts[@(_currentTabIndex)] = _inputField.text ?: @"";
    [self dismissHistory];
    [_inputField resignFirstResponder];
    _currentTabIndex = index;
    _inputField.text = _inputDrafts[@(_currentTabIndex)] ?: @"";
    [self updateForCurrentTab:YES];
    [_tableView reloadData];
}

- (void)updateForCurrentTab:(BOOL)animated {
    [_tabBar selectTabAtIndex:_currentTabIndex animated:animated];
    [self updateInputArea];
    [self updateTypeMenu];
    [self updateNarrowBar];
    [self updateTableArea];
}

- (void)updateInputArea {
    id<SYTabHandler> h = [self currentHandler];
    const BOOL busy = [self currentHandlerIsBusy];

    _inputField.enabled = !busy;
    _inputField.accessibilityLabel = [NSString stringWithFormat:@"%@ input", [h tabTitle]];
    _inputField.attributedPlaceholder = [[NSAttributedString alloc]
        initWithString:[h placeholder]
            attributes:@{NSForegroundColorAttributeName : [SYTheme textMuted]}];

    // The spinner takes the icon's place inside the button.
    if (busy)
        [_activityIndicator startAnimating];
    else
        [_activityIndicator stopAnimating];
    _actionButton.enabled = !busy;
    _actionButton.alpha = busy ? 0.55 : 1;
    [_actionButton
        setImage:busy ? nil : [SYTheme icon:[h actionIcon] size:16 color:[SYTheme onFill]]
        forState:UIControlStateNormal];
    _actionButton.accessibilityLabel =
        h == self.searchHandler
            ? (self.searchHandler.isNarrowing ? @"Narrow results" : @"Search memory")
            : [h tabTitle];
}

// Shown only for a search that has results to narrow.
- (void)updateNarrowBar {
    const BOOL visible =
        [self currentHandler] == self.searchHandler && self.searchHandler.isNarrowing;
    const BOOL busy = [self currentHandlerIsBusy];
    _narrowBar.hidden = !visible;
    _narrowHeightConstraint.constant = visible ? 32 : 0;
    _narrowBar.userInteractionEnabled = !busy;
    _narrowBar.alpha = busy ? 0.5 : 1;
}

- (void)updateTableArea {
    id<SYTabHandler> h = [self currentHandler];
    const BOOL busy = [self currentHandlerIsBusy];

    _statusLabel.text = [h respondsToSelector:@selector(statusText)]
                            ? [h statusText]
                            : [NSString stringWithFormat:@"%ld entries", (long)[h numberOfRows]];
    _emptyStateLabel.text =
        [h respondsToSelector:@selector(emptyStateMessage)]
            ? [h emptyStateMessage]
            : [NSString stringWithFormat:@"No %@ entries yet\n%@", [h tabTitle], [h placeholder]];
    _tableView.backgroundView = !busy && [h numberOfRows] == 0 ? _emptyStateLabel : nil;
    _tableView.userInteractionEnabled = !busy;
    _tableView.rowHeight =
        [h respondsToSelector:@selector(rowHeight)] ? [h rowHeight] : kDefaultRowHeight;
}

#pragma mark - Actions

- (void)closeTapped {
    BOOL motion = !UIAccessibilityIsReduceMotionEnabled();
    [UIView animateWithDuration:0.2
        animations:^{
            if (motion)
                [ShirayukiWindow shared].transform = CGAffineTransformMakeScale(0.9, 0.9);
            [ShirayukiWindow shared].alpha = 0;
        }
        completion:^(BOOL finished) {
            [[ShirayukiWindow shared] hide];
            [ShirayukiWindow shared].transform = CGAffineTransformIdentity;
            [ShirayukiWindow shared].alpha = 1;
        }];
}

- (void)updateTypeMenu {
    id<SYTabHandler> h = [self currentHandler];
    UIMenu *menu = [h respondsToSelector:@selector(typeMenu)] ? [h typeMenu] : nil;
    _typeButton.menu = menu;
    _typeButton.enabled = menu && ![self currentHandlerIsBusy];
    _typeButton.accessibilityLabel = menu ? menu.title : @"Value type";
    _typeButton.accessibilityValue = [h typeLabel];
    [_typeButton setTitle:[h typeLabel] forState:UIControlStateNormal];
}

- (void)actionTapped {
    if ([self currentHandlerIsBusy])
        return;
    [self dismissHistory];
    NSString *input = _inputField.text;
    [_inputField resignFirstResponder];
    SYHaptic(UIImpactFeedbackStyleLight);
    [[self currentHandler] performAction:input ?: @""];
}

- (void)narrowTapped:(UIButton *)sender {
    if (sender.tag == kNarrowResetTag)
        [self.searchHandler resetSearch];
    else
        [self.searchHandler narrow:(CompareMode)sender.tag input:_inputField.text ?: @""];
    [self updateForCurrentTab:NO];
}

#pragma mark - Search history dropdown

- (void)showSearchHistory {
    if ([self currentHandler] != self.searchHandler || [self.searchHandler isBusy])
        return;
    if (!_historyView)
        _historyView = [SYSearchHistoryView new];
    __weak typeof(self) weakSelf = self;
    [_historyView showInView:self.view
                   belowView:_inputContainer
               alignedToView:_inputField
                     entries:[self.searchHandler searchHistory]
                   selection:^(NSString *entry) {
                       __strong typeof(weakSelf) self = weakSelf;
                       if (!self)
                           return;
                       self.inputField.text = entry;
                       [self.inputField resignFirstResponder];
                   }];
}

- (void)dismissHistory {
    [_historyView dismiss];
}

#pragma mark - Drag

- (void)handleDrag:(UIPanGestureRecognizer *)gesture {
    UIWindow *window = [ShirayukiWindow shared];
    CGPoint translation = [gesture translationInView:window.superview];
    CGRect bounds = CGRectInset(window.screen.bounds, 8, 8);
    CGFloat halfWidth = CGRectGetWidth(window.bounds) / 2;
    CGFloat halfHeight = CGRectGetHeight(window.bounds) / 2;
    window.center =
        CGPointMake(MIN(MAX(window.center.x + translation.x, CGRectGetMinX(bounds) + halfWidth),
                        CGRectGetMaxX(bounds) - halfWidth),
                    MIN(MAX(window.center.y + translation.y, CGRectGetMinY(bounds) + halfHeight),
                        CGRectGetMaxY(bounds) - halfHeight));
    [gesture setTranslation:CGPointZero inView:window.superview];
}

- (void)handleLongPress:(UILongPressGestureRecognizer *)gesture {
    if (gesture.state != UIGestureRecognizerStateBegan)
        return;

    CGPoint point = [gesture locationInView:_tableView];
    NSIndexPath *indexPath = [_tableView indexPathForRowAtPoint:point];
    if (!indexPath)
        return;

    id<SYTabHandler> h = [self currentHandler];
    if ([h respondsToSelector:@selector(addActionsForRow:toSheet:)])
        [self showActionsForRow:indexPath.row];
    else if ([h respondsToSelector:@selector(didLongPressRow:)])
        [h didLongPressRow:indexPath.row];
}

#pragma mark - Public

- (void)reloadTable {
    [_tableView reloadData];
    [self updateForCurrentTab:NO];
}

#pragma mark - UITableView

- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section {
    return [[self currentHandler] numberOfRows];
}

- (UITableViewCell *)tableView:(UITableView *)tableView
         cellForRowAtIndexPath:(NSIndexPath *)indexPath {
    return [[self currentHandler] cellForRow:indexPath.row inTableView:tableView];
}

- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)indexPath {
    id<SYTabHandler> h = [self currentHandler];
    if ([h respondsToSelector:@selector(didSelectRow:)]) {
        [h didSelectRow:indexPath.row];
    }
}

- (BOOL)tableView:(UITableView *)tableView canEditRowAtIndexPath:(NSIndexPath *)indexPath {
    id<SYTabHandler> h = [self currentHandler];
    if ([h respondsToSelector:@selector(canDeleteRow:)]) {
        return [h canDeleteRow:indexPath.row];
    }
    return NO;
}

- (void)tableView:(UITableView *)tableView
    commitEditingStyle:(UITableViewCellEditingStyle)style
     forRowAtIndexPath:(NSIndexPath *)indexPath {
    if (style != UITableViewCellEditingStyleDelete)
        return;
    id<SYTabHandler> h = [self currentHandler];
    if ([h respondsToSelector:@selector(deleteRow:)]) {
        [h deleteRow:indexPath.row];
        [tableView deleteRowsAtIndexPaths:@[ indexPath ]
                         withRowAnimation:UITableViewRowAnimationFade];
    }
}

#pragma mark - UITextField

- (BOOL)textFieldShouldReturn:(UITextField *)textField {
    [self dismissHistory];
    [self actionTapped];
    return YES;
}

- (void)textFieldDidBeginEditing:(UITextField *)textField {
    if ([self currentHandler] == self.searchHandler) {
        [self showSearchHistory];
    }
}

- (void)textFieldDidEndEditing:(UITextField *)textField {
    [self dismissHistory];
}

@end

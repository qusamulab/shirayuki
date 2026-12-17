// Standalone UIKit host. No tweak entry point, tab handlers or C++ library.
#import "SYAppearance.h"
#import "SYPanelHeader.h"
#import "SYPanelTabBar.h"
#import "SYResultCell.h"
#import "SYTheme.h"
#import "SYToast.h"

static int checks;
static NSMutableString *failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(condition))                                                                          \
            [failures appendFormat:@"FAIL line %d: %s\n", __LINE__, #condition];                   \
    } while (0)

static double linear(double component) {
    return component <= 0.04045 ? component / 12.92 : pow((component + 0.055) / 1.055, 2.4);
}

static double luminance(UIColor *color, UITraitCollection *traits) {
    CGFloat r, g, b;
    [[color resolvedColorWithTraitCollection:traits] getRed:&r green:&g blue:&b alpha:nil];
    return 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);
}

static double contrast(UIColor *a, UIColor *b, UITraitCollection *traits) {
    double x = luminance(a, traits), y = luminance(b, traits);
    return (MAX(x, y) + 0.05) / (MIN(x, y) + 0.05);
}

static void testPalette(UIUserInterfaceStyle style) {
    UITraitCollection *traits = [UITraitCollection traitCollectionWithUserInterfaceStyle:style];
    for (UIColor *surface in @[ SYTheme.bgPrimary, SYTheme.bgSecondary, SYTheme.bgTertiary ]) {
        for (UIColor *ink in
             @[ SYTheme.textPrimary, SYTheme.textSecondary, SYTheme.textMuted, SYTheme.accent ])
            CHECK(contrast(ink, surface, traits) >= 4.5);
    }
    for (UIColor *fill in @[
             SYTheme.accent, SYTheme.accentDim, SYTheme.textMuted, SYTheme.success, SYTheme.warning,
             SYTheme.danger, SYTheme.info
         ])
        CHECK(contrast(SYTheme.onFill, fill, traits) >= 4.5);
}

static void testMenu(UIViewController *panel, UIButton *button, NSUserDefaults *defaults) {
    CHECK(panel.overrideUserInterfaceStyle == UIUserInterfaceStyleDark);
    CHECK(button.menu.children.count == 3);
    CHECK(button.menu.options & UIMenuOptionsSingleSelection);
    CHECK([button.accessibilityValue isEqual:@"Dark"]);
    CHECK(CGRectGetWidth(button.bounds) >= 44 && CGRectGetHeight(button.bounds) >= 44);
    UIUserInterfaceStyle hostStyle = panel.parentViewController.overrideUserInterfaceStyle;
    for (UIAction *action in button.menu.children) {
        [button sendAction:action];
        UIUserInterfaceStyle style = [action.title isEqual:@"Light"] ? UIUserInterfaceStyleLight
                                     : [action.title isEqual:@"Dark"]
                                         ? UIUserInterfaceStyleDark
                                         : UIUserInterfaceStyleUnspecified;
        CHECK(panel.overrideUserInterfaceStyle == style);
        CHECK(panel.parentViewController.overrideUserInterfaceStyle == hostStyle);
        CHECK([button.accessibilityValue isEqual:action.title]);

        UIViewController *next = [UIViewController new];
        UIButton *restored = [UIButton buttonWithType:UIButtonTypeSystem];
        [SYAppearance configureButton:restored forPanel:next defaults:defaults];
        CHECK(next.overrideUserInterfaceStyle == style);
        for (UIAction *item in restored.menu.children)
            CHECK((item.state == UIMenuElementStateOn) == [item.title isEqual:action.title]);
    }
}

static void testTabs(SYPanelTabBar *tabs, UIButton *first, UIButton *last) {
    CHECK(CGRectGetHeight(tabs.bounds) == 44);
    CHECK(CGRectContainsRect(tabs.bounds, first.frame));
    CHECK(first.accessibilityTraits & UIAccessibilityTraitSelected);
    CHECK(!(last.accessibilityTraits & UIAccessibilityTraitSelected));
    [tabs selectTabAtIndex:last.tag animated:NO];
    CHECK(CGRectContainsRect(tabs.bounds, last.frame));
    CHECK(!(first.accessibilityTraits & UIAccessibilityTraitSelected));
    CHECK(last.accessibilityTraits & UIAccessibilityTraitSelected);
    tabs.contentOffset = CGPointZero;
    [tabs selectTabAtIndex:last.tag animated:NO];
    CHECK(tabs.contentOffset.x == 0);
    [tabs selectTabAtIndex:NSNotFound animated:NO];
    CHECK(last.accessibilityTraits & UIAccessibilityTraitSelected);
}

static void testReuse(SYResultCell *cell) {
    [cell layoutIfNeeded];
    CGFloat withBadge = CGRectGetWidth(cell.titleLabel.bounds);
    CHECK(withBadge > 0);
    CHECK([cell.accessibilityLabel isEqual:@"Appearance, Follows the panel, UI"]);
    [cell prepareForReuse];
    CHECK(!cell.accessibilityLabel.length && !cell.titleLabel.text && !cell.badgeLabel.text);
    [cell configureWithIcon:nil title:@"Appearance" detail:nil badge:nil badgeColor:nil];
    [cell layoutIfNeeded];
    CHECK(cell.badgeLabel.hidden && cell.detailLabel.hidden);
    CHECK(CGRectGetWidth(cell.titleLabel.bounds) > withBadge);
    CHECK([cell.accessibilityLabel isEqual:@"Appearance"]);
}

@interface SYTestScene : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation SYTestScene

- (void)scene:(UIScene *)scene
    willConnectToSession:(UISceneSession *)session
                 options:(UISceneConnectionOptions *)connectionOptions {
    UIViewController *host = [UIViewController new];
    host.view.backgroundColor = UIColor.systemGray5Color;
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = host;

    UIViewController *panel = [UIViewController new];
    [host addChildViewController:panel];
    CGFloat width = MIN(360, CGRectGetWidth(host.view.bounds) - 24);
    panel.view.bounds = CGRectMake(0, 0, width, 216);
    panel.view.center = host.view.center;
    panel.view.backgroundColor = SYTheme.bgPrimary;
    panel.view.layer.cornerRadius = SYTheme.radiusLarge;
    panel.view.clipsToBounds = YES;
    [host.view addSubview:panel.view];
    [panel didMoveToParentViewController:host];

    SYPanelHeader *header = [SYPanelHeader new];
    header.translatesAutoresizingMaskIntoConstraints = NO;
    [panel.view addSubview:header];
    BOOL preview = [NSProcessInfo.processInfo.arguments containsObject:@"--preview"];
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    if (!preview) {
        NSString *suite = @"org.shirayuki.AppearanceTests.isolated";
        defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];
        [defaults removePersistentDomainForName:suite];
    }
    [SYAppearance configureButton:header.appearanceButton forPanel:panel defaults:defaults];

    SYPanelTabBar *tabs = [SYPanelTabBar new];
    tabs.translatesAutoresizingMaskIntoConstraints = NO;
    [panel.view addSubview:tabs];
    [NSLayoutConstraint activateConstraints:@[
        [header.topAnchor constraintEqualToAnchor:panel.view.topAnchor],
        [header.leadingAnchor constraintEqualToAnchor:panel.view.leadingAnchor],
        [header.trailingAnchor constraintEqualToAnchor:panel.view.trailingAnchor],
        [tabs.topAnchor constraintEqualToAnchor:header.bottomAnchor],
        [tabs.leadingAnchor constraintEqualToAnchor:panel.view.leadingAnchor],
        [tabs.trailingAnchor constraintEqualToAnchor:panel.view.trailingAnchor],
    ]];
    UIButton *first = [tabs addTabWithTitle:@"Overview" symbol:@"square.grid.2x2"];
    [tabs addTabWithTitle:@"Colors" symbol:@"paintpalette"];
    [tabs addTabWithTitle:@"Typography" symbol:@"textformat"];
    [tabs addTabWithTitle:@"Motion" symbol:@"waveform"];
    UIButton *last = [tabs addTabWithTitle:@"Accessibility" symbol:@"accessibility"];
    [tabs selectTabAtIndex:0 animated:NO];

    SYResultCell *cell = [SYResultCell new];
    cell.frame = CGRectMake(0, 96, width, 56);
    [cell configureWithIcon:[SYTheme icon:@"paintpalette"]
                      title:@"Appearance"
                     detail:@"Follows the panel"
                      badge:@"UI"
                 badgeColor:SYTheme.accentDim];
    [panel.view addSubview:cell];
    SYResultCell *second = [SYResultCell new];
    second.frame = CGRectMake(0, 152, width, 56);
    [second configureWithIcon:[SYTheme icon:@"checkmark.circle" size:16 color:SYTheme.success]
                        title:@"Contrast"
                       detail:@"Light and dark colors"
                        badge:@"AA"
                   badgeColor:SYTheme.success];
    [panel.view addSubview:second];
    [self.window makeKeyAndVisible];
    if (preview)
        return;

    dispatch_async(dispatch_get_main_queue(), ^{
        failures = [NSMutableString new];
        [self.window layoutIfNeeded];
        testPalette(UIUserInterfaceStyleDark);
        testPalette(UIUserInterfaceStyleLight);
        CHECK(CGRectGetHeight(header.bounds) == 44);
        testMenu(panel, header.appearanceButton, defaults);
        testTabs(tabs, first, last);
        testReuse(cell);
        [self testToastInView:panel.view];
    });
}

- (void)testToastInView:(UIView *)view {
    NSUInteger count = view.subviews.count;
    NSUInteger hostCount = self.window.rootViewController.view.subviews.count;
    [SYToast setPresentationView:view];
    view.hidden = YES;
    [SYToast show:@"Hidden" type:SYToastWarning];
    CHECK(view.subviews.count == count);
    view.hidden = NO;
    [SYToast show:@"First" type:SYToastInfo];
    CHECK(view.subviews.count == count + 1);
    [SYToast show:@"Replacement" type:SYToastSuccess duration:0.05];
    CHECK(self.window.rootViewController.view.subviews.count == hostCount);
    CHECK(view.subviews.count == count + 1);
    CHECK([view.subviews.lastObject.accessibilityLabel isEqual:@"Replacement"]);
    CHECK(!view.subviews.lastObject.userInteractionEnabled);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        CHECK(view.subviews.count == count);
        NSString *report = failures.length
                               ? failures
                               : [NSString stringWithFormat:@"PASS %d UIKit checks\n", checks];
        NSString *path = [NSTemporaryDirectory()
            stringByAppendingPathComponent:NSProcessInfo.processInfo.arguments.lastObject];
        [report writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    });
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, nil);
    }
}

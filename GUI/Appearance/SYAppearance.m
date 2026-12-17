#import "SYAppearance.h"
#import "SYTheme.h"

static NSString *const kAppearanceKey = @"org.shirayuki.panel.appearance";

@implementation SYAppearance

+ (void)configureButton:(UIButton *)button
               forPanel:(UIViewController *)panel
               defaults:(NSUserDefaults *)defaults {
    // A missing preference must preserve the original dark panel. System is an
    // explicit choice, even though UIUserInterfaceStyleUnspecified is zero.
    id saved = [defaults objectForKey:kAppearanceKey];
    UIUserInterfaceStyle selected = UIUserInterfaceStyleDark;
    if ([saved isEqual:@(UIUserInterfaceStyleLight)] ||
        [saved isEqual:@(UIUserInterfaceStyleUnspecified)])
        selected = [saved integerValue];
    panel.overrideUserInterfaceStyle = selected;

    button.accessibilityLabel = @"Panel appearance";
    button.showsMenuAsPrimaryAction = YES;
    [button setImage:[SYTheme icon:@"circle.lefthalf.filled" size:16]
            forState:UIControlStateNormal];

    __weak UIViewController *weakPanel = panel;
    __weak UIButton *weakButton = button;
    UIAction * (^choice)(NSString *, NSString *, UIUserInterfaceStyle) =
        ^UIAction *(NSString *name, NSString *symbol, UIUserInterfaceStyle style) {
            UIAction *action = [UIAction actionWithTitle:name
                                                   image:[UIImage systemImageNamed:symbol]
                                              identifier:nil
                                                 handler:^(UIAction *sender) {
                                                     weakPanel.overrideUserInterfaceStyle = style;
                                                     weakButton.accessibilityValue = name;
                                                     [defaults setInteger:style
                                                                   forKey:kAppearanceKey];
                                                 }];
            if (selected == style) {
                action.state = UIMenuElementStateOn;
                button.accessibilityValue = name;
            }
            return action;
        };

    button.menu = [UIMenu menuWithTitle:@"Panel appearance"
                                  image:nil
                             identifier:nil
                                options:UIMenuOptionsSingleSelection
                               children:@[
                                   choice(@"System", @"iphone", UIUserInterfaceStyleUnspecified),
                                   choice(@"Light", @"sun.max", UIUserInterfaceStyleLight),
                                   choice(@"Dark", @"moon", UIUserInterfaceStyleDark),
                               ]];
}

@end

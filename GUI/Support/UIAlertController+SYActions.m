#import "UIAlertController+SYActions.h"

@implementation UIAlertController (SYActions)

- (void)sy_addAction:(NSString *)title handler:(void (^)(void))handler {
    [self addAction:[UIAlertAction actionWithTitle:title
                                             style:UIAlertActionStyleDefault
                                           handler:^(UIAlertAction *action) {
                                               handler();
                                           }]];
}

- (void)sy_addDismissAction:(NSString *)title {
    [self addAction:[UIAlertAction actionWithTitle:title
                                             style:UIAlertActionStyleCancel
                                           handler:nil]];
}

@end

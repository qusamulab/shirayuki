#import "SYTheme.h"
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

+ (instancetype)sy_promptWithTitle:(NSString *)title
                           message:(NSString *)message
                              text:(NSString *)text
                       placeholder:(NSString *)placeholder {
    UIAlertController *alert = [self alertControllerWithTitle:title
                                                      message:message
                                               preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
        field.text = text;
        field.placeholder = placeholder;
        field.font = [SYTheme monoMedium];
        // Not DecimalPad: negative values, hex entry and exponents all need the
        // full keyboard.
        field.keyboardType = UIKeyboardTypeASCIICapable;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
        field.autocapitalizationType = UITextAutocapitalizationTypeNone;
        field.clearButtonMode = UITextFieldViewModeAlways;
    }];
    return alert;
}

- (NSString *)sy_promptText {
    return [self.textFields.firstObject.text
               stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]
               ?: @"";
}

@end

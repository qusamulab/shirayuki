#import "SYToast.h"
#import "SYDispatchUtil.h"
#import "SYTheme.h"

static const NSTimeInterval kDefaultDuration = 2.0;
static __weak UIView *presentationView;

@interface SYToastBanner : UIView
@end

@implementation SYToastBanner

- (instancetype)initWithMessage:(NSString *)message type:(SYToastType)type {
    self = [super initWithFrame:CGRectZero];
    if (!self)
        return nil;

    self.translatesAutoresizingMaskIntoConstraints = NO;
    self.userInteractionEnabled = NO;
    self.isAccessibilityElement = YES;
    self.accessibilityLabel = message;
    self.accessibilityTraits = UIAccessibilityTraitStaticText;
    self.layer.cornerRadius = [SYTheme radiusMedium];
    self.layer.shadowColor = UIColor.blackColor.CGColor;
    self.layer.shadowOffset = CGSizeMake(0, 2);
    self.layer.shadowOpacity = 0.25;
    self.layer.shadowRadius = 6;

    NSString *symbol;
    switch (type) {
        case SYToastSuccess:
            self.backgroundColor = [SYTheme success];
            symbol = @"checkmark.circle.fill";
            break;
        case SYToastError:
            self.backgroundColor = [SYTheme danger];
            symbol = @"xmark.circle.fill";
            break;
        case SYToastWarning:
            self.backgroundColor = [SYTheme warning];
            symbol = @"exclamationmark.triangle.fill";
            break;
        case SYToastInfo:
        default:
            self.backgroundColor = [SYTheme info];
            symbol = @"info.circle.fill";
            break;
    }

    UIImageView *icon = [[UIImageView alloc] initWithImage:[SYTheme icon:symbol
                                                                    size:16
                                                                   color:[SYTheme onFill]]];
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    icon.contentMode = UIViewContentModeScaleAspectFit;
    [self addSubview:icon];

    UILabel *label = [UILabel new];
    label.translatesAutoresizingMaskIntoConstraints = NO;
    label.text = message;
    label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    label.adjustsFontForContentSizeCategory = YES;
    label.numberOfLines = 3;
    label.textColor = [SYTheme onFill];
    [self addSubview:label];

    [NSLayoutConstraint activateConstraints:@[
        [icon.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:12],
        [icon.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        [icon.widthAnchor constraintEqualToConstant:20],
        [label.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:8],
        [label.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-12],
        [label.topAnchor constraintEqualToAnchor:self.topAnchor constant:10],
        [label.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-10],
    ]];
    return self;
}

@end

@implementation SYToast

+ (void)setPresentationView:(UIView *)view {
    presentationView = view;
}

+ (void)show:(NSString *)message type:(SYToastType)type {
    [self show:message type:type duration:kDefaultDuration];
}

+ (void)show:(NSString *)message type:(SYToastType)type duration:(NSTimeInterval)duration {
    SYOnMain(^{
        // A key window in another scene must never receive this panel's messages.
        UIView *view = presentationView;
        if (view.window && !view.window.hidden && !view.hidden)
            [self showInView:view message:message type:type duration:duration];
    });
}

+ (void)showInView:(UIView *)view message:(NSString *)message type:(SYToastType)type {
    [self showInView:view message:message type:type duration:kDefaultDuration];
}

+ (void)showInView:(UIView *)view
           message:(NSString *)message
              type:(SYToastType)type
          duration:(NSTimeInterval)duration {
    SYOnMain(^{
        for (UIView *child in view.subviews) {
            if ([child isKindOfClass:SYToastBanner.class])
                [child removeFromSuperview];
        }
        SYToastBanner *toast = [[SYToastBanner alloc] initWithMessage:message type:type];
        [view addSubview:toast];
        UILayoutGuide *safe = view.safeAreaLayoutGuide;
        [NSLayoutConstraint activateConstraints:@[
            [toast.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
            [toast.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
            [toast.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        ]];

        BOOL motion = !UIAccessibilityIsReduceMotionEnabled();
        toast.alpha = 0;
        if (motion)
            toast.transform = CGAffineTransformMakeTranslation(0, -16);
        [UIView animateWithDuration:0.2
            animations:^{
                toast.alpha = 1;
                toast.transform = CGAffineTransformIdentity;
            }
            completion:^(BOOL finished) {
                if (!toast.superview)
                    return;
                NSTimeInterval delay =
                    isfinite(duration) && duration >= 0 ? duration : kDefaultDuration;
                [UIView animateWithDuration:0.2
                    delay:delay
                    options:UIViewAnimationOptionCurveEaseIn
                    animations:^{
                        toast.alpha = 0;
                        if (motion)
                            toast.transform = CGAffineTransformMakeTranslation(0, -16);
                    }
                    completion:^(BOOL finished) {
                        [toast removeFromSuperview];
                    }];
            }];

        UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, message);
        UIImpactFeedbackGenerator *haptic = [[UIImpactFeedbackGenerator alloc]
            initWithStyle:type == SYToastError ? UIImpactFeedbackStyleHeavy
                                               : UIImpactFeedbackStyleLight];
        [haptic impactOccurred];
    });
}

@end

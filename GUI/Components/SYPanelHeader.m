#import "SYPanelHeader.h"
#import "SYTheme.h"

@implementation SYPanelHeader

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self)
        return nil;

    self.backgroundColor = [SYTheme bgSecondary];
    UIImageView *logo = [[UIImageView alloc] initWithImage:[SYTheme icon:@"snowflake" size:17]];
    logo.isAccessibilityElement = NO;
    UILabel *title = [UILabel new];
    title.text = @"Shirayuki";
    title.font = [SYTheme titleFont];
    title.textColor = [SYTheme textPrimary];
    title.accessibilityTraits |= UIAccessibilityTraitHeader;

    _appearanceButton = [UIButton buttonWithType:UIButtonTypeSystem];
    _closeButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [_closeButton setImage:[SYTheme icon:@"xmark" size:12 color:[SYTheme danger]]
                  forState:UIControlStateNormal];
    _closeButton.accessibilityLabel = @"Close panel";

    UIStackView *row = [[UIStackView alloc]
        initWithArrangedSubviews:@[ logo, title, _appearanceButton, _closeButton ]];
    row.translatesAutoresizingMaskIntoConstraints = NO;
    row.alignment = UIStackViewAlignmentCenter;
    [row setCustomSpacing:6 afterView:logo];
    [title setContentHuggingPriority:UILayoutPriorityDefaultLow - 1
                             forAxis:UILayoutConstraintAxisHorizontal];
    [self addSubview:row];
    [NSLayoutConstraint activateConstraints:@[
        [row.topAnchor constraintEqualToAnchor:self.topAnchor],
        [row.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [row.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:12],
        [row.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-4],
        [_appearanceButton.widthAnchor constraintEqualToConstant:44],
        [_appearanceButton.heightAnchor constraintEqualToConstant:44],
        [_closeButton.widthAnchor constraintEqualToConstant:44],
        [_closeButton.heightAnchor constraintEqualToConstant:44],
    ]];
    return self;
}

@end

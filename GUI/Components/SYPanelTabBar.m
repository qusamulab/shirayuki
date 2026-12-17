#import "SYPanelTabBar.h"
#import "SYTheme.h"

static const CGFloat kTabHeight = 44;
static const CGFloat kIndicatorHeight = 2;

@implementation SYPanelTabBar {
    NSMutableArray<UIButton *> *_buttons;
    UIView *_indicator;
    UIButton *_selected;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.showsHorizontalScrollIndicator = NO;
        _buttons = [NSMutableArray new];
        _indicator = [UIView new];
        _indicator.userInteractionEnabled = NO;
        _indicator.backgroundColor = [SYTheme accent];
        _indicator.layer.cornerRadius = kIndicatorHeight / 2;
        [self addSubview:_indicator];
    }
    return self;
}

- (CGSize)intrinsicContentSize {
    return CGSizeMake(UIViewNoIntrinsicMetric, kTabHeight);
}

- (UIButton *)addTabWithTitle:(NSString *)title symbol:(NSString *)symbol {
    UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem];
    UIImage *icon = [[SYTheme icon:symbol
                              size:12] imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
    [button setImage:icon forState:UIControlStateNormal];
    [button setTitle:[@" " stringByAppendingString:title] forState:UIControlStateNormal];
    button.titleLabel.font = [SYTheme captionFont];
    button.tintColor = [SYTheme textMuted];
    button.accessibilityLabel = title;
    button.tag = _buttons.count;
    [button sizeToFit];
    CGFloat x = _buttons.count ? CGRectGetMaxX(_buttons.lastObject.frame) + 3 : 6;
    button.frame = CGRectMake(x, 0, MAX(54, CGRectGetWidth(button.bounds) + 18), kTabHeight);
    [_buttons addObject:button];
    [self insertSubview:button belowSubview:_indicator];
    self.contentSize = CGSizeMake(CGRectGetMaxX(button.frame) + 6, kTabHeight);
    return button;
}

- (void)selectTabAtIndex:(NSUInteger)index animated:(BOOL)animated {
    if (index >= _buttons.count || _buttons[index] == _selected)
        return;
    _selected.tintColor = [SYTheme textMuted];
    _selected.accessibilityTraits &= ~UIAccessibilityTraitSelected;
    _selected = _buttons[index];
    _selected.tintColor = [SYTheme accent];
    _selected.accessibilityTraits |= UIAccessibilityTraitSelected;

    CGRect rect = _selected.frame;
    rect.origin.y = kTabHeight - kIndicatorHeight;
    rect.size.height = kIndicatorHeight;
    if (!animated || UIAccessibilityIsReduceMotionEnabled()) {
        _indicator.frame = rect;
        if (!CGRectIsEmpty(self.bounds))
            [self scrollRectToVisible:_selected.frame animated:NO];
        return;
    }
    [UIView animateWithDuration:0.25
                          delay:0
         usingSpringWithDamping:0.8
          initialSpringVelocity:0
                        options:UIViewAnimationOptionBeginFromCurrentState
                     animations:^{
                         self->_indicator.frame = rect;
                     }
                     completion:nil];
    [self scrollRectToVisible:_selected.frame animated:YES];
}

@end

#import "SYResultCell.h"
#import "SYTheme.h"

static NSString *const kCellID = @"SYCell";

@implementation SYResultCell

+ (void)registerInTableView:(UITableView *)tableView {
    [tableView registerClass:self forCellReuseIdentifier:kCellID];
}

+ (instancetype)dequeueFromTableView:(UITableView *)tableView row:(NSInteger)row {
    return [tableView dequeueReusableCellWithIdentifier:kCellID
                                           forIndexPath:[NSIndexPath indexPathForRow:row
                                                                           inSection:0]];
}

- (instancetype)initWithStyle:(UITableViewCellStyle)style
              reuseIdentifier:(NSString *)reuseIdentifier {
    self = [super initWithStyle:style reuseIdentifier:reuseIdentifier];
    if (!self)
        return nil;

    self.backgroundColor = [UIColor clearColor];
    self.selectionStyle = UITableViewCellSelectionStyleNone;
    self.isAccessibilityElement = YES;

    _iconView = [UIImageView new];
    _iconView.contentMode = UIViewContentModeScaleAspectFit;
    _titleLabel = [UILabel new];
    _titleLabel.font = [SYTheme monoMedium];
    _titleLabel.textColor = [SYTheme textPrimary];
    _detailLabel = [UILabel new];
    _detailLabel.font = [SYTheme monoSmall];
    _detailLabel.textColor = [SYTheme textSecondary];

    UIStackView *text =
        [[UIStackView alloc] initWithArrangedSubviews:@[ _titleLabel, _detailLabel ]];
    text.axis = UILayoutConstraintAxisVertical;
    text.spacing = 2;

    _badgeLabel = [UILabel new];
    _badgeLabel.font = [SYTheme captionFont];
    _badgeLabel.textColor = [SYTheme onFill];
    _badgeLabel.textAlignment = NSTextAlignmentCenter;
    _badgeLabel.layer.cornerRadius = 4;
    _badgeLabel.clipsToBounds = YES;
    [_badgeLabel setContentHuggingPriority:UILayoutPriorityDefaultHigh
                                   forAxis:UILayoutConstraintAxisHorizontal];
    [_badgeLabel setContentCompressionResistancePriority:UILayoutPriorityRequired - 1
                                                 forAxis:UILayoutConstraintAxisHorizontal];

    // Stack views collapse hidden labels, including the gap before an absent badge.
    UIStackView *card =
        [[UIStackView alloc] initWithArrangedSubviews:@[ _iconView, text, _badgeLabel ]];
    card.alignment = UIStackViewAlignmentCenter;
    card.spacing = 10;
    card.layoutMarginsRelativeArrangement = YES;
    card.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 10, 0, 10);
    card.backgroundColor = [SYTheme bgSecondary];
    card.layer.cornerRadius = [SYTheme radiusSmall];
    card.translatesAutoresizingMaskIntoConstraints = NO;
    _cardView = card;
    [self.contentView addSubview:card];

    NSLayoutConstraint *minimumBadgeWidth =
        [_badgeLabel.widthAnchor constraintGreaterThanOrEqualToConstant:32];
    minimumBadgeWidth.priority = UILayoutPriorityDefaultHigh + 1;
    [NSLayoutConstraint activateConstraints:@[
        [card.topAnchor constraintEqualToAnchor:self.contentView.topAnchor constant:2],
        [card.bottomAnchor constraintEqualToAnchor:self.contentView.bottomAnchor constant:-2],
        [card.leadingAnchor constraintEqualToAnchor:self.contentView.leadingAnchor constant:8],
        [card.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-8],
        [_iconView.widthAnchor constraintEqualToConstant:20],
        [_iconView.heightAnchor constraintEqualToConstant:20],
        minimumBadgeWidth,
        [_badgeLabel.heightAnchor constraintEqualToConstant:18],
    ]];
    return self;
}

- (void)configureWithIcon:(UIImage *)icon
                    title:(NSString *)title
                   detail:(NSString *)detail
                    badge:(NSString *)badge
               badgeColor:(UIColor *)badgeColor {
    _iconView.image = icon;
    _titleLabel.text = title;
    _detailLabel.text = detail;
    _detailLabel.hidden = !detail.length;
    _badgeLabel.hidden = !badge.length;
    _badgeLabel.text = badge.length ? [NSString stringWithFormat:@" %@ ", badge] : nil;
    _badgeLabel.backgroundColor = badgeColor ?: [SYTheme accentDim];

    NSMutableArray *parts = [NSMutableArray array];
    for (NSString *part in @[ title ?: @"", detail ?: @"", badge ?: @"" ]) {
        if (part.length)
            [parts addObject:part];
    }
    self.accessibilityLabel = [parts componentsJoinedByString:@", "];
}

- (void)prepareForReuse {
    [super prepareForReuse];
    [self configureWithIcon:nil title:nil detail:nil badge:nil badgeColor:nil];
    _cardView.backgroundColor = [SYTheme bgSecondary];
    _cardView.transform = CGAffineTransformIdentity;
}

- (void)setHighlighted:(BOOL)highlighted animated:(BOOL)animated {
    [super setHighlighted:highlighted animated:animated];
    BOOL motion = !UIAccessibilityIsReduceMotionEnabled();
    [UIView animateWithDuration:animated && motion ? 0.15 : 0
                     animations:^{
                         self.cardView.backgroundColor =
                             highlighted ? [SYTheme bgTertiary] : [SYTheme bgSecondary];
                         self.cardView.transform = highlighted && motion
                                                       ? CGAffineTransformMakeScale(0.98, 0.98)
                                                       : CGAffineTransformIdentity;
                     }];
}

@end

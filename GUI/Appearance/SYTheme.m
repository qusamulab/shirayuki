#import "SYTheme.h"

static UIColor *rgb(unsigned hex) {
    return [UIColor colorWithRed:((hex >> 16) & 255) / 255.0
                           green:((hex >> 8) & 255) / 255.0
                            blue:(hex & 255) / 255.0
                           alpha:1];
}

static UIColor *palette(unsigned dark, unsigned light) {
    return [UIColor colorWithDynamicProvider:^UIColor *(UITraitCollection *traits) {
        return rgb(traits.userInterfaceStyle == UIUserInterfaceStyleLight ? light : dark);
    }];
}

@implementation SYTheme

// Background
+ (UIColor *)bgPrimary {
    return palette(0x14171F, 0xF3F7FB);
}
+ (UIColor *)bgSecondary {
    return palette(0x1F212B, 0xFFFFFF);
}
+ (UIColor *)bgTertiary {
    return palette(0x262936, 0xE4ECF4);
}

// Accent
+ (UIColor *)accent {
    return palette(0x00D1F2, 0x00677C);
}
+ (UIColor *)accentDim {
    return palette(0x2697AA, 0x117282);
}
+ (UIColor *)accentGlow {
    return palette(0x66F2FF, 0x005464);
}
+ (UIColor *)onFill {
    return palette(0x07101A, 0xFFFFFF);
}
+ (UIColor *)border {
    return rgb(0x168496);
}

// Semantic
+ (UIColor *)success {
    return palette(0x33E680, 0x04683F);
}
+ (UIColor *)warning {
    return palette(0xFFC733, 0x824D00);
}
+ (UIColor *)danger {
    return palette(0xFF6974, 0xB3243E);
}
+ (UIColor *)info {
    return palette(0x95A3FF, 0x414DB0);
}

// Text
+ (UIColor *)textPrimary {
    return palette(0xF2F2F2, 0x172338);
}
+ (UIColor *)textSecondary {
    return palette(0xBABFCB, 0x37485D);
}
+ (UIColor *)textMuted {
    return palette(0xA0A8B8, 0x526074);
}

// --- Fonts ---
+ (UIFont *)monoSmall {
    return [UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular];
}
+ (UIFont *)monoMedium {
    return [UIFont monospacedSystemFontOfSize:13 weight:UIFontWeightRegular];
}
+ (UIFont *)monoBold {
    return [UIFont monospacedSystemFontOfSize:13 weight:UIFontWeightBold];
}
+ (UIFont *)titleFont {
    return [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
}
+ (UIFont *)captionFont {
    return [UIFont systemFontOfSize:11 weight:UIFontWeightMedium];
}

// --- Radius ---
+ (CGFloat)radiusSmall {
    return 6.0;
}
+ (CGFloat)radiusMedium {
    return 10.0;
}
+ (CGFloat)radiusLarge {
    return 16.0;
}

// --- SF Symbols ---
+ (UIImage *)icon:(NSString *)name {
    return [self icon:name size:16 color:[self accent]];
}

+ (UIImage *)icon:(NSString *)name size:(CGFloat)size {
    return [self icon:name size:size color:[self accent]];
}

+ (UIImage *)icon:(NSString *)name size:(CGFloat)size color:(UIColor *)color {
    UIImageSymbolConfiguration *config =
        [UIImageSymbolConfiguration configurationWithPointSize:size
                                                        weight:UIImageSymbolWeightMedium];
    UIImage *img = [UIImage systemImageNamed:name withConfiguration:config];
    return [img imageWithTintColor:color renderingMode:UIImageRenderingModeAlwaysOriginal];
}

@end

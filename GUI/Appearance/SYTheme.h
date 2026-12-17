#import <UIKit/UIKit.h>

// Resolve colors with the panel’s trait collection.
@interface SYTheme : NSObject

// Background
+ (UIColor *)bgPrimary;   // main panel bg
+ (UIColor *)bgSecondary; // card/cell bg
+ (UIColor *)bgTertiary;  // input fields

// Accent
+ (UIColor *)accent;
+ (UIColor *)accentDim;
+ (UIColor *)accentGlow; // bright glow for active states

+ (UIColor *)onFill; // text and icons over accent, semantic and badge fills
+ (UIColor *)border; // fixed for CALayer borders in either appearance

// Semantic
+ (UIColor *)success;
+ (UIColor *)warning;
+ (UIColor *)danger;
+ (UIColor *)info;

// Text
+ (UIColor *)textPrimary;
+ (UIColor *)textSecondary;
+ (UIColor *)textMuted;

// Fonts
+ (UIFont *)monoSmall;
+ (UIFont *)monoMedium;
+ (UIFont *)monoBold;
+ (UIFont *)titleFont;
+ (UIFont *)captionFont;

// Corner radius
+ (CGFloat)radiusSmall;
+ (CGFloat)radiusMedium;
+ (CGFloat)radiusLarge;

// SF Symbol helpers
+ (UIImage *)icon:(NSString *)name;
+ (UIImage *)icon:(NSString *)name size:(CGFloat)size;
+ (UIImage *)icon:(NSString *)name size:(CGFloat)size color:(UIColor *)color;

@end

#import "ShirayukiWindow.h"
#import "ShirayukiViewController.h"

@implementation ShirayukiWindow

+ (instancetype)shared {
    static ShirayukiWindow *instance;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        CGRect screen = [UIScreen mainScreen].bounds;
        CGFloat width = MIN(360, CGRectGetWidth(screen) - 24);
        CGFloat height = MIN(540, CGRectGetHeight(screen) - 100);
        CGRect frame = CGRectMake((CGRectGetWidth(screen) - width) / 2, 60, width, height);
        instance = [[ShirayukiWindow alloc] initWithFrame:frame];
        instance.windowLevel = UIWindowLevelAlert + 100;
        instance.backgroundColor = [UIColor clearColor];
        instance.rootViewController = [[ShirayukiViewController alloc] init];
        instance.layer.cornerRadius = 12;
        instance.clipsToBounds = YES;
        instance.hidden = YES;
        // Restores the session now rather than when the panel is first opened, so
        // that patches marked for it are applied at launch.
        [instance.rootViewController loadViewIfNeeded];
    });
    return instance;
}

// In an app that uses scenes, a window outside any scene is never drawn. Looked up each
// time, because the app may have closed the scene the panel was in.
- (void)joinActiveScene {
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if ([scene isKindOfClass:UIWindowScene.class] &&
            scene.activationState == UISceneActivationStateForegroundActive) {
            if (self.windowScene != scene)
                self.windowScene = (UIWindowScene *)scene;
            return;
        }
    }
}

- (void)show {
    [self joinActiveScene];
    self.hidden = NO;
    [self makeKeyAndVisible];
}

- (void)hide {
    self.hidden = YES;
}

- (void)toggle {
    if (self.hidden)
        [self show];
    else
        [self hide];
}

@end

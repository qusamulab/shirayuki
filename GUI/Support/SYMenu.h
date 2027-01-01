#pragma once
#import <UIKit/UIKit.h>

/// Menu items for choosing one of `titles`, with a checkmark on `selected`.
NS_INLINE NSArray<UIAction *> *SYChoiceActions(NSArray<NSString *> *titles, NSString *selected,
                                               void (^onSelect)(NSString *title)) {
    NSMutableArray<UIAction *> *actions = [NSMutableArray arrayWithCapacity:titles.count];
    for (NSString *title in titles) {
        UIAction *action = [UIAction actionWithTitle:title
                                               image:nil
                                          identifier:nil
                                             handler:^(UIAction *a) {
                                                 onSelect(title);
                                             }];
        action.state =
            [title isEqualToString:selected] ? UIMenuElementStateOn : UIMenuElementStateOff;
        [actions addObject:action];
    }
    return actions;
}

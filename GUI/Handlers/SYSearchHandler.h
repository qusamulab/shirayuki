#import "SYTabHandler.h"
#import "Values/ValueFormat.hpp"
#import <UIKit/UIKit.h>

@interface SYSearchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
/// A ValueFormat tag, or "hex", "string", "regex" or "group".
@property (nonatomic, strong) NSString *searchType;
@property (nonatomic, assign) BOOL hasResults;
@property (nonatomic, assign) BOOL isNarrowing;

- (NSString *)shortType;
- (BOOL)isNumericType;
- (NSArray<NSString *> *)availableTypes;
- (void)selectType:(NSString *)type;
/// Filter the results. GreaterThan and LessThan compare with `input`; the other
/// modes of the narrow bar compare with the last scan and ignore it.
- (void)narrow:(Shirayuki::CompareMode)mode input:(NSString *)input;
/// Search only the segments of the image at `path`, and clear the results.
- (void)limitToImage:(NSString *)path;
- (void)resetSearch;
- (NSArray<NSString *> *)searchHistory;
- (void)restoreHistory:(NSArray<NSString *> *)history;
@end

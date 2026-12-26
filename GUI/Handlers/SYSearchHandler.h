#import "SYTabHandler.h"
#import "Values/ValueFormat.hpp"
#import <UIKit/UIKit.h>

@interface SYSearchHandler : NSObject <SYTabHandler>
@property (nonatomic, weak) ShirayukiViewController *viewController;
@property (nonatomic, strong) NSString *searchType; // a ValueFormat tag, "hex", "string" or "regex"
@property (nonatomic, assign) BOOL hasResults;
@property (nonatomic, assign) BOOL isNarrowing;

- (NSString *)shortType;
- (BOOL)isNumericType;
- (NSArray<NSString *> *)availableTypes;
- (void)selectType:(NSString *)type;
/// Filter by change since the last scan. For a target value, use narrowExact:.
- (void)narrow:(Shirayuki::CompareMode)mode;
- (void)narrowExact:(NSString *)input;
- (void)batchModify:(NSString *)value;
- (void)resetSearch;
- (NSArray<NSString *> *)searchHistory;
- (NSString *)exportResultsAsJSON; // returns file path on success, nil on failure
@end

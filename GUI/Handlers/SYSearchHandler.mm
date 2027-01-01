#import "SYSearchHandler.h"
#import "Access/Hex.hpp"
#import "Access/Memory.hpp"
#import "Process/Image.hpp"
#import "SYDispatchUtil.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYMenu.h"
#import "SYResultCell.h"
#import "SYScanHelper.hpp"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "Scan/CandidateSet.hpp"
#import "Scan/GroupScan.hpp"
#import "Session/Session.hpp"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"
#import "UIAlertController+SYActions.h"
#import <memory>
#import <vector>

using namespace Shirayuki;

namespace {

// Search types that match raw bytes and so have no numeric value to compare.
struct RawSearchType {
    NSString *tag;
    NSString *label;
    NSString *placeholder;
};

const RawSearchType kRawSearchTypes[] = {
    {@"hex", @"hex", @"FF 00 ?? 01"},
    {@"string", @"str", @"Text to find"},
    {@"regex", @"rex", @"Regular expression"},
    {@"group", @"grp", @"i32=100 i32=50 0x10:f32=1.5"},
};

// The parts of memory a search can be limited to. Searches for one image are added
// from the Modules tab.
struct ScopeChoice {
    NSString *title;
    RegionFilter filter;
};

const ScopeChoice kScopeChoices[] = {
    {@"Writable memory", RegionFilter::ReadWrite}, {@"Heap", RegionFilter::HeapOnly},
    {@"Global data", RegionFilter::DataOnly},      {@"Stack", RegionFilter::StackOnly},
    {@"All code", RegionFilter::Executable},
};
NSString *const kMainBinaryTitle = @"Main binary";

NSString *formatCount(size_t count) {
    return [NSNumberFormatter localizedStringFromNumber:@(count)
                                            numberStyle:NSNumberFormatterDecimalStyle];
}

// Null for the numeric types, which ValueFormat describes.
const RawSearchType *rawSearchType(NSString *tag) {
    for (const auto &type : kRawSearchTypes) {
        if ([type.tag isEqualToString:tag])
            return &type;
    }
    return nullptr;
}

} // namespace

@interface SYSearchHandler () {
    // Every candidate of a numeric search; null otherwise. Used by one scan at a
    // time, on its queue, so the panel reads only the members below it.
    std::shared_ptr<CandidateSet> _candidates;
    std::vector<uintptr_t> _rows; // the results listed, up to kMaxScanResults
    size_t _total;                // results in all, listed or not
    BOOL _truncated;              // memory ran out before the scan was complete
    ScanScope _scope;
}
@property (nonatomic, copy) NSString *scopeTitle;
@property (nonatomic, strong) NSMutableArray<NSString *> *history;
@property (nonatomic, assign) BOOL searching;
@property (nonatomic, assign) BOOL hasSearched;
@end

@implementation SYSearchHandler

- (instancetype)init {
    self = [super init];
    if (self) {
        _history = [NSMutableArray new];
        _searchType = @"int32";
        _scopeTitle = kScopeChoices[0].title;
        _hasResults = NO;
        _isNarrowing = NO;
    }
    return self;
}

#pragma mark - SYTabHandler

- (NSString *)tabTitle {
    return @"Search";
}
- (NSString *)tabIcon {
    return @"magnifyingglass";
}
- (NSString *)placeholder {
    if (_isNarrowing)
        return @"87, >50, 10..20; empty = Changed";
    const RawSearchType *raw = rawSearchType(_searchType);
    return raw ? raw->placeholder : @"100, >50, 10..20, 99~0.5, ?";
}
- (NSString *)typeLabel {
    return [self shortType];
}
- (NSString *)actionIcon {
    return _isNarrowing ? @"line.3.horizontal.decrease" : @"play.fill";
}

- (NSString *)shortType {
    const RawSearchType *raw = rawSearchType(_searchType);
    return raw ? raw->label : SYValueTypeUtil::shortLabel([self valueType]);
}

- (BOOL)isNumericType {
    return rawSearchType(_searchType) == nullptr;
}

// Meaningful only while isNumericType.
- (ValueType)valueType {
    return SYValueTypeUtil::fromString(_searchType);
}

- (NSArray<NSString *> *)availableTypes {
    NSMutableArray<NSString *> *types = [SYValueTypeUtil::allTags() mutableCopy];
    for (const auto &raw : kRawSearchTypes)
        [types addObject:raw.tag];
    return types;
}

- (void)selectType:(NSString *)type {
    if (_searching || [_searchType isEqualToString:type] ||
        ![[self availableTypes] containsObject:type])
        return;
    _searchType = [type copy];
    [self resetSearch];
}

- (UIMenu *)typeMenu {
    __weak typeof(self) weakSelf = self;
    NSArray *types = SYChoiceActions([self availableTypes], _searchType, ^(NSString *type) {
        [weakSelf selectType:type];
    });
    NSMutableArray<NSString *> *scopes = [NSMutableArray new];
    for (const auto &choice : kScopeChoices)
        [scopes addObject:choice.title];
    [scopes addObject:kMainBinaryTitle];
    if (![scopes containsObject:_scopeTitle])
        [scopes addObject:_scopeTitle];
    UIMenu *scopeMenu =
        [UIMenu menuWithTitle:[@"Search in: " stringByAppendingString:_scopeTitle]
                     children:SYChoiceActions(scopes, _scopeTitle, ^(NSString *title) {
                         [weakSelf selectScope:title];
                     })];
    return [UIMenu menuWithTitle:@"Search type"
                        children:[@[ scopeMenu ] arrayByAddingObjectsFromArray:types]];
}

- (void)selectScope:(NSString *)title {
    if (_searching || [title isEqualToString:_scopeTitle])
        return;
    if ([title isEqualToString:kMainBinaryTitle])
        _scope.image = Image::getBase().name;
    for (const auto &choice : kScopeChoices) {
        if ([title isEqualToString:choice.title])
            _scope = {choice.filter, ""};
    }
    _scopeTitle = [title copy];
    [self resetSearch];
}

- (void)limitToImage:(NSString *)path {
    if (_searching)
        return;
    _scope.image = path.UTF8String;
    _scopeTitle = path.lastPathComponent;
    [self resetSearch];
}

- (BOOL)isBusy {
    return _searching;
}

- (NSString *)statusText {
    if (_searching)
        return _isNarrowing ? @"Filtering results…" : @"Searching memory…";
    NSMutableString *text = [NSMutableString stringWithFormat:@"%@ results", formatCount(_total)];
    if (_truncated)
        [text appendString:@" · out of memory, scan incomplete"];
    else if (![self isNumericType] && _total >= kMaxScanResults)
        [text appendString:@" · limit reached"];
    else if (_total > _rows.size())
        [text appendFormat:@" · first %@ shown", formatCount(_rows.size())];
    else if (_isNarrowing)
        [text appendString:@" · tap to edit"];
    if (![_scopeTitle isEqualToString:kScopeChoices[0].title])
        [text appendFormat:@" · %@", _scopeTitle];
    return text;
}

- (NSString *)emptyStateMessage {
    if (_hasSearched)
        return @"No matches\nTry another value or search type.";
    return [self isNumericType] ? @"Find a value in memory\nEnter a value, or ? to start unknown."
                                : @"Find bytes or text\nEnter a query, then tap Search.";
}

- (BOOL)beginSearch {
    if (_searching)
        return NO;
    _searching = YES;
    [self.viewController reloadTable];
    return YES;
}

// Show the outcome of a scan. `candidates` is null for the types that are not numeric.
- (void)finishSearch:(std::shared_ptr<CandidateSet>)candidates rows:(std::vector<uintptr_t>)rows {
    _searching = NO;
    _hasSearched = YES;
    _total = candidates ? candidates->size() : rows.size();
    _truncated = candidates && candidates->isTruncated();
    _candidates = std::move(candidates);
    _rows = std::move(rows);
    _hasResults = _total > 0;
    _isNarrowing = _hasResults && [self isNumericType];
    [self.viewController reloadTable];
    [SYToast show:[self statusText] type:_hasResults ? SYToastSuccess : SYToastWarning];
}

- (void)performAction:(NSString *)input {
    if (_searching)
        return;
    if (_isNarrowing && !input.length) {
        [self narrow:CompareMode::Changed input:nil];
        return;
    }
    if (![self isNumericType]) {
        [self performRawSearch:input];
        return;
    }
    // "?" or empty input starts an unknown-initial-value scan: it keeps every value,
    // and the user narrows by how they change.
    ValueQuery query;
    if (!input.length) {
        query = ValueQuery::anyValue();
    } else if (!ValueQuery::parse(input.UTF8String, [self valueType], query)) {
        [self reportInvalidValue];
        return;
    }
    if (_isNarrowing) {
        [self narrowWithQuery:query];
        return;
    }
    [self rememberQuery:input];
    [self scanForQuery:query];
}

- (void)reportInvalidValue {
    [SYToast show:[NSString stringWithFormat:@"Invalid %@ value", _searchType] type:SYToastError];
}

- (void)rememberQuery:(NSString *)input {
    if (!input.length || [input isEqualToString:@"?"] || [_history containsObject:input])
        return;
    [_history insertObject:input atIndex:0];
    if (_history.count > kMaxSearchHistory)
        [_history removeLastObject];
}

- (void)scanForQuery:(ValueQuery)query {
    if (![self beginSearch])
        return;
    _candidates = nullptr; // free it before the new one fills up
    const ValueType type = [self valueType];
    const ScanScope scope = _scope;
    __block std::shared_ptr<CandidateSet> candidates;
    __block std::vector<uintptr_t> rows;
    SYAsync(
        ^{
            // Listed before the set allocates, so that it does not scan itself.
            const auto regions = scope.regions();
            candidates = std::make_shared<CandidateSet>(type);
            for (const auto &region : regions)
                candidates->scan(region.start, region.size, query);
            rows = candidates->addresses(kMaxScanResults);
        },
        ^{
            [self finishSearch:std::move(candidates) rows:std::move(rows)];
        });
}

- (void)performRawSearch:(NSString *)input {
    if (!input.length) {
        [SYToast show:@"Enter a valid search query" type:SYToastError];
        return;
    }
    const BOOL isGroup = [_searchType isEqualToString:@"group"];
    GroupPattern group;
    std::string error;
    if (isGroup && !GroupPattern::parse(input.UTF8String, group, &error)) {
        [SYToast show:@(error.c_str()) type:SYToastError];
        return;
    }
    if (![self beginSearch])
        return;
    [self rememberQuery:input];

    const std::string type = _searchType.UTF8String, text = input.UTF8String;
    const ScanScope scope = _scope;
    __block std::vector<uintptr_t> rows;
    SYAsync(
        ^{
            rows = isGroup ? GroupScanner::scan(group, scope.regions(), kMaxScanResults)
                           : SYScanScope(scope, type, text, kMaxScanResults);
        },
        ^{
            [self finishSearch:nullptr rows:std::move(rows)];
        });
}

- (void)narrow:(CompareMode)mode input:(NSString *)input {
    ValueQuery query = ValueQuery::sinceLastScan(mode);
    if ((mode == CompareMode::GreaterThan || mode == CompareMode::LessThan) &&
        !ValueFormat::parse(input.UTF8String ?: "", [self valueType], query.target.data())) {
        [SYToast show:@"Enter the value to compare with first" type:SYToastWarning];
        return;
    }
    [self narrowWithQuery:query];
}

- (void)narrowWithQuery:(ValueQuery)query {
    if (!_candidates || !_isNarrowing || ![self beginSearch])
        return;
    const auto candidates = _candidates;
    __block std::vector<uintptr_t> rows;
    SYAsync(
        ^{
            candidates->narrow(query);
            rows = candidates->addresses(kMaxScanResults);
        },
        ^{
            [self finishSearch:candidates rows:std::move(rows)];
        });
}

// The value at `address` now, or nil if it cannot be read. A numeric value is
// re-parseable unless `annotated`, which adds the hex form for display; raw
// searches show a fixed number of bytes.
- (NSString *)valueAtAddress:(uintptr_t)address annotated:(BOOL)annotated {
    const BOOL numeric = [self isNumericType];
    uint8_t buf[kMaxValueSize] = {};
    const size_t width = numeric ? valueTypeSize([self valueType]) : sizeof(buf);
    if (Memory::read(address, buf, width) != Status::Success)
        return nil;
    if (!numeric)
        return @(Hex::fromBytes(buf, width).c_str());
    return annotated ? SYValueTypeUtil::displayValue(buf, _searchType)
                     : SYValueTypeUtil::formatValue(buf, _searchType);
}

- (void)addActionsToSheet:(UIAlertController *)sheet {
    if (!_hasResults)
        return;
    [sheet sy_addAction:@"Export to JSON"
                handler:^{
                    NSString *path = [self exportResultsAsJSON];
                    if (path)
                        [SYToast
                            show:[NSString stringWithFormat:@"Saved: %@", path.lastPathComponent]
                            type:SYToastSuccess];
                    else
                        [SYToast show:@"Export failed" type:SYToastError];
                }];
    if ([self isNumericType]) {
        [sheet sy_addAction:@"Batch Modify"
                    handler:^{
                        [self promptForBatchModify];
                    }];
    }
    [sheet sy_addAction:@"New Search"
                handler:^{
                    [self resetSearch];
                }];
}

- (void)promptForBatchModify {
    // Results used to stop at this number. Writing to millions of addresses that
    // merely hold the same value would bring the app down.
    if (_total > kMaxScanResults) {
        [SYToast show:[NSString stringWithFormat:@"Narrow to %@ results or fewer first",
                                                 formatCount(kMaxScanResults)]
                 type:SYToastWarning];
        return;
    }
    UIAlertController *alert = [UIAlertController
        sy_promptWithTitle:@"Batch Modify"
                   message:[NSString stringWithFormat:@"Set all %@ results to", formatCount(_total)]
                      text:nil
               placeholder:@"value"];
    __weak UIAlertController *prompt = alert;
    [alert sy_addAction:@"Apply"
                handler:^{
                    [self batchModify:[prompt sy_promptText]];
                }];
    [alert sy_addDismissAction:@"Cancel"];
    [self.viewController presentViewController:alert animated:YES completion:nil];
}

- (void)batchModify:(NSString *)value {
    if (_searching || ![self isNumericType])
        return;
    uint8_t buf[kMaxValueSize] = {};
    const size_t n = SYValueTypeUtil::parseValue(value, _searchType, buf);
    if (!n) {
        [self reportInvalidValue];
        return;
    }

    size_t count = 0;
    for (uintptr_t address : _rows) {
        if (Memory::write(address, buf, n) == Status::Success)
            count++;
    }
    const size_t total = _rows.size();
    if (count == total) {
        [SYToast show:[NSString stringWithFormat:@"Modified %zu addresses", count]
                 type:SYToastSuccess];
    } else {
        [SYToast show:[NSString stringWithFormat:@"Modified %zu of %zu (%zu failed)", count, total,
                                                 total - count]
                 type:SYToastWarning];
    }
    [self.viewController reloadTable];
}

- (void)resetSearch {
    if (_searching)
        return;
    _hasSearched = NO;
    _candidates = nullptr;
    _rows.clear();
    _total = 0;
    _truncated = NO;
    _hasResults = NO;
    _isNarrowing = NO;
    [self.viewController reloadTable];
}

- (NSArray<NSString *> *)searchHistory {
    return [_history copy];
}

- (void)restoreHistory:(NSArray<NSString *> *)history {
    [_history setArray:history];
}

// Write the listed results to a file. Returns its path, or nil on failure.
- (NSString *)exportResultsAsJSON {
    if (_rows.empty())
        return nil;

    NSMutableArray *items = [NSMutableArray arrayWithCapacity:_rows.size()];
    for (uintptr_t address : _rows) {
        NSString *value = [self valueAtAddress:address annotated:NO];
        if (value)
            [items addObject:@{
                @"address" : SYFormatAddress(address),
                @"value" : value,
                @"type" : _searchType
            }];
    }

    NSError *err = nil;
    NSData *data = [NSJSONSerialization dataWithJSONObject:items
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:&err];
    if (!data || err)
        return nil;

    NSString *filename = [NSString
        stringWithFormat:@"results_%lld.json", (long long)NSDate.date.timeIntervalSince1970];
    NSString *path =
        [@(SessionManager::defaultDirectory().c_str()) stringByAppendingPathComponent:filename];
    return [data writeToFile:path atomically:YES] ? path : nil;
}

#pragma mark - Table

- (NSInteger)numberOfRows {
    return _rows.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];

    // Say so when the address can no longer be read, rather than showing a zero.
    const uintptr_t address = _rows[row];
    [cell configureWithIcon:[SYTheme icon:@"memorychip" size:14]
                      title:SYFormatAddress(address)
                     detail:[self valueAtAddress:address annotated:YES] ?: @"<unreadable>"
                      badge:[self shortType]
                 badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    const uintptr_t address = _rows[row];
    if ([self isNumericType])
        [self.viewController showModifyAlertForAddress:address type:_searchType];
    else
        [self.viewController showActionsForRow:row];
}

- (void)addActionsForRow:(NSInteger)row toSheet:(UIAlertController *)sheet {
    [self.viewController addActionsForAddress:_rows[row]
                                         type:[self isNumericType] ? _searchType : @"int32"
                                      toSheet:sheet];
}

@end

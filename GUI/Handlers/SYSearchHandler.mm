#import "SYSearchHandler.h"
#import "Access/Hex.hpp"
#import "Access/Memory.hpp"
#import "SYDispatchUtil.h"
#import "SYFeedback.h"
#import "SYInput.h"
#import "SYResultCell.h"
#import "SYScanHelper.hpp"
#import "SYTheme.h"
#import "SYToast.h"
#import "SYValueTypeUtil.h"
#import "Scan/Scanner.hpp"
#import "Session/Session.hpp"
#import "ShirayukiConfig.hpp"
#import "ShirayukiViewController.h"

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
};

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
    std::vector<Scanner::Candidate> _candidates;
}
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
        return @"New value; empty = Changed";
    const RawSearchType *raw = rawSearchType(_searchType);
    return raw ? raw->placeholder : @"Value or ? for unknown";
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

- (BOOL)isBusy {
    return _searching;
}

- (NSString *)statusText {
    if (_searching)
        return _isNarrowing ? @"Filtering results…" : @"Searching memory…";
    if (_candidates.size() >= kMaxScanResults)
        return [NSString
            stringWithFormat:@"%lu results · limit reached", (unsigned long)_candidates.size()];
    return [NSString stringWithFormat:@"%lu results%@", (unsigned long)_candidates.size(),
                                      _isNarrowing ? @" · tap to edit" : @""];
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

- (void)finishSearch {
    _searching = NO;
    _hasSearched = YES;
    _hasResults = !_candidates.empty();
    _isNarrowing = _hasResults && [self isNumericType];
    [self.viewController reloadTable];
}

- (void)performAction:(NSString *)input {
    if (_searching)
        return;
    if (_isNarrowing) {
        if (!input.length) {
            [self narrow:CompareMode::Changed];
        } else {
            [self narrowExact:input];
        }
        return;
    }
    // "?" or empty input on a numeric type starts an unknown-initial-value scan —
    // it seeds candidates over all readable regions without a comparison target,
    // so the user can subsequently narrow via changed/inc/dec.
    if ([self isNumericType] && ([input isEqualToString:@"?"] || !input.length)) {
        [self performUnknownScan];
        return;
    }
    [self performSearch:input];
}

// Parse a value of the current numeric type, telling the user when it is
// malformed. Callers must stop on 0: carrying on with the zeroed buffer is how a
// typo filters for, or writes, a real zero.
- (size_t)parseValue:(NSString *)input into:(uint8_t[kMaxValueSize])buf {
    const size_t size = SYValueTypeUtil::parseValue(input, _searchType, buf);
    if (!size)
        [SYToast show:[NSString stringWithFormat:@"Invalid %@ value", _searchType]
                 type:SYToastError];
    return size;
}

- (void)performUnknownScan {
    if (![self beginSearch])
        return;

    const ValueType vtype = [self valueType];
    __block std::vector<Scanner::Candidate> candidates;
    SYAsync(
        ^{
            auto regions = Memory::listRegionsFiltered(RegionFilter::ReadWrite);
            for (const auto &region : regions) {
                if (candidates.size() >= kMaxScanResults)
                    break;
                if (region.size > kMaxRegionSize)
                    continue;
                auto seeded = Scanner::seedUnknownCandidates(region.start, region.size, vtype,
                                                             kMaxScanResults - candidates.size());
                for (auto &candidate : seeded)
                    candidates.push_back(std::move(candidate));
            }
        },
        ^{
            self->_candidates = std::move(candidates);
            [self finishSearch];
            [SYToast show:[self statusText] type:SYToastInfo];
        });
}

- (void)performSearch:(NSString *)input {
    if ([self isNumericType]) {
        uint8_t bytes[kMaxValueSize] = {};
        if (![self parseValue:input into:bytes])
            return;
    } else if (!input.length) {
        [SYToast show:@"Enter a valid search query" type:SYToastError];
        return;
    }
    if (![self beginSearch])
        return;

    if (input.length && ![_history containsObject:input]) {
        [_history insertObject:input atIndex:0];
        if (_history.count > kMaxSearchHistory)
            [_history removeLastObject];
    }

    NSString *searchType = _searchType;

    __block std::vector<Scanner::Candidate> candidates;
    SYAsync(
        ^{
            ScanResults scan;
            scan.data = SYScanAll([searchType UTF8String], [input UTF8String], kMaxScanResults,
                                  kMaxRegionSize, &scan.count, &scan.valSize);
            candidates.reserve(scan.count);
            for (size_t i = 0; i < scan.count; ++i) {
                Scanner::Candidate candidate{scan.data[i], {}};
                if (scan.valSize > 0) {
                    candidate.snapshotValue.resize(scan.valSize);
                    if (Memory::read(candidate.address, candidate.snapshotValue.data(),
                                     scan.valSize) != Status::Success)
                        continue;
                }
                candidates.push_back(std::move(candidate));
            }
        },
        ^{
            self->_candidates = std::move(candidates);
            [self finishSearch];
            [SYToast show:[self statusText] type:self.hasResults ? SYToastSuccess : SYToastWarning];
        });
}

- (void)narrow:(CompareMode)mode {
    [self narrowWithMode:mode target:nil toastPrefix:@"Narrowed to"];
}

- (void)narrowExact:(NSString *)input {
    uint8_t target[kMaxValueSize] = {};
    if (const size_t size = [self parseValue:input into:target])
        [self narrowWithMode:CompareMode::Exact
                      target:[NSData dataWithBytes:target length:size]
                 toastPrefix:@"Exact:"];
}

// `target` is nil for the modes that compare against the previous scan.
- (void)narrowWithMode:(CompareMode)mode
                target:(NSData *)target
           toastPrefix:(NSString *)toastPrefix {
    if (![self isNumericType] || !_isNarrowing || ![self beginSearch])
        return;
    auto snapshot = _candidates;
    const ValueType type = [self valueType];
    __block std::vector<Scanner::Candidate> kept;
    SYAsync(
        ^{
            kept = Scanner::narrowResults(snapshot, type, mode, target.bytes);
        },
        ^{
            self->_candidates = std::move(kept);
            [self finishSearch];
            [SYToast show:[NSString stringWithFormat:@"%@ %lu", toastPrefix,
                                                     (unsigned long)self->_candidates.size()]
                     type:SYToastInfo];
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

- (void)batchModify:(NSString *)value {
    if (_searching || ![self isNumericType])
        return;
    uint8_t buf[kMaxValueSize] = {};
    const size_t n = [self parseValue:value into:buf];
    if (!n)
        return;

    size_t count = 0;
    for (const auto &candidate : _candidates) {
        if (Memory::write(candidate.address, buf, n) == Status::Success)
            count++;
    }
    const size_t total = _candidates.size();
    if (count == total) {
        [SYToast show:[NSString stringWithFormat:@"Modified %zu addresses", count]
                 type:SYToastSuccess];
    } else {
        [SYToast show:[NSString stringWithFormat:@"Modified %zu of %zu (%zu failed)", count, total,
                                                 total - count]
                 type:SYToastWarning];
    }
}

- (void)resetSearch {
    if (_searching)
        return;
    _hasSearched = NO;
    _candidates.clear();
    _hasResults = NO;
    _isNarrowing = NO;
    [self.viewController reloadTable];
}

- (NSArray<NSString *> *)searchHistory {
    return [_history copy];
}

- (NSString *)exportResultsAsJSON {
    if (_candidates.empty())
        return nil;

    NSMutableArray *items = [NSMutableArray arrayWithCapacity:_candidates.size()];
    for (const auto &candidate : _candidates) {
        NSString *value = [self valueAtAddress:candidate.address annotated:NO];
        if (value)
            [items addObject:@{
                @"address" : SYFormatAddress(candidate.address),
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
    return _candidates.size();
}

- (UITableViewCell *)cellForRow:(NSInteger)row inTableView:(UITableView *)tableView {
    SYResultCell *cell = [SYResultCell dequeueFromTableView:tableView row:row];

    // Say so when the address can no longer be read, rather than showing a zero.
    const uintptr_t address = _candidates[row].address;
    [cell configureWithIcon:[SYTheme icon:@"memorychip" size:14]
                      title:SYFormatAddress(address)
                     detail:[self valueAtAddress:address annotated:YES] ?: @"<unreadable>"
                      badge:[self shortType]
                 badgeColor:[SYTheme accentDim]];
    return cell;
}

- (void)didSelectRow:(NSInteger)row {
    if (![self isNumericType]) {
        [self didLongPressRow:row];
        return;
    }
    uintptr_t addr = _candidates[row].address;
    [self.viewController showModifyAlertForAddress:addr type:_searchType];
}

- (void)didLongPressRow:(NSInteger)row {
    NSString *address = SYFormatAddress(_candidates[row].address);
    SYCopy(address, [NSString stringWithFormat:@"Copied %@", address]);
}

@end

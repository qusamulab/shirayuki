// Value queries, the candidate set behind numeric searches, and scan scopes.
#include "Process/Image.hpp"
#include "Process/PointerChain.hpp"
#include "Scan/CandidateSet.hpp"
#include "Scan/GroupScan.hpp"
#include "Scan/ScanScope.hpp"
#include "Values/ValueQuery.hpp"
#include "syharness.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sys/mman.h>
#include <unistd.h>

using namespace Shirayuki;

namespace {

int32_t g_global = 7;

template <typename T> uintptr_t addressOf(const T &object) {
    return reinterpret_cast<uintptr_t>(&object);
}

ValueQuery query(const std::string &text, ValueType type = ValueType::Int32) {
    ValueQuery out;
    SY_CHECK(ValueQuery::parse(text, type, out));
    return out;
}

template <typename T> bool accepts(const std::string &text, T value) {
    uint8_t bytes[kMaxValueSize] = {};
    std::memcpy(bytes, &value, sizeof(value));
    return query(text, valueTypeOf<T>()).matches(valueTypeOf<T>(), bytes, nullptr);
}

// Anonymous pages, so a test can unmap part of what it scanned.
struct Pages {
    size_t size;
    uint8_t *data;
    explicit Pages(size_t bytes)
        : size(bytes), data(static_cast<uint8_t *>(mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                                                        MAP_ANON | MAP_PRIVATE, -1, 0))) {
    }
    ~Pages() {
        munmap(data, size);
    }
    uintptr_t address() const {
        return reinterpret_cast<uintptr_t>(data);
    }
    int32_t *ints() const {
        return reinterpret_cast<int32_t *>(data);
    }
};

} // namespace

static void testQueryParsing() {
    SY_CHECK(accepts<int32_t>("100", 100));
    SY_CHECK(!accepts<int32_t>("100", 101));
    SY_CHECK(accepts<int32_t>(" > 100 ", 256)); // bytewise, 256 looks smaller
    SY_CHECK(!accepts<int32_t>(">100", 100));
    SY_CHECK(accepts<int32_t>("<-5", -6));
    SY_CHECK(accepts<int32_t>("-10..-5", -10));
    SY_CHECK(accepts<int32_t>("-10..-5", -5));
    SY_CHECK(!accepts<int32_t>("-10..-5", -4));
    SY_CHECK(accepts<int32_t>("100~5", 95));
    SY_CHECK(accepts<int32_t>("100\xC2\xB1"
                              "5",
                              105));
    SY_CHECK(!accepts<int32_t>("100~5", 106));
    SY_CHECK(accepts<float>("1.5..2.5", 2.0f));
    SY_CHECK(accepts<float>("99~0.5", 98.6f));
    SY_CHECK(!accepts<float>("0..100", NAN));
    SY_CHECK(accepts<int32_t>("?", 12345));

    // A tolerance reaching past the type's limits is clamped, not wrapped.
    SY_CHECK(accepts<uint8_t>("250~10", static_cast<uint8_t>(255)));
    SY_CHECK(accepts<uint8_t>("5~10", static_cast<uint8_t>(0)));
    SY_CHECK(!accepts<uint8_t>("250~10", static_cast<uint8_t>(4)));
    SY_CHECK(accepts<int64_t>("-9223372036854775807~5", std::numeric_limits<int64_t>::min()));

    ValueQuery untouched = query("42");
    for (const char *bad : {"", " ", "abc", ">", "<x", "5..", "..5", "10..5", "5~", "5~-1", "~5",
                            ">=5", "5..6..7", "12abc", "??"}) {
        SY_CHECK(!ValueQuery::parse(bad, ValueType::Int32, untouched));
    }
    const int32_t answer = 42;
    SY_CHECK(
        untouched.matches(ValueType::Int32, reinterpret_cast<const uint8_t *>(&answer), nullptr));
}

// The point of the class: a common value no longer hides the address behind a limit.
static void testScanKeepsEverything() {
    Pages pages(4 * kMBytes);
    const size_t count = pages.size / sizeof(int32_t);
    std::fill_n(pages.ints(), count, 100);

    CandidateSet set(ValueType::Int32);
    set.scan(pages.address(), pages.size, query("100"));
    SY_CHECK_EQ(set.size(), count);
    SY_CHECK(!set.isTruncated());
    // Far less than the ~50 bytes each that a list of Scanner::Candidate needs.
    SY_CHECK(set.memoryUsage() < count * 5);

    pages.ints()[count - 1] = 87;
    pages.ints()[5] = 1;
    set.narrow(query("87"));
    SY_CHECK_EQ(set.size(), 1u);
    const auto found = set.addresses(10);
    SY_CHECK(found.size() == 1 && found[0] == addressOf(pages.ints()[count - 1]));
    SY_CHECK(set.memoryUsage() < 1024);
}

static void testUnknownValue() {
    Pages pages(2 * kMBytes);
    int32_t *ints = pages.ints();
    const size_t count = pages.size / sizeof(int32_t);
    for (size_t i = 0; i < count; i++)
        ints[i] = static_cast<int32_t>(i);

    CandidateSet set(ValueType::Int32);
    set.scan(pages.address(), pages.size, ValueQuery::anyValue());
    SY_CHECK_EQ(set.size(), count);
    SY_CHECK_EQ(set.addresses(3).size(), 3u);

    const size_t picks[] = {0, 63, 64, 262143, 262144, count - 1};
    for (size_t i : picks)
        ints[i] += 1000;
    set.narrow(ValueQuery::sinceLastScan(CompareMode::Increased));
    SY_CHECK_EQ(set.size(), 6u);
    const auto found = set.addresses(100);
    for (size_t i = 0; i < 6 && i < found.size(); i++)
        SY_CHECK_EQ(found[i], addressOf(ints[picks[i]]));

    // The snapshot moved forward, so the same values now count as unchanged.
    ints[63] = 0;
    set.narrow(ValueQuery::sinceLastScan(CompareMode::Unchanged));
    SY_CHECK_EQ(set.size(), 5u);
    ints[64]--;
    set.narrow(ValueQuery::sinceLastScan(CompareMode::Decreased));
    SY_CHECK_EQ(set.size(), 1u);
    set.narrow(query("-1"));
    SY_CHECK_EQ(set.size(), 0u);
    SY_CHECK(set.addresses(10).empty());
}

// A block whose matches stay dense after narrowing, for every width.
static void testDenseNarrowing() {
    Pages pages(kMBytes);
    for (ValueType type :
         {ValueType::UInt8, ValueType::Int16, ValueType::Float32, ValueType::Int64}) {
        std::memset(pages.data, 0, pages.size);
        const size_t width = valueTypeSize(type), count = pages.size / width;
        CandidateSet set(type);
        set.scan(pages.address(), pages.size, ValueQuery::anyValue());
        SY_CHECK_EQ(set.size(), count);
        for (size_t i = 0; i < count; i += 2)
            pages.data[i * width] = 1;
        set.narrow(ValueQuery::sinceLastScan(CompareMode::Changed));
        SY_CHECK_EQ(set.size(), count / 2);
        set.narrow(ValueQuery::sinceLastScan(CompareMode::Unchanged));
        SY_CHECK_EQ(set.size(), count / 2);
        const auto found = set.addresses(2);
        SY_CHECK(found.size() == 2 && found[1] == pages.address() + 2 * width);
    }
}

static void testMemoryBudget() {
    Pages pages(4 * kMBytes);
    CandidateSet set(ValueType::Int32, 2 * kMBytes);
    set.scan(pages.address(), pages.size, ValueQuery::anyValue());
    SY_CHECK(set.isTruncated());
    SY_CHECK(set.size() > 0 && set.size() < pages.size / sizeof(int32_t));
    SY_CHECK(set.memoryUsage() < 4 * kMBytes);

    // Filling the budget exactly is not a truncation.
    CandidateSet whole(ValueType::Int32, 1);
    whole.scan(pages.address(), kMBytes, ValueQuery::anyValue());
    SY_CHECK(!whole.isTruncated());
}

// Losing one page must not lose the candidates on the pages around it.
static void testUnmappedPage() {
    Pages pages(kMBytes);
    const size_t pageSize = static_cast<size_t>(getpagesize());
    CandidateSet set(ValueType::Int32);
    set.scan(pages.address(), pages.size, ValueQuery::anyValue());
    SY_CHECK(munmap(pages.data + pageSize, pageSize) == 0);
    set.narrow(ValueQuery::sinceLastScan(CompareMode::Unchanged));
    SY_CHECK_EQ(set.size(), (pages.size - pageSize) / sizeof(int32_t));
}

static void testScopes() {
    const ImageInfo self = Image::getBase();
    auto covers = [](const std::vector<RegionInfo> &regions, uintptr_t address) {
        return std::any_of(regions.begin(), regions.end(), [&](const RegionInfo &region) {
            return address >= region.start && address - region.start < region.size;
        });
    };
    const uintptr_t code = reinterpret_cast<uintptr_t>(&testScopes);

    ScanScope scope;
    SY_CHECK(covers(scope.regions(), addressOf(g_global)));
    SY_CHECK(!covers(scope.regions(), code)); // why code patterns were never found
    scope.filter = RegionFilter::Executable;
    SY_CHECK(covers(scope.regions(), code));

    scope.image = self.name;
    const auto segments = scope.regions();
    SY_CHECK(covers(segments, code));
    SY_CHECK(covers(segments, addressOf(g_global)));
    int onStack = 0;
    SY_CHECK(!covers(segments, addressOf(onStack)));
    for (const auto &segment : segments)
        SY_CHECK(segment.label != "__PAGEZERO" && segment.label != "__LINKEDIT");
    scope.image = "no such image";
    SY_CHECK(scope.regions().empty());
}

static void testImageLookup() {
    const ImageInfo self = Image::getBase();
    SY_CHECK_EQ(Image::containing(addressOf(g_global)).base, self.base);
    int onStack = 0;
    SY_CHECK(!Image::containing(addressOf(onStack)).isValid());

    // An update moves the app to a new container, so a saved path is out of date.
    const std::string file = self.name.substr(self.name.rfind('/') + 1);
    SY_CHECK_EQ(Image::find("/old/container/" + file).base, self.base);
    SY_CHECK(!Image::find("").isValid());

    const auto bundled = Image::listBundled();
    SY_CHECK(!bundled.empty() && bundled.front().base == self.base);
    for (const auto &image : bundled)
        SY_CHECK(image.name.find("/usr/lib/") == std::string::npos);

    const PointerChain chain = PointerChain::forAddress(addressOf(g_global));
    SY_CHECK(!chain.empty() && chain.offsets.empty());
    SY_CHECK_EQ(chain.resolve(), addressOf(g_global));
    SY_CHECK(PointerChain::forAddress(addressOf(onStack)).empty());
    SY_CHECK_EQ(PointerChain{}.resolve(), 0u);
}

static void testGroupParsing() {
    GroupPattern pattern;
    SY_CHECK(GroupPattern::parse("i8=1 i32=100  f64=1.5", pattern));
    SY_CHECK_EQ(pattern.fields.size(), 3u);
    if (pattern.fields.size() == 3) {
        SY_CHECK_EQ(pattern.fields[0].offset, 0);
        SY_CHECK_EQ(pattern.fields[1].offset, 4);
        SY_CHECK_EQ(pattern.fields[2].offset, 8);
    }
    SY_CHECK(GroupPattern::parse("int32=100 0x20:f32=2.5 i32=1 -8:u8=3", pattern));
    if (pattern.fields.size() == 4) {
        SY_CHECK_EQ(pattern.fields[1].offset, 0x20);
        SY_CHECK_EQ(pattern.fields[2].offset, 0x24);
        SY_CHECK_EQ(pattern.fields[3].offset, -8);
    }
    for (const char *bad : {"", "100", "i32", "i32=", "i99=1", "i32=abc", "i8=300", "x:i32=1",
                            "99999999:i32=1", "i32=1 :i32=2"}) {
        std::string error;
        SY_CHECK(!GroupPattern::parse(bad, pattern, &error));
        SY_CHECK(!error.empty());
    }
    SY_CHECK_EQ(pattern.fields.size(), 4u); // failures leave it alone

    Pages pages(2 * kMBytes);
    // Across the boundary between two scanned chunks.
    auto *base = reinterpret_cast<int32_t *>(pages.data + kScanChunkSize - 4);
    base[0] = 0;
    base[1] = 777;
    SY_CHECK(GroupPattern::parse("i32=0 i32=777", pattern));
    RegionInfo region;
    region.start = pages.address();
    region.size = pages.size;
    const auto hits = GroupScanner::scan(pattern, {region}, 10);
    SY_CHECK(hits.size() == 1 && hits[0] == addressOf(base[0]));
}

static void run() {
    testQueryParsing();
    testScanKeepsEverything();
    testUnknownValue();
    testDenseNarrowing();
    testMemoryBudget();
    testUnmappedPage();
    testScopes();
    testImageLookup();
    testGroupParsing();
}

SY_MAIN("test_candidates")

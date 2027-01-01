// The smaller core features: disassembly, fuzzy and group scans, pointer chains,
// snapshots and the read cache. Written against the behaviour that existed
// before their shared helpers were extracted.
#include "Access/Memory.hpp"
#include "Access/ReadCache.hpp"
#include "Access/Snapshot.hpp"
#include "Process/Disasm.hpp"
#include "Process/Image.hpp"
#include "Scan/GroupScan.hpp"
#include "Scan/PointerScan.hpp"
#include "Scan/Scanner.hpp"
#include "syharness.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

using namespace Shirayuki;

namespace {

template <typename T> uintptr_t addressOf(const T &object) {
    return reinterpret_cast<uintptr_t>(&object);
}

bool contains(const std::vector<uintptr_t> &addresses, uintptr_t wanted) {
    return std::find(addresses.begin(), addresses.end(), wanted) != addresses.end();
}

// Lives in the test binary's own __DATA, so a chain can start from it.
int32_t g_chainTarget[4] = {1, 2, 3, 4};
int32_t *g_chainRoot = &g_chainTarget[0];

} // namespace

static void testDisassembly() {
    const uint32_t code[] = {
        0xD503201F, // nop
        0xD65F03C0, // ret
        0xD65F0020, // ret x1
        0x14000002, // b +8
        0x17FFFFFF, // b -4
        0x94000004, // bl +16
        0x97FFFFFE, // bl -8
        0x54000041, // b.ne +8
        0x54FFFFE0, // b.eq -4
        0xD2800540, // mov x0, #42
        0x52A00021, // mov w1, #65536
        0xA9017BFD, // stp x29, x30, [sp, #16]
        0xA97F4FF4, // ldp x20, x19, [sp, #-16]
        0x29000440, // stp w0, w1, [x2]
        0xDEADBEEF, // unknown
    };
    const size_t count = sizeof(code) / sizeof(code[0]);
    const uintptr_t base = addressOf(code);
    auto insns = Disasm::disassemble(base, count);
    SY_CHECK_EQ(insns.size(), count);
    if (insns.size() != count)
        return;

    auto text = [&](size_t i) {
        return insns[i].operands.empty() ? insns[i].mnemonic
                                         : insns[i].mnemonic + " " + insns[i].operands;
    };
    auto branch = [&](const char *mnemonic, size_t i, int64_t delta) {
        std::ostringstream os;
        os << mnemonic << " 0x" << std::hex << (base + i * 4 + delta);
        return os.str();
    };
    SY_CHECK_EQ(text(0), std::string("nop"));
    SY_CHECK_EQ(text(1), std::string("ret"));
    SY_CHECK_EQ(text(2), std::string("ret x1"));
    SY_CHECK_EQ(text(3), branch("b", 3, 8));
    SY_CHECK_EQ(text(4), branch("b", 4, -4));
    SY_CHECK_EQ(text(5), branch("bl", 5, 16));
    SY_CHECK_EQ(text(6), branch("bl", 6, -8));
    SY_CHECK_EQ(text(7), branch("b.ne", 7, 8));
    SY_CHECK_EQ(text(8), branch("b.eq", 8, -4));
    SY_CHECK_EQ(text(9), std::string("mov x0, #42"));
    SY_CHECK_EQ(text(10), std::string("mov w1, #65536"));
    SY_CHECK_EQ(text(11), std::string("stp x29, x30, [x31, #16]"));
    SY_CHECK_EQ(text(12), std::string("ldp x20, x19, [x31, #-16]"));
    SY_CHECK_EQ(text(13), std::string("stp w0, w1, [x2]"));
    SY_CHECK_EQ(text(14), std::string(".word 0xdeadbeef"));

    Disasm::Instruction insn{0x1000, 0xD503201F, "nop", ""};
    SY_CHECK_EQ(Disasm::formatInstruction(insn), std::string("000000001000  d503201f  nop"));
}

static void testFuzzyScan() {
    const float floats[] = {98.4f, 98.5f, 99.0f, 99.5f, 99.6f, NAN};
    auto hits =
        Scanner::findValueFuzzy(addressOf(floats), sizeof(floats), 99.0, 0.5, ValueType::Float32);
    SY_CHECK_EQ(hits.size(), 3u);
    SY_CHECK(contains(hits, addressOf(floats[1])));
    SY_CHECK(contains(hits, addressOf(floats[3])));

    const double doubles[] = {-1.0, 0.0, 1.0, 5.0};
    hits = Scanner::findValueFuzzy(addressOf(doubles), sizeof(doubles), 0, 1.0, ValueType::Float64);
    SY_CHECK_EQ(hits.size(), 3u);

    const int32_t ints[] = {-12, -10, -8, 10};
    hits = Scanner::findValueFuzzy(addressOf(ints), sizeof(ints), -10, 2, ValueType::Int32);
    SY_CHECK_EQ(hits.size(), 3u);

    const int64_t longs[] = {1LL << 40, (1LL << 40) + 3, 0};
    hits = Scanner::findValueFuzzy(addressOf(longs), sizeof(longs), static_cast<double>(1LL << 40),
                                   2, ValueType::Int64);
    SY_CHECK_EQ(hits.size(), 1u);

    // Every other type is documented as unsupported.
    for (ValueType type : {ValueType::Int8, ValueType::UInt8, ValueType::Int16, ValueType::UInt16,
                           ValueType::UInt32, ValueType::UInt64}) {
        SY_CHECK(Scanner::findValueFuzzy(addressOf(ints), sizeof(ints), 0, 1000, type).empty());
    }
}

static void testGroupScan() {
    struct Player {
        int32_t hp;
        int32_t mp;
        float speed;
    };
    // Written at run time so the pattern is not also a constant in the binary.
    const size_t pageSize = static_cast<size_t>(getpagesize());
    void *page = mmap(nullptr, pageSize, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    SY_CHECK(page != MAP_FAILED);
    if (page == MAP_FAILED)
        return;
    auto *player = reinterpret_cast<Player *>(static_cast<uint8_t *>(page) + 64);
    player->hp = 0x5A17C0DE;
    player->mp = 0x13572468;
    player->speed = 1.5f;

    auto field = [](int64_t offset, ValueType type, const auto &value) {
        GroupField f{offset, type, std::vector<uint8_t>(sizeof(value))};
        std::memcpy(f.value.data(), &value, sizeof(value));
        return f;
    };
    GroupPattern pattern;
    pattern.fields = {field(4, ValueType::Int32, player->mp),
                      field(0, ValueType::Int32, player->hp),
                      field(8, ValueType::Float32, player->speed)};
    SY_CHECK_EQ(pattern.maxSpan(), 12u);

    SY_CHECK(GroupScanner::matchAt(addressOf(*player), pattern));
    SY_CHECK(!GroupScanner::matchAt(addressOf(*player) + 4, pattern));
    SY_CHECK(!GroupScanner::matchAt(addressOf(*player), GroupPattern{}));
    SY_CHECK(contains(GroupScanner::scan(pattern, 1000), addressOf(*player)));

    // Without a field at offset 0 the first one anchors the scan, and the result
    // is still the struct base rather than the anchor's address.
    pattern.fields.erase(pattern.fields.begin() + 1);
    SY_CHECK(contains(GroupScanner::scan(pattern, 1000), addressOf(*player)));

    SY_CHECK(GroupScanner::scan(pattern, 0).empty());
    SY_CHECK(GroupScanner::scan(GroupPattern{}, 10).empty());
    munmap(page, pageSize);
}

static void testPointerChain() {
    // Volatile: the chain must go through memory, not a folded constant.
    int32_t *volatile *root = &g_chainRoot;
    *root = &g_chainTarget[0];

    const ImageInfo image = Image::getBase();
    PointerChain chain;
    chain.moduleName = image.name;
    chain.moduleOffset = reinterpret_cast<uintptr_t>(&g_chainRoot) - image.base;
    chain.offsets = {8};
    SY_CHECK_EQ(chain.resolve(), addressOf(g_chainTarget[2]));
    SY_CHECK(PointerScanner::validate(chain, addressOf(g_chainTarget[2])));
    SY_CHECK(!PointerScanner::validate(chain, addressOf(g_chainTarget[1])));

    *root = nullptr;
    SY_CHECK_EQ(chain.resolve(), 0u);
    *root = &g_chainTarget[0];

    PointerChain printed;
    printed.moduleName = "/Applications/Game.app/Game";
    printed.moduleOffset = 0x1A0;
    printed.offsets = {0x10, -8};
    SY_CHECK_EQ(printed.toString(), std::string("Game+0x1a0 -> [+0x10] -> [-0x8]"));

    printed.moduleName = "no such module";
    SY_CHECK_EQ(printed.resolve(), 0u);
    SY_CHECK(PointerScanner::scan(PointerScanConfig{}).empty());
}

// Every chain has to start inside an image. The heap block the target is in may well
// lie within 256 MB of one, and used to be reported as part of it.
static void testPointerScan() {
    auto *object = static_cast<int32_t *>(calloc(4, sizeof(int32_t)));
    int32_t *volatile *root = &g_chainRoot;
    *root = object;

    PointerScanConfig config;
    config.targetAddress = addressOf(object[2]);
    config.maxDepth = 1;
    config.maxOffset = 64;
    const auto chains = PointerScanner::scan(config);
    bool found = false;
    for (const auto &chain : chains) {
        SY_CHECK(!chain.offsets.empty());
        SY_CHECK(PointerScanner::validate(chain, config.targetAddress));
        const uintptr_t start = Image::find(chain.moduleName).base + chain.moduleOffset;
        SY_CHECK(Image::containing(start).isValid());
        found = found || start == reinterpret_cast<uintptr_t>(&g_chainRoot);
    }
    SY_CHECK(found);

    // A target in an image's own data needs no pointer at all.
    config.targetAddress = addressOf(g_chainTarget[1]);
    config.maxResults = 1;
    const auto direct = PointerScanner::scan(config);
    SY_CHECK(!direct.empty() && direct.front().offsets.empty());
    *root = &g_chainTarget[0];
    free(object);
}

static void testSnapshot() {
    uint8_t bytes[16] = {};
    auto before = SnapshotManager::capture(addressOf(bytes), sizeof(bytes), "first label");
    SY_CHECK_EQ(before.bytes.size(), sizeof(bytes));
    bytes[3] = 7;
    bytes[9] = 9;
    auto after = SnapshotManager::capture(addressOf(bytes), sizeof(bytes), "after");
    auto diffs = SnapshotManager::diff(before, after);
    SY_CHECK_EQ(diffs.size(), 2u);
    if (diffs.size() == 2) {
        SY_CHECK_EQ(diffs[0].address, addressOf(bytes[3]));
        SY_CHECK_EQ(static_cast<int>(diffs[1].after), 9);
    }
    SY_CHECK_EQ(SnapshotManager::diff(before, after, 1).size(), 1u);
    SY_CHECK(SnapshotManager::capture(0, 16, "bad").bytes.empty());

    const std::string path = "/tmp/shirayuki_snapshot_" + std::to_string(getpid());
    SY_CHECK(SnapshotManager::save(after, path));
    MemorySnapshot loaded;
    SY_CHECK(SnapshotManager::load(path, loaded));
    SY_CHECK(loaded.bytes == after.bytes);
    SY_CHECK_EQ(loaded.start, after.start);
    SY_CHECK_EQ(loaded.label, after.label);
    unlink((path + ".bin").c_str());
    unlink((path + ".meta").c_str());
}

static void testReadCache() {
    volatile int32_t value = 1;
    const uintptr_t address = reinterpret_cast<uintptr_t>(&value);
    ReadCache cache;
    auto read = [&] {
        int32_t out = 0;
        SY_CHECK(cache.read(address, &out, sizeof(out)) == Status::Success);
        return out;
    };

    // A TTL of zero disables caching.
    SY_CHECK_EQ(read(), 1);
    value = 2;
    SY_CHECK_EQ(read(), 2);

    cache.setTTL(60 * 1000);
    SY_CHECK_EQ(read(), 2);
    value = 3;
    SY_CHECK_EQ(read(), 2);

    // A different width at the same address must not be served from the cache.
    int16_t narrow = 0;
    SY_CHECK(cache.read(address, &narrow, sizeof(narrow)) == Status::Success);
    SY_CHECK_EQ(narrow, static_cast<int16_t>(3));
    SY_CHECK_EQ(read(), 3);

    value = 4;
    cache.invalidate(address);
    SY_CHECK_EQ(read(), 4);
    value = 5;
    cache.clear();
    SY_CHECK_EQ(read(), 5);

    int32_t out = 0;
    SY_CHECK(cache.read(0, &out, sizeof(out)) == Status::InvalidAddress);
}

static void run() {
    testDisassembly();
    testFuzzyScan();
    testGroupScan();
    testPointerChain();
    testPointerScan();
    testSnapshot();
    testReadCache();
}

SY_MAIN("test_tools")

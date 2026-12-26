#include "Access/Patch.hpp"
#include "Access/Hex.hpp"
#include "Access/Memory.hpp"
#include "Values/Bytes.hpp"
#include <cstring>

namespace Shirayuki {

Patch Patch::createWithBytes(uintptr_t address, const void *bytes, size_t len) {
    Patch p;
    if (!address || !bytes || !len)
        return p;

    p.m_address = address;
    p.m_patchBytes = copyBytes(bytes, len);

    p.m_origBytes.resize(len);
    if (Memory::read(address, p.m_origBytes.data(), len) != Status::Success) {
        return Patch{};
    }

    return p;
}

Patch Patch::createWithHex(uintptr_t address, const std::string &hex) {
    auto bytes = Hex::toBytes(hex);
    if (bytes.empty())
        return Patch{};
    return createWithBytes(address, bytes.data(), bytes.size());
}

Patch Patch::createNop(uintptr_t address, size_t count) {
    // ARM64 NOP = 0xD503201F (little-endian: 1F 20 03 D5)
    static constexpr uint8_t kNopLE[4] = {0x1F, 0x20, 0x03, 0xD5};
    std::vector<uint8_t> nops(count * 4);
    for (size_t i = 0; i < count; i++) {
        memcpy(nops.data() + i * 4, kNopLE, 4);
    }
    return createWithBytes(address, nops.data(), nops.size());
}

bool Patch::setApplied(bool applied) {
    if (!isValid())
        return false;
    if (m_applied == applied)
        return true;

    const auto &bytes = applied ? m_patchBytes : m_origBytes;
    if (Memory::write(m_address, bytes.data(), bytes.size()) != Status::Success)
        return false;
    m_applied = applied;
    return true;
}

bool Patch::apply() {
    return setApplied(true);
}

bool Patch::restore() {
    return setApplied(false);
}

std::vector<uint8_t> Patch::currentBytes() const {
    std::vector<uint8_t> current(m_patchBytes.size());
    if (!isValid() || Memory::read(m_address, current.data(), current.size()) != Status::Success)
        return {};
    return current;
}

bool Patch::isApplied() const {
    return isValid() && currentBytes() == m_patchBytes;
}

std::string Patch::currentHex() const {
    return Hex::fromBytes(currentBytes());
}

std::string Patch::originalHex() const {
    return Hex::fromBytes(m_origBytes);
}

std::string Patch::patchHex() const {
    return Hex::fromBytes(m_patchBytes);
}

} // namespace Shirayuki

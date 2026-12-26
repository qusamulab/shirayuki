#include "Access/Hex.hpp"
#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace Shirayuki {

bool Hex::parseByte(const std::string &token, uint8_t &out) {
    unsigned int value;
    std::istringstream ss(token);
    if (!(ss >> std::hex >> value) || value > 0xFF)
        return false;
    out = static_cast<uint8_t>(value);
    return true;
}

bool Hex::isWildcard(const std::string &token) {
    return token == "?" || token == "??";
}

std::vector<uint8_t> Hex::toBytes(const std::string &hex) {
    std::vector<uint8_t> bytes;
    uint8_t byte = 0;

    if (hex.find_first_of(" ?") != std::string::npos) {
        std::istringstream ss(hex);
        std::string token;
        while (ss >> token) {
            if (isWildcard(token))
                byte = 0;
            else if (!parseByte(token, byte))
                return {};
            bytes.push_back(byte);
        }
        return bytes;
    }

    for (size_t i = 0; i + 1 < hex.length(); i += 2) {
        if (!parseByte(hex.substr(i, 2), byte))
            return {};
        bytes.push_back(byte);
    }
    return bytes;
}

std::string Hex::fromBytes(const void *data, size_t len) {
    std::ostringstream ss;
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; i++) {
        if (i > 0)
            ss << ' ';
        ss << std::uppercase << std::setfill('0') << std::setw(2) << std::hex
           << static_cast<unsigned>(bytes[i]);
    }
    return ss.str();
}

std::string Hex::fromBytes(const std::vector<uint8_t> &data) {
    return fromBytes(data.data(), data.size());
}

std::string Hex::dump(uintptr_t address, size_t len, size_t bytesPerLine) {
    if (!len || !bytesPerLine)
        return {};

    // `len` reaches here straight from a text field. Without a cap, a fat-
    // fingered length allocates and zero-fills that many bytes before the read
    // is even attempted — a 1 TB request will exhaust memory rather than fail.
    if (len > kMaxHexDumpLength)
        return "<length too large>";

    std::ostringstream ss;
    std::vector<uint8_t> buf(len);

    if (Memory::read(address, buf.data(), len) != Status::Success) {
        return "<read failed>";
    }

    for (size_t i = 0; i < len; i += bytesPerLine) {
        ss << std::setfill('0') << std::setw(16) << std::hex << (address + i) << "  ";

        size_t lineLen = std::min(bytesPerLine, len - i);
        for (size_t j = 0; j < bytesPerLine; j++) {
            if (j < lineLen) {
                ss << std::setfill('0') << std::setw(2) << std::hex
                   << static_cast<unsigned>(buf[i + j]) << ' ';
            } else {
                ss << "   ";
            }
            if (j == 7)
                ss << ' ';
        }

        ss << " |";
        for (size_t j = 0; j < lineLen; j++) {
            // isprint takes an int that must be representable as unsigned char;
            // passing a negative char is undefined.
            const unsigned char c = buf[i + j];
            ss << (std::isprint(c) ? static_cast<char>(c) : '.');
        }
        ss << "|\n";
    }

    return ss.str();
}

bool Hex::isValid(const std::string &hex) {
    if (hex.empty())
        return false;
    for (char c : hex) {
        if (c == ' ' || c == '?')
            continue;
        if (!isxdigit(c))
            return false;
    }
    return true;
}

} // namespace Shirayuki

#ifndef SHIRAYUKI_SESSION_HPP
#define SHIRAYUKI_SESSION_HPP

#include "Process/PointerChain.hpp"
#include "Values/ValueFormat.hpp"
#include "Workers/Freeze.hpp"
#include <string>

namespace Shirayuki {

// Bookmark: a named address with associated metadata
struct Bookmark {
    std::string name;
    uintptr_t address;
    ValueType type;
    std::string notes;
    std::string group;
    PointerChain chain; // how to find the address again after a relaunch, if known

    // Where the bookmark points now, or 0 if its chain leads nowhere.
    uintptr_t resolve() const {
        return chain.empty() ? address : chain.resolve();
    }
};

// Session: everything persisted between launches
struct Session {
    std::string name;
    std::string targetBundle; // bundle ID of target app
    std::vector<Bookmark> bookmarks;
    std::vector<FreezeEntry> freezeEntries;
    std::vector<PointerChain> pointerChains;

    // Patch records (address + patch hex + original hex)
    struct PatchRecord {
        uintptr_t address;
        std::string patchHex;
        std::string originalHex;
        std::string label;
        bool autoApply;     // apply on load
        PointerChain chain; // the address as an offset into its image
    };
    std::vector<PatchRecord> patches;

    // Search history
    std::vector<std::string> searchHistory;
};

// Whether a saved patch still fits the running app.
enum class PatchCheck {
    Ready,
    NotPortable,  // saved with an absolute address only, which ASLR has since moved
    ImageMissing, // its image is not loaded, or not yet
    BytesChanged, // memory no longer holds the original bytes: a different app version
};

namespace SessionManager {
// Find where `patch` belongs in this launch. Sets `address` when Ready. Writing a
// patch without this check overwrites whatever code now sits at the old address.
PatchCheck checkPatch(const Session::PatchRecord &patch, uintptr_t &address);

// Save session to JSON file
bool save(const Session &session, const std::string &filePath);

// Load session from JSON file
bool load(const std::string &filePath, Session &outSession);

// Get default save directory (app Documents)
std::string defaultDirectory();

// List available session files
std::vector<std::string> listSessions();

// Delete a session file
bool deleteSession(const std::string &filePath);

// Auto-save path for current target
std::string autoSavePath(const std::string &bundleId);
} // namespace SessionManager

} // namespace Shirayuki

#endif // SHIRAYUKI_SESSION_HPP

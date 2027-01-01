#import "SYBookmarkHandler.h"
#import "SYPatchHandler.h"
#import "SYPointerHandler.h"
#import "SYSearchHandler.h"
#import "SYToast.h"
#import "Session/Session.hpp"
#import "ShirayukiViewController+Private.h"
#import "Workers/Freeze.hpp"

using namespace Shirayuki;

// How long patches applied at launch are on trial. A file marks the trial. Still there
// at the next launch, it means the app did not survive them, and applying them again
// would leave no chance to open the panel and turn them off. Not a user default: those
// are written later, and are lost when the app crashes right away.
static const NSTimeInterval kLaunchTrialSeconds = 10;

static std::string autoSavePath() {
    return SessionManager::autoSavePath(
        [NSBundle.mainBundle.bundleIdentifier ?: @"unknown" UTF8String]);
}

static NSString *trialMarkerPath() {
    return [@(autoSavePath().c_str()) stringByAppendingString:@".trial"];
}

@implementation ShirayukiViewController (Session)

- (BOOL)saveSession {
    Session session;
    session.name = "autosave";
    session.targetBundle = [NSBundle.mainBundle.bundleIdentifier ?: @"unknown" UTF8String];
    session.bookmarks = [self.bookmarkHandler bookmarks];
    session.pointerChains = [self.pointerHandler chains];
    session.patches = [self.patchHandler patchRecords];
    const auto unavailable = self.unavailablePatches;
    session.patches.insert(session.patches.end(), unavailable.begin(), unavailable.end());
    session.freezeEntries = FreezeManager::shared().entries();
    // An address in an image's data survives a relaunch as an offset into it.
    for (auto &entry : session.freezeEntries) {
        if (entry.chain.empty())
            entry.chain = PointerChain::forAddress(entry.address);
    }
    for (auto &bookmark : session.bookmarks) {
        if (bookmark.chain.empty())
            bookmark.chain = PointerChain::forAddress(bookmark.address);
    }
    for (NSString *query in [self.searchHandler searchHistory])
        session.searchHistory.push_back([query UTF8String]);

    return SessionManager::save(session, autoSavePath());
}

- (NSUInteger)unavailablePatchCount {
    return self.unavailablePatches.size();
}

- (void)retryUnavailablePatches {
    const auto patches = self.unavailablePatches;
    const NSUInteger restored = [self restorePatches:patches applying:NO];
    [SYToast show:[NSString stringWithFormat:@"%lu of %zu patches restored",
                                             (unsigned long)restored, patches.size()]
             type:restored ? SYToastSuccess : SYToastWarning];
    [self reloadTable];
}

- (void)forgetUnavailablePatches {
    self.unavailablePatches = {};
    [self reloadTable];
}

// List the patches that fit, and keep the others as unavailable. With `applying`,
// write those marked to be applied at launch.
- (NSUInteger)restorePatches:(const std::vector<Session::PatchRecord> &)patches
                    applying:(BOOL)applying {
    NSUInteger restored = 0;
    std::vector<Session::PatchRecord> unavailable;
    for (const auto &record : patches) {
        uintptr_t address = 0;
        const PatchCheck check = SessionManager::checkPatch(record, address);
        if (check == PatchCheck::Ready && [self.patchHandler addRecord:record
                                                             atAddress:address
                                                                 apply:applying])
            restored++;
        else if (check != PatchCheck::NotPortable)
            unavailable.push_back(record);
    }
    self.unavailablePatches = unavailable;
    return restored;
}

@end

@implementation ShirayukiViewController (SessionRestore)

- (void)restoreSession {
    Session session;
    if (!SessionManager::load(autoSavePath(), session))
        return;

    NSMutableArray<NSString *> *history = [NSMutableArray new];
    for (const auto &query : session.searchHistory) {
        if (NSString *text = [NSString stringWithUTF8String:query.c_str()])
            [history addObject:text];
    }
    [self.searchHandler restoreHistory:history];
    [self.pointerHandler restoreChains:session.pointerChains];

    for (auto &bookmark : session.bookmarks) {
        // Without a chain the address was good for one launch only. Keep the
        // bookmark for its name, but never point at whatever is there now.
        if (bookmark.chain.empty())
            bookmark.address = 0;
    }
    [self.bookmarkHandler restoreBookmarks:session.bookmarks];

    // Paused, so that nothing is written until the user says so.
    NSUInteger freezes = 0;
    for (auto &entry : session.freezeEntries) {
        if (entry.chain.empty() || entry.value.size() != valueTypeSize(entry.type))
            continue;
        entry.active = false;
        entry.address = entry.chain.resolve();
        FreezeManager::shared().add(entry);
        freezes++;
    }

    NSFileManager *files = NSFileManager.defaultManager;
    NSString *marker = trialMarkerPath();
    const BOOL crashed = [files fileExistsAtPath:marker];
    [files removeItemAtPath:marker error:nil];
    BOOL applying = NO;
    for (const auto &patch : session.patches)
        applying = applying || (patch.autoApply && !crashed);
    // Without the marker there is no way back from a bad patch, so then apply none.
    applying = applying && [NSData.data writeToFile:marker atomically:NO];
    const NSUInteger patches = [self restorePatches:session.patches applying:applying];
    if (applying) {
        dispatch_after(
            dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kLaunchTrialSeconds * NSEC_PER_SEC)),
            dispatch_get_main_queue(), ^{
                [files removeItemAtPath:marker error:nil];
            });
    }

    if (crashed) {
        self.restoreMessage = @"The app quit soon after applying patches last time, so they are "
                              @"off. Tap one to turn it on.";
    } else if (patches || freezes) {
        self.restoreMessage =
            [NSString stringWithFormat:@"Restored %lu patches and %lu paused freezes",
                                       (unsigned long)patches, (unsigned long)freezes];
    }
}

@end

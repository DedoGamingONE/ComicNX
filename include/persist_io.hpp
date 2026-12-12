#pragma once

// Injectable I/O seam for the shared SD persistence layer (rework, card
// t_6dfad69f). The device commitStore (source/persist.cpp, __SWITCH__
// half) is a thin adapter over the fs:: file edge; this header declares the
// pure decision flow it delegates to, parameterized by the file operations,
// so the host suite (tests/persist_test.cpp) can run the EXACT commit
// logic against an in-memory filesystem with fault injection.
//
// The seam changes no public API and no on-disk schema: persist.hpp and the
// G0 envelope stay as they are for every consumer (G2/G4/G5). It exists to
// prove the two failure-path contracts of the atomic-commit design:
//
//  1) a failed tmp-to-target rename NEVER falls back to a direct write on
//     the existing target (that would delete/truncate the old file and
//     break the G0 atomic-commit contract): the commit aborts, the tmp is
//     removed and the prior target stays byte-intact;
//  2) a failed .bad backup write of a corrupt original NEVER clears the
//     pending event and continues with the rewrite: the commit aborts and
//     the original bytes stay pending until a backup succeeds (the next
//     commit retries the backup).
//
// Host build: plain C++17, no libnx dependency (same pattern as the pure
// half of persist.hpp). Device build: the __SWITCH__ commitStore binds the
// ops table to fs::writeFile/fs::fileExists/fs::mkpath, libc rename() and
// remove(); nothing else changes.

#include <string>
#include <vector>

#include "persist.hpp" // StoreId (the envelope helpers stay in persist.hpp)

namespace persist {

    // Per-store corruption-event retention (spec section 1.2). The device
    // layer keeps one of these per store for the session; the host tests
    // construct their own. `pending` + `originalBytes` are the retained
    // original of the current corruption event: kept from the CORRUPT
    // loadStore until a commitStore writes the .bad backup successfully,
    // then cleared. A failed backup write leaves both untouched.
    struct corruptState {
        bool pending = false;
        std::string originalBytes;
    };

    // The file operations the commit mechanics run through. Semantics on
    // the device (the host test binds the same signatures to an in-memory
    // filesystem):
    //  * mkpath: create the directory tree; the return value is
    //    informational (a failure surfaces as the tmp write failing);
    //  * writeFile: write the WHOLE file (create or truncate); false on
    //    failure;
    //  * fileExists: true when the path exists;
    //  * renameFile: same-directory atomic exchange; 0 on success,
    //    nonzero on failure (libc/libnx convention);
    //  * removeFile: delete the path; the return value is informational
    //    (used only to clean up a failed commit's tmp file).
    struct commitOps {
        bool (*mkpath)(const std::string& path);
        bool (*writeFile)(const std::string& path, const std::string& bytes);
        bool (*fileExists)(const std::string& path);
        int  (*renameFile)(const std::string& from, const std::string& to);
        void (*removeFile)(const std::string& path);
    };

    // Why a commitStoreWithOps call ended. Every non-OK outcome leaves the
    // prior target file EXACTLY as it was (no partial overwrite, no direct
    // write) and, when the backup step failed, leaves the corruption event
    // pending with its original bytes intact.
    enum class commitOutcome {
        OK,                // backup (when pending) + tmp write + rename all succeeded
        BACKUP_FAILED,     // .bad backup write failed: event untouched, commit aborted
        TMP_WRITE_FAILED,  // tmp write failed: target untouched, commit aborted
        RENAME_FAILED      // rename failed: tmp removed, target untouched,
                           // no direct-write fallback (contract 1 above)
    };

    // The exact commit flow the device commitStore runs, parameterized by
    // ops (host-tested failure-path suite in tests/persist_test.cpp):
    //  1) when state.pending, write the retained original bytes to the
    //     first free <file>.bad.<n> slot FIRST (never overwriting an
    //     existing backup). On failure return BACKUP_FAILED with the state
    //     untouched: the original is preserved until a backup succeeds
    //     (contract 2) and the next commit retries it. On success clear
    //     pending + originalBytes.
    //  2) mkpath the store root, serialize the envelope, write
    //     <file>.tmp. On failure return TMP_WRITE_FAILED.
    //  3) rename <file>.tmp over <file>. On failure remove the tmp and
    //     return RENAME_FAILED: the prior target is never overwritten
    //     (contract 1). On success return OK.
    // The function touches no global state and no platform file API: all
    // I/O goes through ops, so every failure above can be injected and
    // asserted on the host.
    commitOutcome commitStoreWithOps(StoreId id,
                                     const std::vector<std::string>& items,
                                     corruptState& state,
                                     const commitOps& ops);

} // namespace persist
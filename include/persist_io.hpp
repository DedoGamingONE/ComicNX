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
// prove the failure-path contracts of recoverable file replacement:
//
//  1) SD rename does not replace an existing target, so the old target is
//     moved to a recovery name before install; a failed install restores it
//     or retains it under that name for recovery on the next load;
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
    //  * renameFile: same-directory rename to a path that does not exist; 0 on
    //    success, nonzero on failure (libc/libnx convention);
    //  * removeFile: delete a path; used for tmp cleanup and stale rollback
    //    removal after a replacement or recovery.
    struct commitOps {
        bool (*mkpath)(const std::string& path);
        bool (*writeFile)(const std::string& path, const std::string& bytes);
        bool (*fileExists)(const std::string& path);
        int  (*renameFile)(const std::string& from, const std::string& to);
        void (*removeFile)(const std::string& path);
    };

    // Why a commitStoreWithOps call ended. A failed install restores the
    // previous file or retains it under .replace-old for load recovery. A
    // failed .bad backup leaves its corruption event and original bytes
    // intact.
    enum class commitOutcome {
        OK,                // backup (when pending) + tmp write + rename all succeeded
        BACKUP_FAILED,     // .bad backup write failed: event untouched, commit aborted
        TMP_WRITE_FAILED,  // tmp write failed: target untouched, commit aborted
        RENAME_FAILED      // rename failed: tmp removed, old file restored
                           // or retained under .replace-old for recovery
    };

    // Recover a previous replacement interrupted between moving the target
    // to <file>.replace-old and installing the new target. If the target is
    // absent, restore the old file; if the target exists, the new install
    // completed and the rollback copy can be removed. The device loader runs
    // this before reading each store, and host tests run the same logic.
    bool recoverStoreWithOps(StoreId id, const commitOps& ops);

    // The exact commit flow the device commitStore runs, parameterized by
    // ops (host-tested failure-path suite in tests/persist_test.cpp):
    //  1) recover a prior interrupted replacement and back up corrupt bytes;
    //  2) write <file>.tmp; if a target exists, move it to
    //     <file>.replace-old because SD rename does not overwrite files;
    //  3) rename the tmp into place; on failure restore the old target, or
    //     retain it under the recovery name if restoration also fails.
    // This replacement is recoverable, not atomic across process interruption.
    commitOutcome commitStoreWithOps(StoreId id,
                                     const std::vector<std::string>& items,
                                     corruptState& state,
                                     const commitOps& ops);

} // namespace persist
// openTIT - Copying part of an archive into smaller ones, for tests with real files.
//
// The entries are copied as they are stored (nothing is decompressed), under the names they
// have, so each part is an archive like the original with fewer files.
#pragma once

#include "ape/file/Psarc.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ape::file {

struct ExportProgress {
    uint64_t bytesDone = 0;
    uint64_t bytesTotal = 0;
    int part = 0;          // from 1
};
// Called now and then; false stops the export.
using ExportProgressCallback = std::function<bool(const ExportProgress&)>;

struct ExportResult {
    bool ok = false;
    std::string problem;              // for the user, when it is not ok; empty when it was stopped
    std::vector<std::string> parts;   // the archives written
    uint64_t bytes = 0;
};

// Writes the entries `indices`, in this order, to <folder><stem>-part01.psarc and so on, none
// longer than `maxPartBytes` (an entry that alone is longer is left out). Older parts of the
// same names are replaced. When it fails or is stopped, no part is left behind.
ExportResult ExportEntries(PsarcArchive& archive, const std::vector<int>& indices, const std::string& folder,
                           const std::string& stem, uint64_t maxPartBytes, const ExportProgressCallback& progress);

// Chooses the files of the archive a test of the start-up, the front end and the first level
// needs, the most important first, up to about `maxBytes` stored bytes in all. `goOn` is called
// with the number of files looked into so far; false stops (the result is then empty).
std::vector<int> ChooseTestFiles(PsarcArchive& archive, uint64_t maxBytes, uint64_t maxFileBytes,
                                 const std::function<bool(size_t)>& goOn);

// Chooses a second set for tests of the other episodes: a level of each kind of minigame, then
// for each episode the main level, the hideout and one mission level, with what they name and
// the episode's sounds. Everything the first set takes is left out: that set is worked out
// again here from its limits (`firstMaxBytes`, `firstMaxFileBytes`), so the same archive always
// gives two sets without a common file.
std::vector<int> ChooseMoreLevelFiles(PsarcArchive& archive, uint64_t firstMaxBytes, uint64_t firstMaxFileBytes,
                                      uint64_t maxBytes, uint64_t maxFileBytes,
                                      const std::function<bool(size_t)>& goOn);

// Chooses a third set: every level that neither of the first two sets has, with what else these
// levels name. The first two sets are worked out again here from their limits.
std::vector<int> ChooseOtherLevelFiles(PsarcArchive& archive, uint64_t firstMaxBytes, uint64_t firstMaxFileBytes,
                                       uint64_t moreMaxBytes, uint64_t maxBytes, uint64_t maxFileBytes,
                                       const std::function<bool(size_t)>& goOn);

// Writes opentit_files.txt (every file of the archive with its size, and the totals of each
// folder) into the user folder, unless it is there for this archive already.
void WriteArchiveFileList(const PsarcArchive& archive);

} // namespace ape::file

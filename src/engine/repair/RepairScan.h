#pragma once

#include "engine/repair/RepairTypes.h"

#include <QSize>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace drift::repair {

struct ScanOptions
{
    QString referencePath; // healthy clip from the same camera, optional
    QSize guessSize;       // frame size for the H.264 settings guess; empty tries common sizes
    bool allowGuess = true;
};

struct ScanCallbacks
{
    // Fraction done and a short translated phase label ("Reading the index", ...).
    std::function<void(double, const QString &)> progress;
    // An intermediate report (layout known, health still coming), so the map can show early.
    std::function<void(std::shared_ptr<const FileReport>)> partial;
};

// Runs the whole check on one file: container walk, decode scan when it opens, carving and
// parameter-set recovery when it does not, then a verdict and findings. Blocking; run on a job
// thread. Polls `cancel` everywhere.
std::shared_ptr<const FileReport> scanFile(const QString &path, const ScanOptions &options,
                                           const std::atomic<bool> *cancel = nullptr,
                                           const ScanCallbacks &callbacks = {});

// Index of the span containing `offset` in sorted, tiling `spans`, or -1.
int spanAt(const std::vector<Span> &spans, int64_t offset);

} // namespace drift::repair

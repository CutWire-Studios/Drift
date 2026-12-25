#pragma once

#include <QString>

namespace drift::repair {

struct QuickHealth
{
    enum class State { Unknown, Ok, Damaged };
    State state = State::Unknown;
    bool isoBmff = false; // MP4/MOV box structure at the start of the file
    bool hasIndex = false; // moov or moof found
    bool hasMedia = false; // mdat found
    QString reason;        // translated, empty unless Damaged
};

// A cheap structural check for import time: reads only the MP4/MOV top-level box headers (a few
// dozen small reads, no decode, no sample tables). Unknown for other containers. Blocking: call it
// off the GUI thread.
QuickHealth quickHealthCheck(const QString &path);

} // namespace drift::repair

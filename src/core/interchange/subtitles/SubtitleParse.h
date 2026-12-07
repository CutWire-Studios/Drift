#pragma once

#include "core/project/SubtitleCue.h"

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

struct SubtitleParseError
{
    Q_GADGET
    Q_PROPERTY(int line MEMBER line FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
public:
    int line = 0; // 1-based line in the input text
    QString message;
    bool operator==(const SubtitleParseError &) const = default;
};

struct SubtitleParseResult
{
    Q_GADGET
    Q_PROPERTY(int count READ count FINAL)
    Q_PROPERTY(int errorCount READ errorCount FINAL)
    Q_PROPERTY(QList<drift::SubtitleParseError> errors MEMBER errors FINAL)
public:
    QList<SubtitleCue> cues;
    QList<SubtitleParseError> errors;
    int count() const { return int(cues.size()); }
    int errorCount() const { return int(errors.size()); }
};

} // namespace drift

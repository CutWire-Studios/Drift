#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A folder in the media bin's hierarchy. Nesting is via parentId, like a filesystem —
// empty parentId means the folder lives at bin root.
struct BinFolder
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString parentId MEMBER parentId FINAL)
public:
    QString id;
    QString name;
    QString parentId;
    bool operator==(const BinFolder &) const = default;
};

} // namespace drift

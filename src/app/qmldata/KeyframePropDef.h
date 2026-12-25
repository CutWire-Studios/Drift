#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// What an inspector's keyframed property row shows: the property key EditorState addresses, its
// label, the value it holds with no keys, and the decimals it is shown with. Built in QML.
struct KeyframePropDef
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(double def MEMBER def FINAL)
    Q_PROPERTY(int decimals MEMBER decimals FINAL)
public:
    QString key;
    QString label;
    double def = 0;
    int decimals = 2;
    bool operator==(const KeyframePropDef &) const = default;
};

} // namespace drift

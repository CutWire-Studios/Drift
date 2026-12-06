#pragma once

#include <QtQml/qqmlregistration.h>

#include "app/qmldata/KeyValueEntry.h"

// QML value-type names for the view and entry gadgets of the app and ui layers (core gadgets are in
// src/ui/qmltypes/CoreValueTypes.h). The gadget lives next to its producer; this header only names
// it for QML, through a QML_FOREIGN wrapper since driftapp is a static library. Add
// QML_STRUCTURED_VALUE when QML constructs the value (a setter argument, a preview fixture).

struct KeyValueEntryQml
{
    Q_GADGET
    QML_FOREIGN(drift::KeyValueEntry)
    QML_VALUE_TYPE(keyValueEntry)
    QML_STRUCTURED_VALUE
};

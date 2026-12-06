#pragma once

#include "core/project/GuideSet.h"

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A guide set as the picker shows it: the core set's fields, its name translated when built in,
// and this machine's state for it.
struct GuideSetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool builtIn MEMBER builtIn FINAL)
    Q_PROPERTY(bool active MEMBER active FINAL)
    Q_PROPERTY(bool inLibrary MEMBER inLibrary FINAL)
    Q_PROPERTY(QList<drift::GuideItem> items MEMBER items FINAL)
public:
    QString id;
    QString name;
    bool builtIn = false;
    bool active = false;
    bool inLibrary = false;
    QList<GuideItem> items;
    bool operator==(const GuideSetView &) const = default;
};

// Canvas edges of the active guides, in canvas px.
struct GuideSnapTargets
{
    Q_GADGET
    Q_PROPERTY(QList<double> x MEMBER x FINAL)
    Q_PROPERTY(QList<double> y MEMBER y FINAL)
public:
    QList<double> x;
    QList<double> y;
    bool operator==(const GuideSnapTargets &) const = default;
};

} // namespace drift

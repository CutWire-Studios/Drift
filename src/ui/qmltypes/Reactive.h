#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Makes a binding re-run when a property it does not otherwise use changes, for bindings that read
// their value through a method: { Reactive.dependsOn(revision); return model.valueAt(index) }.
// qmlcachegen (seen with Qt 6.12.0) drops `void revision`, `(revision, x)` and unused constants as
// dead code when it compiles the binding to C++, and the dependency with them. It keeps a call.
class Reactive : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    Q_INVOKABLE void dependsOn(const QVariant &) const {}
};

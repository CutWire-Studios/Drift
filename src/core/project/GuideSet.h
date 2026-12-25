#pragma once

#include "core/base/Expected.h"

#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

enum class GuideKind { Horizontal, Vertical, Rect, Aspect };

QString guideKindToString(GuideKind kind);
GuideKind guideKindFromString(const QString &kind);

// Positions are fractions of the canvas so a guide stays put when the canvas is resized or cropped.
struct GuideItem
{
    Q_GADGET
    Q_PROPERTY(QString kind READ kindName WRITE setKindName FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(double pos MEMBER pos FINAL)
    Q_PROPERTY(double left MEMBER left FINAL)
    Q_PROPERTY(double top MEMBER top FINAL)
    Q_PROPERTY(double right MEMBER right FINAL)
    Q_PROPERTY(double bottom MEMBER bottom FINAL)
    Q_PROPERTY(double aspectW MEMBER aspectW FINAL)
    Q_PROPERTY(double aspectH MEMBER aspectH FINAL)
    Q_PROPERTY(double aspect READ aspect FINAL)
    Q_PROPERTY(QString color READ colorName WRITE setColorName FINAL)
    Q_PROPERTY(double opacity MEMBER opacity FINAL)
    Q_PROPERTY(bool locked MEMBER locked FINAL)
public:
    QString id;
    GuideKind kind = GuideKind::Vertical;
    double pos = 0.5;                                // Horizontal, Vertical
    double left = 0, top = 0, right = 0, bottom = 0; // Rect insets
    double aspectW = 16, aspectH = 9;                // Aspect: the largest centred frame of that ratio
    QColor color = Qt::white;
    double opacity = 0.5;
    bool locked = false;

    QString kindName() const { return guideKindToString(kind); }
    double aspect() const { return aspectW / aspectH; }
    QString colorName() const { return color.name(QColor::HexRgb); }
    void setKindName(const QString &name) { kind = guideKindFromString(name); }
    void setColorName(const QString &hex) { color = QColor(hex); }
    bool operator==(const GuideItem &) const = default;
};

struct GuideSet
{
    QString id;
    // Built-in names are untranslated source strings (context "GuideSet"); translate on display.
    QString name;
    bool builtIn = false;
    QList<GuideItem> items;
};

QJsonObject guideSetToJson(const GuideSet &set);
[[nodiscard]] Expected<GuideSet> guideSetFromJson(const QJsonObject &object);

// Ids of the first three match the old single guide type, so saved settings keep working.
const QList<GuideSet> &builtInGuideSets();

} // namespace drift

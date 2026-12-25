#include "app/scenegraph/SceneEmit.h"
#include "app/scenegraph/SceneRegistry.h"

#include <QCoreApplication>

namespace drift::scenegraph {

// The glyphs are built before the script runs, from the manifest entry made here.
void emitText(EmitContext &c)
{
    const auto option = [&c](const char *id) { return c.option(QString::fromLatin1(id)); };
    QString words = option("text").toString();
    words.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (words.trimmed().isEmpty()) {
        c.warn(QStringLiteral("text"), QStringLiteral("unconnected"),
               QCoreApplication::translate("SceneGraph", "No text is written"));
        c.assign(QStringLiteral("{}"));
        return;
    }
    c.textEntry = QJsonObject{{QStringLiteral("text"), words},
                              {QStringLiteral("font"), option("font").toString()},
                              {QStringLiteral("weight"), option("weight").toInt()},
                              {QStringLiteral("italic"), option("italic").toBool()},
                              {QStringLiteral("size"), option("size").toDouble()},
                              {QStringLiteral("align"), option("align").toString()},
                              {QStringLiteral("depth"), option("depth").toDouble()},
                              {QStringLiteral("bevel"), option("bevel").toDouble()},
                              {QStringLiteral("bevelSegments"), option("bevelSegments").toInt()}};

    QStringList arguments{QStringLiteral("\"") + c.id() + QLatin1Char('"')};
    for (const char *input : {"material", "side_material", "bevel_material"}) {
        const QString wire = c.wire(QString::fromLatin1(input));
        arguments.append(wire.isEmpty() ? QStringLiteral("nil") : wire);
    }
    while (arguments.constLast() == QLatin1String("nil"))
        arguments.removeLast();
    c.use(Helper::TextParts);
    c.assign(QStringLiteral("text_parts(") + arguments.join(QStringLiteral(", ")) + QLatin1Char(')'));
}

} // namespace drift::scenegraph

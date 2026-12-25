#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryFile>

// Qt parsers such as QXmlStreamReader and QTranslator-backed tr() want a QCoreApplication; build it once.
inline void fuzzEnsureApp()
{
    static int argc = 1;
    static char name[] = "drift-fuzz";
    static char *argv[] = {name, nullptr};
    static QCoreApplication app(argc, argv);
}

// For parsers that only take a path. One file is rewritten per run, which is slower than a buffer
// entry point but keeps the parser code unchanged.
inline QString fuzzWriteInput(const uint8_t *data, size_t size)
{
    static QTemporaryFile file(QDir::temp().filePath(QStringLiteral("drift-fuzz-XXXXXX")));
    if (!file.isOpen() && !file.open())
        abort();
    file.resize(0);
    file.seek(0);
    file.write(reinterpret_cast<const char *>(data), static_cast<qint64>(size));
    file.flush();
    return file.fileName();
}

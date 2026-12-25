#include "app/QmlRunCheck.h"

#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqml.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <memory>
#include <vector>

namespace drift::qmlcheck {
namespace {

enum class Phase { Startup, Created, Active, Ready, Presented, Teardown, Exit };
constexpr std::array<const char *, 7> kPhaseNames{"startup", "created", "active", "ready",
                                                  "presented", "teardown", "exit"};

QString phaseName(Phase phase)
{
    return QString::fromLatin1(kPhaseNames[std::size_t(phase)]);
}

struct Record {
    QString source{}; // qml-engine, message, scene-graph, object-creation, harness
    QString severity{};
    QString message{};
    QString url{};
    int line = 0;
    int column = 0;
    QString target{};
    Phase phase = Phase::Startup;
    bool expected = false;
};

struct Expectation {
    QString target;
    QString message;
    int count = 1;
};

enum class Kind { Preview, Shell };

struct Target {
    QString name;
    Kind kind = Kind::Preview;
    QPointer<QObject> root;
    QPointer<QQuickWindow> window;
    bool mobile = false;
    Phase phase = Phase::Startup;
    bool done = false;
    bool failed = false;
    QString reason;
    // 0 not ready, 1 ready (GUI thread), 2 synchronized after ready, 3 that frame swapped (render
    // thread). A swap counts only for a frame whose sync started after the GUI thread saw "ready":
    // the GUI thread is blocked during sync, so that frame shows the ready state.
    std::atomic_int frame{0};
};

struct State {
    QMutex mutex;
    bool installed = false;
    QString outPath;
    QString shotDir;
    int watchdogSeconds = 0;
    QtMessageHandler previous = nullptr;
    std::vector<Record> records;
    std::vector<Expectation> expectations;
    std::vector<std::unique_ptr<Target>> targets;
    Phase processPhase = Phase::Startup;
    QPointer<QTimer> poll;
    QPointer<QTimer> watchdog;
};

State &state()
{
    static State s;
    return s;
}

QString severityName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return QStringLiteral("debug");
    case QtInfoMsg: return QStringLiteral("info");
    case QtWarningMsg: return QStringLiteral("warning");
    case QtCriticalMsg: return QStringLiteral("critical");
    case QtFatalMsg: return QStringLiteral("fatal");
    }
    return {};
}

bool serious(QtMsgType type)
{
    return type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg;
}

// Caller holds the mutex. A record belongs to the target whose file raised it (Name.qml or
// Name_Preview.qml), or to the only target; otherwise to the process.
void attribute(State &s, Record &r)
{
    if (r.target.isEmpty()) {
        QString stem = QUrl(r.url).fileName().section(QLatin1Char('.'), 0, 0);
        if (stem.endsWith(QLatin1String("_Preview")))
            stem.chop(8);
        for (const auto &t : s.targets) {
            if (!stem.isEmpty() && t->name == stem)
                r.target = t->name;
        }
        if (r.target.isEmpty() && s.targets.size() == 1)
            r.target = s.targets.front()->name;
    }
    r.phase = s.processPhase;
    for (const auto &t : s.targets) {
        if (t->name == r.target)
            r.phase = t->phase;
    }
}

void record(Record r)
{
    State &s = state();
    const QMutexLocker lock(&s.mutex);
    attribute(s, r);
    s.records.push_back(std::move(r));
}

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    // Messages QML raises without going through QQmlEngine::warnings (no engine at hand, or Qt
    // Quick itself), and console.error/console.assert. console.warn/log stay ordinary app logging.
    static const QRegularExpression qmlDiagnostic(QStringLiteral(
        R"(\.qml:\d+|Binding loop|TypeError|ReferenceError|SyntaxError|RangeError|Cannot assign|)"
        R"(Unable to assign|is not a type|Required property|is not defined|Insufficient arguments|)"
        R"(Cannot read property|Cannot call method)"));
    static const QRegularExpression location(QStringLiteral(R"((\S+\.qml):(\d+)(?::(\d+))?)"));
    const char *category = context.category ? context.category : "";
    const bool console = qstrcmp(category, "js") == 0 || qstrcmp(category, "qml") == 0;
    if (serious(type) && (console ? type != QtWarningMsg : qmlDiagnostic.match(message).hasMatch())) {
        Record r{.source = QStringLiteral("message"), .severity = severityName(type), .message = message};
        if (const QRegularExpressionMatch m = location.match(message); m.hasMatch()) {
            r.url = m.captured(1);
            r.line = m.captured(2).toInt();
            r.column = m.captured(3).toInt();
        } else if (context.file && QByteArrayView(context.file).endsWith(".qml")) {
            r.url = QString::fromUtf8(context.file);
            r.line = context.line;
        }
        record(std::move(r));
    }
    // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): install() sets it; Qt never returns a null previous handler
    state().previous(type, context, message);
}

void setPhase(Target &t, Phase phase)
{
    const QMutexLocker lock(&state().mutex);
    t.phase = phase;
}

void collectLoaders(QQuickItem *item, QStringList &loading, QStringList &failed)
{
    if (item->inherits("QQuickLoader")) {
        // QQuickLoader::Status is Null, Ready, Loading, Error.
        const int status = item->property("status").toInt();
        if (status == 2 || status == 3) {
            const QQmlContext *context = qmlContext(item);
            const QString source = item->property("source").toUrl().toString();
            (status == 2 ? loading : failed)
                .append(QStringLiteral("Loader %1 in %2")
                            .arg(source.isEmpty() ? QStringLiteral("(sourceComponent)") : source,
                                 context ? context->baseUrl().toString() : QStringLiteral("?")));
        }
    }
    const QList<QQuickItem *> children = item->childItems();
    for (QQuickItem *child : children)
        collectLoaders(child, loading, failed);
}

void failTarget(Target &t, const QString &reason)
{
    State &s = state();
    {
        const QMutexLocker lock(&s.mutex);
        t.done = true;
        t.failed = true;
        t.reason = reason;
    }
    record({.source = QStringLiteral("harness"), .severity = QStringLiteral("critical"), .message = reason,
            .target = t.name});
    if (!s.shotDir.isEmpty() && t.window && t.kind == Kind::Preview) {
        const QString path = s.shotDir + QLatin1Char('/') + t.name + QStringLiteral(".failure.png");
        if (!t.window->grabWindow().save(path))
            std::fprintf(stderr, "qml check: could not write %s\n", qUtf8Printable(path));
    }
}

bool isActive(const Target &t)
{
    if (t.kind == Kind::Preview)
        return t.root->property("fixtureActive").toBool();
    return t.window->isVisible() && t.root->property("mobile").toBool() == t.mobile
           && t.root->property("host").value<QObject *>() == t.window.data();
}

void readExpectations(const Target &t)
{
    const QJsonArray entries =
        QJsonDocument::fromJson(t.root->property("expectedDiagnostics").toString().toUtf8()).array();
    State &s = state();
    const QMutexLocker lock(&s.mutex);
    for (const QJsonValue &v : entries) {
        const QJsonObject o = v.toObject();
        s.expectations.push_back({t.name, o.value(QStringLiteral("message")).toString(),
                                  o.value(QStringLiteral("count")).toInt(1)});
    }
}

void advance(Target &t)
{
    if (t.done || t.phase == Phase::Startup)
        return;
    if (!t.window || !t.root)
        return failTarget(t, QStringLiteral("window destroyed in phase %1").arg(phaseName(t.phase)));
    if (t.kind == Kind::Preview) {
        const QString error = t.root->property("errorText").toString();
        if (!error.isEmpty())
            return failTarget(t, error);
    }
    if (t.phase == Phase::Created && isActive(t)) {
        if (t.kind == Kind::Preview)
            readExpectations(t);
        setPhase(t, Phase::Active);
    }
    if (t.phase == Phase::Active && (t.kind == Kind::Shell || t.root->property("fixtureReady").toBool())) {
        QStringList loading, failed;
        collectLoaders(t.window->contentItem(), loading, failed);
        if (!failed.isEmpty())
            return failTarget(t, QStringLiteral("Loader error: ") + failed.join(QStringLiteral("; ")));
        if (loading.isEmpty()) {
            setPhase(t, Phase::Ready);
            t.frame.store(1);
            t.window->update();
        }
    }
    if (t.phase == Phase::Ready && t.frame.load() == 3) {
        setPhase(t, Phase::Presented);
        if (t.kind == Kind::Preview)
            QMetaObject::invokeMethod(t.root.data(), "present");
        else
            t.window->close();
        return;
    }
    if (t.phase == Phase::Presented) {
        const bool finished = t.kind == Kind::Preview ? t.root->property("finished").toBool()
                                                      : !t.window->isVisible();
        if (finished) {
            setPhase(t, Phase::Teardown);
            const QMutexLocker lock(&state().mutex);
            t.done = true;
        }
    }
}

void tick()
{
    State &s = state();
    for (const auto &t : s.targets)
        advance(*t);
    if (s.targets.empty())
        return;
    bool anyFailed = false;
    for (const auto &t : s.targets) {
        if (!t->done)
            return;
        anyFailed = anyFailed || t->failed;
    }
    s.poll->stop();
    s.watchdog->stop();
    {
        const QMutexLocker lock(&s.mutex);
        s.processPhase = Phase::Teardown;
    }
    QCoreApplication::exit(anyFailed ? 1 : 0);
}

void watchdogFired()
{
    State &s = state();
    if (s.targets.empty())
        record({.source = QStringLiteral("harness"), .severity = QStringLiteral("critical"),
                .message = QStringLiteral("watchdog: no QML root was created after %1 s").arg(s.watchdogSeconds)});
    for (const auto &t : s.targets) {
        if (t->done)
            continue;
        QString detail;
        if (t->phase == Phase::Active && t->window) {
            QStringList loading, failed;
            collectLoaders(t->window->contentItem(), loading, failed);
            detail = loading.isEmpty() ? QStringLiteral(" (fixture not ready)")
                                       : QStringLiteral(" (still loading: %1)").arg(loading.join(QStringLiteral("; ")));
        }
        failTarget(*t, QStringLiteral("watchdog: stuck in phase %1 after %2 s%3")
                           .arg(phaseName(t->phase)).arg(s.watchdogSeconds).arg(detail));
    }
    s.poll->stop();
    QCoreApplication::exit(1);
}

void attach(int index, Kind kind, QObject *root, QQuickWindow *window)
{
    Target &t = *state().targets[std::size_t(index)];
    t.kind = kind;
    t.root = root;
    t.window = window;
    setPhase(t, Phase::Created);
    Target *target = &t;
    QObject::connect(window, &QQuickWindow::afterSynchronizing, window, [target] {
        int ready = 1;
        target->frame.compare_exchange_strong(ready, 2);
    }, Qt::DirectConnection);
    QObject::connect(window, &QQuickWindow::frameSwapped, window, [target] {
        int synced = 2;
        target->frame.compare_exchange_strong(synced, 3);
    }, Qt::DirectConnection);
    // Connected, Qt Quick reports the error instead of aborting with qFatal.
    QObject::connect(window, &QQuickWindow::sceneGraphError, window,
                     [target](QQuickWindow::SceneGraphError, const QString &message) {
        record({.source = QStringLiteral("scene-graph"), .severity = QStringLiteral("critical"),
                .message = message, .target = target->name});
        failTarget(*target, QStringLiteral("scene graph error: ") + message);
    }, Qt::QueuedConnection);
}

} // namespace

void install(const QString &outPath, const QString &failureShotDir, int watchdogSeconds)
{
    State &s = state();
    s.outPath = outPath;
    s.shotDir = failureShotDir;
    s.watchdogSeconds = watchdogSeconds;
    s.previous = qInstallMessageHandler(messageHandler);
    s.installed = true;
    s.poll = new QTimer(QCoreApplication::instance());
    s.poll->setInterval(50);
    QObject::connect(s.poll, &QTimer::timeout, s.poll, &tick);
    s.poll->start();
    s.watchdog = new QTimer(QCoreApplication::instance());
    s.watchdog->setSingleShot(true);
    QObject::connect(s.watchdog, &QTimer::timeout, s.watchdog, &watchdogFired);
    s.watchdog->start(watchdogSeconds * 1000);
}

void watchEngine(QQmlApplicationEngine *engine)
{
    engine->setOutputWarningsToStandardError(false);
    QObject::connect(engine, &QQmlEngine::warnings, engine, [](const QList<QQmlError> &errors) {
        for (const QQmlError &e : errors) {
            if (serious(e.messageType())) {
                record({.source = QStringLiteral("qml-engine"), .severity = severityName(e.messageType()),
                        .message = e.description(), .url = e.url().toString(), .line = e.line(),
                        .column = e.column()});
            }
            const QByteArray file = e.url().toString().toUtf8();
            const QMessageLogContext context(file.constData(), e.line(), nullptr, "qml");
            // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): install() ran before this connection
            state().previous(e.messageType(), context, e.toString());
        }
    });
    QObject::connect(engine, &QQmlApplicationEngine::objectCreationFailed, engine, [](const QUrl &url) {
        record({.source = QStringLiteral("object-creation"), .severity = QStringLiteral("critical"),
                .message = QStringLiteral("could not create ") + url.toString(), .url = url.toString()});
    });
}

int addTarget(const QString &name)
{
    State &s = state();
    const QMutexLocker lock(&s.mutex);
    auto target = std::make_unique<Target>();
    target->name = name;
    s.targets.push_back(std::move(target));
    return int(s.targets.size()) - 1;
}

void watchPreview(int target, QObject *host)
{
    auto *window = qobject_cast<QQuickWindow *>(host);
    if (!window)
        return fail(target, QStringLiteral("PreviewHost was not created"));
    attach(target, Kind::Preview, host, window);
}

void watchShell(int target, QObject *shell, QQuickWindow *window, bool mobile)
{
    if (!shell || !window)
        return fail(target, shell ? QStringLiteral("Shell.qml built no window") : QStringLiteral("Shell.qml was not created"));
    state().targets[std::size_t(target)]->mobile = mobile;
    attach(target, Kind::Shell, shell, window);
}

void fail(int target, const QString &reason)
{
    failTarget(*state().targets[std::size_t(target)], reason);
}

int finish(int exitCode)
{
    State &s = state();
    if (!s.installed)
        return exitCode;
    qInstallMessageHandler(s.previous);
    s.installed = false;
    s.processPhase = Phase::Exit;

    std::vector<Record> mismatches;
    for (const Expectation &e : s.expectations) {
        std::vector<Record *> hits;
        for (Record &r : s.records) {
            if (!r.expected && r.source != QLatin1String("harness") && (r.target == e.target || r.target.isEmpty())
                && !e.message.isEmpty() && r.message.contains(e.message))
                hits.push_back(&r);
        }
        if (int(hits.size()) == e.count && !e.message.isEmpty()) {
            for (Record *r : hits)
                r->expected = true;
        } else {
            mismatches.push_back({.source = QStringLiteral("harness"), .severity = QStringLiteral("critical"),
                                  .message = QStringLiteral("expected %1 diagnostic(s) containing \"%2\", got %3")
                                                 .arg(QString::number(e.count), e.message, QString::number(hits.size())),
                                  .target = e.target, .phase = Phase::Exit});
        }
    }
    s.records.insert(s.records.end(), mismatches.begin(), mismatches.end());

    int unexpected = 0;
    for (const Record &r : s.records)
        unexpected += r.expected ? 0 : 1;
    bool targetFailed = false;
    for (const auto &t : s.targets)
        targetFailed = targetFailed || t->failed || !t->done;
    int result = exitCode != 0 ? exitCode : (unexpected > 0 || targetFailed) ? 1 : 0;

    if (!s.outPath.isEmpty()) {
        QFile out(s.outPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            std::fprintf(stderr, "qml check: cannot write %s\n", qUtf8Printable(s.outPath));
            return result != 0 ? result : 1;
        }
        const auto line = [&out](const QJsonObject &o) {
            out.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        };
        for (const Record &r : s.records) {
            line({{"kind", "diagnostic"}, {"source", r.source}, {"severity", r.severity}, {"message", r.message},
                  {"url", r.url}, {"line", r.line}, {"column", r.column}, {"target", r.target},
                  {"phase", phaseName(r.phase)}, {"expected", r.expected}});
        }
        for (const auto &t : s.targets) {
            line({{"kind", "target"}, {"target", t->name}, {"phase", phaseName(t->phase)},
                  {"status", t->failed ? "failed" : t->done ? "passed" : "incomplete"}, {"reason", t->reason}});
        }
        line({{"kind", "complete"}, {"exitCode", result}, {"unexpected", unexpected}});
    }
    std::fprintf(stderr, "qml check: %d unexpected diagnostic(s), exit %d\n", unexpected, result);
    return result;
}

} // namespace drift::qmlcheck

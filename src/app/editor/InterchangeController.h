#pragma once

#include "core/interchange/InterchangeReport.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class AppController;

namespace drift {
class Project;

// One row of the format table: names and gaps are translated.
struct InterchangeFormatInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QStringList extensions MEMBER extensions FINAL)
    Q_PROPERTY(bool canImport MEMBER canImport FINAL)
    Q_PROPERTY(bool canExport MEMBER canExport FINAL)
    Q_PROPERTY(QString stability MEMBER stability FINAL)
    Q_PROPERTY(QStringList knownGaps MEMBER knownGaps FINAL)
public:
    QString id;
    QString name;
    QStringList extensions;
    bool canImport = false;
    bool canExport = false;
    QString stability;
    QStringList knownGaps;
    bool operator==(const InterchangeFormatInfo &) const = default;
};

struct InterchangeIssueInfo
{
    Q_GADGET
    Q_PROPERTY(QString severity MEMBER severity FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
    Q_PROPERTY(QString itemName MEMBER itemName FINAL)
    Q_PROPERTY(qint64 at MEMBER at FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QString severity;
    QString category;
    QString message;
    QString itemName;
    qint64 at = -1;
    int count = 1;
    bool operator==(const InterchangeIssueInfo &) const = default;
};

// The result of one dry run (an analysed import or an export preview). `analysed` is false
// until a file has been analysed; the other fields then keep their defaults.
struct InterchangeAnalysis
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString fileName MEMBER fileName FINAL)
    Q_PROPERTY(QString formatId MEMBER formatId FINAL)
    Q_PROPERTY(QString formatName MEMBER formatName FINAL)
    Q_PROPERTY(QString stability MEMBER stability FINAL)
    Q_PROPERTY(int tracks MEMBER tracks FINAL)
    Q_PROPERTY(int clips MEMBER clips FINAL)
    Q_PROPERTY(int sequences MEMBER sequences FINAL)
    Q_PROPERTY(int assets MEMBER assets FINAL)
    Q_PROPERTY(int missingAssets MEMBER missingAssets FINAL)
    Q_PROPERTY(bool isTemplate MEMBER isTemplate FINAL)
    Q_PROPERTY(QList<drift::InterchangeIssueInfo> issues MEMBER issues FINAL)
    Q_PROPERTY(bool analysed MEMBER analysed FINAL)
public:
    bool ok = false;
    QString error;
    QString path;
    QString fileName;
    QString formatId;
    QString formatName;
    QString stability;
    int tracks = 0;
    int clips = 0;
    int sequences = 0;
    int assets = 0;
    int missingAssets = 0;
    bool isTemplate = false;
    QList<InterchangeIssueInfo> issues;
    bool analysed = false;
    bool operator==(const InterchangeAnalysis &) const = default;
};
}

// File > Import/Export: dry-run analysis of one picked file, import of the analysed result, and
// export with a preview of what is lost. Reached from QML as EditorState.interchange.
class InterchangeController : public QObject
{
    friend class AppController;

    Q_OBJECT

    // One row per format and direction. Names and gaps are translated; formatsChanged fires when
    // the UI language changes.
    Q_PROPERTY(QList<drift::InterchangeFormatInfo> formats READ formats NOTIFY formatsChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    // Empty until a file has been analysed.
    Q_PROPERTY(drift::InterchangeAnalysis analysis READ analysis NOTIFY analysisChanged FINAL)

public:
    explicit InterchangeController(AppController *app, QObject *parent = nullptr);

    QList<drift::InterchangeFormatInfo> formats() const;
    bool busy() const { return m_busy; }
    drift::InterchangeAnalysis analysis() const { return m_analysis; }

    Q_INVOKABLE void analyze(const QUrl &url);
    Q_INVOKABLE void importAnalyzed();
    Q_INVOKABLE drift::InterchangeAnalysis analyzeExport(const QString &formatId);
    Q_INVOKABLE void exportTo(const QString &formatId, const QUrl &url);
    Q_INVOKABLE void clear();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void formatsChanged();
    void busyChanged();
    void analysisChanged();
    void importFinished(bool ok);

private:
    struct Analysis;

    void setBusy(bool busy);
    void applyAnalysis(int generation, const std::shared_ptr<Analysis> &result);
    void startImport();
    void importTemplate();

    AppController *m_app = nullptr;
    bool m_busy = false;
    bool m_importAfterAnalysis = false;
    bool m_importing = false;
    int m_generation = 0;
    drift::InterchangeAnalysis m_analysis;
    std::shared_ptr<drift::Project> m_project;
    drift::interchange::InterchangeReport m_report;
    QString m_path;
    QString m_formatId;
    QDateTime m_mtime;
    bool m_isTemplate = false;
};

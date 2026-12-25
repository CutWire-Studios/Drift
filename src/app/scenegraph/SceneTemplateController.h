#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QtCore/qobjectdefs.h>
#include <QtQml/qqmlregistration.h>

class AppController;

// One card of the 3D scenes gallery.
struct SceneTemplateView
{
    Q_GADGET
    QML_VALUE_TYPE(sceneTemplateView)
    QML_STRUCTURED_VALUE
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    // An id of SceneTemplateController::categories.
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString keywords MEMBER keywords FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
    // The labels of what the clip's inspector will show, separated by commas.
    Q_PROPERTY(QString parameters MEMBER parameters FINAL)
    Q_PROPERTY(bool library MEMBER library FINAL)
public:
    QString id;
    QString label;
    QString description;
    QString category;
    QString keywords;
    QString thumbnail;
    QString parameters;
    bool library = false;
    bool operator==(const SceneTemplateView &) const = default;
};

struct SceneTemplateCategoryView
{
    Q_GADGET
    QML_VALUE_TYPE(sceneTemplateCategoryView)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const SceneTemplateCategoryView &) const = default;
};

// The 3D scenes gallery, reached from QML as SceneTemplates. A card adds its scene at the playhead, or,
// between beginReplace() and its end, puts it in the clip that was selected then.
class SceneTemplateController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One instance, owned by main()")

    Q_PROPERTY(QList<SceneTemplateView> templates READ templates NOTIFY templatesChanged FINAL)
    Q_PROPERTY(QList<SceneTemplateCategoryView> categories READ categories NOTIFY templatesChanged FINAL)
    Q_PROPERTY(bool libraryEmpty READ libraryEmpty NOTIFY templatesChanged FINAL)
    // Empty unless a clip is waiting for another scene.
    Q_PROPERTY(QString replaceClipId READ replaceClipId NOTIFY replaceChanged FINAL)
    Q_PROPERTY(QString replaceClipName READ replaceClipName NOTIFY replaceChanged FINAL)

public:
    explicit SceneTemplateController(AppController *app, QObject *parent = nullptr);

    QList<SceneTemplateView> templates() const { return m_templates; }
    QList<SceneTemplateCategoryView> categories() const { return m_categories; }
    bool libraryEmpty() const;
    QString replaceClipId() const { return m_replaceClipId; }
    QString replaceClipName() const { return m_replaceClipName; }

    // Reads the installed templates and the library again. The gallery does it when it opens.
    Q_INVOKABLE void refresh();
    // Adds the scene, or replaces the waiting clip's. False when it failed, which the user has been told.
    Q_INVOKABLE bool use(const QString &templateId);
    // For the selected 3D scene clip; false when there is none.
    Q_INVOKABLE bool beginReplace();
    Q_INVOKABLE void cancelReplace();

signals:
    void templatesChanged();
    void replaceChanged();

private:
    // Ends the wait when its clip is gone, and follows its name.
    void followClip();

    AppController *m_app = nullptr;
    QList<SceneTemplateView> m_templates;
    QList<SceneTemplateCategoryView> m_categories;
    QString m_replaceClipId;
    QString m_replaceClipName;
};

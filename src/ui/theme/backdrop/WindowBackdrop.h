#pragma once

#include <QColor>
#include <QObject>
#include <QQuickWindow>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// Process-wide window translucency and native backdrop (Mica, Acrylic, vibrancy,
// compositor blur). The singleton QML binds to is shared().
//
// The alpha channel is a process decision: QSurfaceFormat and
// QQuickWindow::setDefaultAlphaBuffer() only affect windows created afterwards.
// translucentWindows is the persisted preference; translucencyActive reports
// whether this process actually created its windows with an alpha buffer.
class WindowBackdrop : public QObject // NOLINT(cppcoreguidelines-virtual-class-destructor): QObject deletes it through its public virtual destructor
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool translucentWindows READ translucentWindows WRITE setTranslucentWindows NOTIFY translucentWindowsChanged FINAL)
    Q_PROPERTY(bool translucencyActive READ translucencyActive CONSTANT FINAL)
    Q_PROPERTY(bool restartRequired READ restartRequired NOTIFY restartRequiredChanged FINAL)
    Q_PROPERTY(QString backdrop READ backdrop NOTIFY backdropChanged FINAL)
    Q_PROPERTY(QStringList supportedBackdrops READ supportedBackdrops CONSTANT FINAL)

public:
    static WindowBackdrop *shared();
    static WindowBackdrop *create(QQmlEngine *, QJSEngine *);

    // Desktop only, and only when QSettings Theme/translucentWindows is true.
    // Safe before QApplication; does not create the singleton. main() uses the
    // result to set the default surface format before any window exists.
    static bool startupWantsAlphaBuffer();
    // Records whether this process created windows with an alpha channel.
    // main() calls it once, before the singleton exists. Tests may call it
    // again to exercise backdrop resolution; QML treats the property as constant.
    static void noteProcessTranslucency(bool active);

    // Publishes the default QSurfaceFormat (and QQuickWindow's default alpha buffer) the
    // engine needs, with an alpha plane when startupWantsAlphaBuffer(), then records it with
    // noteProcessTranslucency. main() calls it once, before QApplication creates any window.
    static void applyStartupSurfaceFormat();

    bool translucentWindows() const { return m_translucentWindows; }
    void setTranslucentWindows(bool enabled);

    bool translucencyActive() const;
    bool restartRequired() const { return m_restartRequired; }
    QString backdrop() const { return m_backdrop; }
    QStringList supportedBackdrops() const { return m_supported; }

    // Straight-alpha window color. When this process has no alpha buffer the
    // token's alpha is forced to 1 so a translucent theme does not clear the
    // window to black. When it does, ThemeManager.window.backgroundOpacity
    // (passed in so the QML binding subscribes to it) scales that alpha.
    // An already-matching color is returned unchanged.
    Q_INVOKABLE QColor windowBackground(const QColor &token, qreal backgroundOpacity) const;

    // Applies the current backdrop and keeps it updated across theme changes
    // and later shows. Safe to call more than once; a null window is ignored.
    Q_INVOKABLE void attach(QQuickWindow *window);

signals:
    void translucentWindowsChanged();
    void restartRequiredChanged();
    void backdropChanged();

private:
    explicit WindowBackdrop(QObject *parent = nullptr);
    ~WindowBackdrop() override;

    void refreshBackdrop();
    void reapplyAll();
    void applyTo(QQuickWindow *window);
    QString resolveBackdrop() const;
    bool themeVariantIsDark() const;

    bool m_translucentWindows = false;
    bool m_startupTranslucent = false;
    bool m_restartRequired = false;
    QString m_backdrop = QStringLiteral("none");
    QStringList m_supported;
    class WindowList;
    WindowList *m_windows = nullptr;
};

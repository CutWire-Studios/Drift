#pragma once

#include "engine/audio/dsp/ParametricEq.h"
#include "ui/manip/DragSession.h"

#include <QList>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QTimer>

#include <array>
#include <vector>

class AppController;
class EqualizerController;

namespace drift {

// One band's dot, at plot px, and what it says in words. `off` is a band that changes nothing.
struct EqDot
{
    Q_GADGET
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    Q_PROPERTY(bool hot MEMBER hot FINAL)
    Q_PROPERTY(bool off MEMBER off FINAL)
public:
    double x = 0.0;
    double y = 0.0;
    bool selected = false;
    bool hot = false;
    bool off = false;
    bool operator==(const EqDot &) const = default;
};

// A stretch of the frequency axis in plain words, in plot px.
struct EqRegion
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString hint MEMBER hint FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
public:
    QString label;
    QString hint;
    double x = 0.0;
    double width = 0.0;
    bool operator==(const EqRegion &) const = default;
};

} // namespace drift

// One equaliser effect as a curve to drag: the values of its bands at the playhead, where each one
// sits on a log frequency axis (20 Hz to 20 kHz, +-18 dB), hit-testing, the edits, and the sound of
// the clip while it plays. EqCurveItem draws from it; QML only forwards the pointer.
//
// Every edit goes through the clip property calls the sliders use, so keyframes, Record keyframes
// and undo behave alike, and a drag runs in EditorState.drag as one undo step.
class EqCurveModel : public QObject
{
    Q_OBJECT

    Q_PROPERTY(EqualizerController *equalizer READ equalizer WRITE setEqualizer NOTIFY targetChanged FINAL)
    Q_PROPERTY(int track MEMBER m_track NOTIFY targetChanged FINAL)
    Q_PROPERTY(int clip MEMBER m_clip NOTIFY targetChanged FINAL)
    Q_PROPERTY(int effectIndex MEMBER m_effectIndex NOTIFY targetChanged FINAL)
    Q_PROPERTY(QRectF plot READ plot WRITE setPlot NOTIFY plotChanged FINAL)
    Q_PROPERTY(QList<drift::EqDot> dots READ dots NOTIFY changed FINAL)
    Q_PROPERTY(QList<drift::EqRegion> regions READ regions NOTIFY plotChanged FINAL)
    Q_PROPERTY(int selected READ selected NOTIFY changed FINAL)
    Q_PROPERTY(bool dragging READ dragging NOTIFY changed FINAL)
    Q_PROPERTY(bool hovering READ hovering NOTIFY changed FINAL)
    // The selected band: its name, and its values with units.
    Q_PROPERTY(QString bandName READ bandName NOTIFY changed FINAL)
    Q_PROPERTY(QString bandValues READ bandValues NOTIFY changed FINAL)
    // Values would be keyed at a moving playhead, so they hold still while playing.
    Q_PROPERTY(bool locked READ locked NOTIFY changed FINAL)
    // What the last helper did to this equaliser; "" when nothing, or it was undone.
    Q_PROPERTY(QString message READ message NOTIFY changed FINAL)
    // Set while the editor can be seen and the project plays. Off, the audio thread does nothing.
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged FINAL)

public:
    explicit EqCurveModel(QObject *parent = nullptr);
    ~EqCurveModel() override;

    static constexpr double kMouseReachPx = 14.0;
    static constexpr double kTouchReachPx = 24.0;

    EqualizerController *equalizer() const;
    void setEqualizer(EqualizerController *equalizer);
    QRectF plot() const { return m_plot; }
    void setPlot(const QRectF &plot);
    QList<drift::EqDot> dots() const;
    QList<drift::EqRegion> regions() const;
    int selected() const { return m_selected; }
    bool dragging() const { return m_dragging; }
    bool hovering() const { return m_hot >= 0; }
    QString bandName() const;
    QString bandValues() const;
    bool locked() const;
    QString message() const;
    bool listening() const { return m_listening; }
    void setListening(bool on);

    const drift::EqSettings &settings() const { return m_settings; }
    // 0..1 for -90..-10 dB, evenly spread over the frequency axis. Empty when nothing is playing.
    const std::vector<float> &spectrum() const { return m_spectrum; }

    double xOfHz(double hz) const;
    double hzOfX(double x) const;
    double yOfDb(double db) const;
    double dbOfY(double y) const;

    // `device` is a DragSession.Device and `modifiers` the event's Qt::KeyboardModifiers. press is
    // false away from every dot, which leaves the event to the page behind.
    Q_INVOKABLE bool press(const QPointF &px, int device);
    // Shift holds the drag to one axis.
    Q_INVOKABLE void move(const QPointF &px, int modifiers);
    Q_INVOKABLE void release();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void hover(const QPointF &px);
    Q_INVOKABLE void clearHover();
    // Puts the band under the pointer, or the selected one, back to its defaults.
    Q_INVOKABLE void resetAt(const QPointF &px, int device);
    Q_INVOKABLE void resetSelected();
    // Narrows or widens the band under the pointer; false when there is none.
    Q_INVOKABLE bool wheel(const QPointF &px, double angleDelta);
    Q_INVOKABLE void pinchBegin();
    Q_INVOKABLE void pinch(double scale);
    Q_INVOKABLE void pinchEnd();
    // Keyboard, for the selected band: a twelfth of an octave and half a decibel a step, four times
    // that with `coarse`.
    Q_INVOKABLE void nudge(int stepsX, int stepsY, bool coarse);
    Q_INVOKABLE void nudgeFocus(int steps);
    Q_INVOKABLE void selectNext(int step);

signals:
    void targetChanged();
    void plotChanged();
    void changed();
    void listeningChanged();
    void spectrumChanged();

private:
    enum class Value { Frequency, Gain, Q };

    AppController *app() const;
    void reload();
    int dotAt(const QPointF &px, double reach) const;
    double dotDb(int band) const;
    double read(const char *key, double fallback) const;
    void write(int band, Value what, double value);
    void writeWidth(double q);
    bool begin();
    void dropDrag();
    void listen();

    QPointer<EqualizerController> m_equalizer;
    int m_track = -1;
    int m_clip = -1;
    int m_effectIndex = -1;
    QRectF m_plot{0, 0, 100, 100};
    drift::EqSettings m_settings;
    bool m_valid = false;
    std::array<bool, drift::kEqBandCount> m_keyed{};
    bool m_anyKeyed = false;
    int m_selected = 2;
    int m_hot = -1;

    bool m_pressed = false;
    bool m_dragging = false; // moved far enough to be an edit
    bool m_pinching = false;
    int m_device = 0;
    QPointF m_pressPx;
    drift::EqBandSettings m_pressBand;

    bool m_listening = false;
    QTimer m_listenTimer;
    std::vector<float> m_spectrum;
};

#pragma once

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>

#include <functional>
#include <QIODevice>
#include <QMediaDevices>
#include <QList>
#include <QObject>
#include <QString>
#include <QtCore/qobjectdefs.h>
#include <memory>
#include <vector>

class QThread;

#include "engine/encode/writers/AudioFileWriter.h"
#include "core/base/Time.h"

namespace drift {

// A capture device for the microphone pickers.
struct MicrophoneDevice
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool isDefault MEMBER isDefault FINAL)
public:
    QString id;
    QString name;
    bool isDefault = false;
    bool operator==(const MicrophoneDevice &) const = default;
};

class AudioRecorder : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool isRecording READ isRecording NOTIFY recordingStateChanged)
    Q_PROPERTY(bool isPaused READ isPaused NOTIFY pausedChanged)
    Q_PROPERTY(int recordingTrackIndex READ recordingTrackIndex NOTIFY recordingStateChanged)
    Q_PROPERTY(float audioLevel READ audioLevel NOTIFY audioLevelChanged)
    Q_PROPERTY(float gain READ gain WRITE setGain NOTIFY gainChanged)
    Q_PROPERTY(double recordedSeconds READ recordedSeconds NOTIFY recordedSecondsChanged)
    Q_PROPERTY(int livePeakCount READ livePeakCount NOTIFY livePeaksChanged)
    Q_PROPERTY(QList<drift::MicrophoneDevice> availableDevices READ availableDevices NOTIFY availableDevicesChanged FINAL)
    Q_PROPERTY(QString currentDeviceName READ currentDeviceName NOTIFY currentDeviceChanged)

public:
    explicit AudioRecorder(QObject *parent = nullptr);
    ~AudioRecorder() override;

    bool isRecording() const { return m_recording; }
    bool isPaused() const { return m_paused; }
    int recordingTrackIndex() const { return m_recordingTrackIndex; }
    float audioLevel() const { return m_audioLevel; }
    float gain() const { return m_gain; }
    void setGain(float gain);
    double recordedSeconds() const { return m_recordedSeconds; }
    int livePeakCount() const { return static_cast<int>(m_livePeaks.size()); }
    Q_INVOKABLE QList<float> livePeakColumns(double first, double count, int columns) const;
    QList<MicrophoneDevice> availableDevices() const;
    QString currentDeviceName() const;

    // Granted: returns true. Undetermined: asks the user, then runs onGranted or onDenied and returns false.
    // Denied: runs onDenied and returns false.
    static bool ensureMicrophonePermission(QObject *context, std::function<void()> onGranted,
                                           std::function<void()> onDenied);

    Q_INVOKABLE void selectDevice(const QString &id);
    Q_INVOKABLE bool startRecording(int trackIndex, const QString &outputPath, QString *errorOut = nullptr);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE QString stopRecording(drift::TimeUs *recordedDurationUsOut = nullptr);
    Q_INVOKABLE void cancelRecording();

signals:
    void recordingStateChanged();
    void pausedChanged(bool paused);
    void gainChanged(float gain);
    void audioLevelChanged(float level);
    void recordedSecondsChanged(double seconds);
    void livePeaksChanged();
    void availableDevicesChanged();
    void currentDeviceChanged();
    void recordingError(const QString &error);

private slots:
    void onDevicesChanged();

private:
    class Worker;

    static QAudioFormat negotiateFormat(const QAudioDevice &device);
    void applyLiveUpdate(int session, qint64 frames, float peak, const std::vector<float> &peaks);

    QMediaDevices *m_mediaDevices = nullptr;
    QAudioDevice m_selectedDevice;
    QThread *m_thread = nullptr;
    Worker *m_worker = nullptr;
    int m_session = 0;

    bool m_recording = false;
    bool m_paused = false;
    int m_recordingTrackIndex = -1;
    QString m_outputPath;
    float m_audioLevel = 0.0f;
    float m_gain = 1.0f;
    double m_recordedSeconds = 0.0;
    int m_sampleRate = 48000;

    std::vector<float> m_livePeaks;
};

} // namespace drift

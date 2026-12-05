#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QImage>

#include "capture.h"

// Where the app looks for cameras and keeps what it makes. The tests point
// these at temporary directories.
struct Places {
    QString devices = QStringLiteral("/dev");
    QString photos;
    QString videos;
    QString ffmpeg = QStringLiteral("ffmpeg");
};

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList cameras READ cameras CONSTANT)
    Q_PROPERTY(int camera READ camera NOTIFY cameraChanged)
    Q_PROPERTY(bool front READ front NOTIFY cameraChanged)
    Q_PROPERTY(bool videoMode READ videoMode NOTIFY videoModeChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(int recordedSeconds READ recordedSeconds NOTIFY recordedSecondsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString problemDetail READ problemDetail NOTIFY problemChanged)
    Q_PROPERTY(QString lastFile READ lastFile NOTIFY lastFileChanged)
    Q_PROPERTY(int exposureBias READ exposureBias NOTIFY controlsChanged)
    Q_PROPERTY(bool autoFocus READ autoFocus NOTIFY controlsChanged)
    Q_PROPERTY(int focusPosition READ focusPosition NOTIFY controlsChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY controlsChanged)

public:
    explicit Backend(const Places &places = Places(), QObject *parent = nullptr);
    ~Backend() override;

    // Starts the camera; the window calls it once it is up.
    Q_INVOKABLE void start();
    // The preview has drawn the picture it was sent, and can take the next.
    void previewShown() { m_capture.consumed(); }

    QStringList cameras() const;
    int camera() const { return m_camera; }
    bool front() const;
    bool videoMode() const { return m_videoMode; }
    bool recording() const { return m_recorder != nullptr; }
    int recordedSeconds() const { return m_recordedSeconds; }
    bool busy() const { return m_busy; }
    // "" when all is well, else "nocamera", "camera", or "recorder"; the
    // window words it, so it follows a language switch.
    QString problem() const { return m_problem; }
    QString problemDetail() const { return m_problemDetail; }
    QString lastFile() const { return m_lastFile; }
    // 0 to 12, in thirds of a stop around 6.
    int exposureBias() const { return m_exposureBias; }
    bool autoFocus() const { return m_autoFocus; }
    int focusPosition() const { return m_focusPosition; }
    bool locked() const { return m_locked; }

    // The main action: a photo, or starting and stopping a recording.
    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void selectCamera(int index);
    // The next camera, back around to the first.
    Q_INVOKABLE void nextCamera();
    // From a rear camera to the front one and back.
    Q_INVOKABLE void flip();
    Q_INVOKABLE void setVideoMode(bool video);
    Q_INVOKABLE void setExposureBias(int step);
    Q_INVOKABLE void setAutoFocus(bool automatic);
    Q_INVOKABLE void setFocusPosition(int position);
    Q_INVOKABLE void refocus();
    Q_INVOKABLE void setLocked(bool locked);
    Q_INVOKABLE void openLast();

    // The ffmpeg command line that encodes raw NV12 frames from its standard
    // input into file, turned upright, and mirrored like the preview when
    // asked.
    static QStringList recorderArguments(const QSize &size, int rotation, bool mirror, const QString &file);
    static QString stampedName(const QString &prefix, const QString &suffix, const QDateTime &when);

signals:
    void preview(const QImage &image);
    void cameraChanged();
    void videoModeChanged();
    void recordingChanged();
    void recordedSecondsChanged();
    void busyChanged();
    void problemChanged();
    void lastFileChanged();
    void controlsChanged();

private:
    void restart();
    void onRaw(const RawFrame &frame);
    void startRecording();
    void stopRecording();
    void setProblem(const QString &problem, const QString &detail = QString());
    void applyControls();
    QSize previewSize() const;

    Places m_places;
    QList<CameraInfo> m_cameras;
    Capture m_capture;
    bool m_started = false;
    int m_camera = 0;
    bool m_videoMode = false;
    bool m_busy = false;
    QString m_problem;
    QString m_problemDetail;
    QString m_lastFile;
    int m_exposureBias = 6;
    bool m_autoFocus = true;
    int m_focusPosition = 128;
    bool m_locked = false;

    QProcess *m_recorder = nullptr;
    QString m_recordingFile;
    QElapsedTimer m_recordingClock;
    QTimer m_recordingTick;
    int m_recordedSeconds = 0;
};

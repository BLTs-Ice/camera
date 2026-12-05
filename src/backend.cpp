#include "backend.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QStandardPaths>
#include <QUrl>

#include <linux/videodev2.h>
#include <memory>

Backend::Backend(const Places &places, QObject *parent) : QObject(parent), m_places(places) {
    if (m_places.photos.isEmpty())
        m_places.photos = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/Omacam";
    if (m_places.videos.isEmpty())
        m_places.videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/Omacam";

    m_cameras = findCameras(m_places.devices);
    if (m_cameras.isEmpty())
        m_problem = "nocamera";

    qRegisterMetaType<RawFrame>();
    connect(&m_capture, &Capture::preview, this, &Backend::preview);
    connect(&m_capture, &Capture::raw, this, &Backend::onRaw);
    connect(&m_capture, &Capture::photoSaved, this, [this](const QString &file) {
        m_lastFile = file;
        emit lastFileChanged();
        m_busy = false;
        emit busyChanged();
    });
    connect(&m_capture, &Capture::failed, this, [this](const QString &message) {
        if (m_busy) {
            m_busy = false;
            emit busyChanged();
        }
        stopRecording();
        setProblem("camera", message);
    });

    m_recordingTick.setInterval(250);
    connect(&m_recordingTick, &QTimer::timeout, this, [this] {
        const int seconds = int(m_recordingClock.elapsed() / 1000);
        if (seconds != m_recordedSeconds) {
            m_recordedSeconds = seconds;
            emit recordedSecondsChanged();
        }
    });
}

Backend::~Backend() {
    // A recording still running when the app goes is finished, not cut off:
    // ffmpeg writes the file's index once its input ends.
    QProcess *recorder = m_recorder;
    stopRecording();
    m_capture.stop();
    if (recorder && recorder->state() != QProcess::NotRunning)
        recorder->waitForFinished(10000);
}

void Backend::start() {
    if (m_started)
        return;
    m_started = true;
    restart();
}

QStringList Backend::cameras() const {
    QStringList names;
    for (const CameraInfo &camera : m_cameras)
        names << camera.name;
    return names;
}

bool Backend::front() const {
    return m_camera < m_cameras.size() && m_cameras[m_camera].front;
}

QSize Backend::previewSize() const {
    // Video is recorded at the preview's size; a photo's preview has the
    // photo's 4:3 shape.
    return m_videoMode ? QSize(1920, 1080) : QSize(1024, 768);
}

void Backend::restart() {
    if (m_cameras.isEmpty() || !m_started)
        return;
    stopRecording();
    m_capture.stop();
    setProblem(QString());
    m_capture.begin(m_cameras[m_camera], previewSize());
    applyControls();
}

void Backend::onRaw(const RawFrame &frame) {
    if (!m_recorder || m_recorder->state() != QProcess::Running)
        return;
    // A recorder that falls two frames behind skips one; it stamps frames by
    // arrival, so the video keeps its pace.
    const qint64 width = frame.size.width();
    const qint64 height = frame.size.height();
    if (m_recorder->bytesToWrite() > width * height * 3)
        return;
    // ffmpeg takes the lines packed, without the padding the camera's can carry.
    if (frame.stride == width) {
        m_recorder->write(frame.data.constData(), width * height * 3 / 2);
    } else {
        for (qint64 line = 0; line < height * 3 / 2; ++line)
            m_recorder->write(frame.data.constData() + frame.stride * line, width);
    }
}

void Backend::primaryAction() {
    if (m_cameras.isEmpty() || !m_problem.isEmpty() || m_busy)
        return;
    if (m_videoMode) {
        if (m_recorder)
            stopRecording();
        else
            startRecording();
        return;
    }
    if (!QDir().mkpath(m_places.photos)) {
        setProblem("recorder", m_places.photos);
        return;
    }
    m_busy = true;
    emit busyChanged();
    m_capture.takePhoto(m_places.photos + "/" + stampedName("IMG", "jpg", QDateTime::currentDateTime()));
}

QString Backend::stampedName(const QString &prefix, const QString &suffix, const QDateTime &when) {
    return QString("%1_%2.%3").arg(prefix, when.toString("yyyyMMdd_HHmmss"), suffix);
}

QStringList Backend::recorderArguments(const QSize &size, int rotation, bool mirror, const QString &file) {
    QStringList arguments{"-hide_banner", "-loglevel", "error", "-y",
        "-f", "rawvideo", "-pixel_format", "nv12",
        "-video_size", QString("%1x%2").arg(size.width()).arg(size.height()),
        // Frames are stamped as they arrive, so a dropped one doesn't speed
        // the video up.
        "-use_wallclock_as_timestamps", "1"};
    // The turn is written into the file rather than done to every frame,
    // which the phone's processor has no time for. ffmpeg counts it
    // counter-clockwise.
    if (rotation)
        arguments << "-display_rotation" << QString::number(-rotation);
    arguments << "-i" << "pipe:0";
    // The mirror is done to the frames as stored, before the player turns
    // them: left to right on screen is top to bottom in a frame that lies
    // on its side.
    if (mirror)
        arguments << "-vf" << ((rotation == 90 || rotation == 270) ? "vflip" : "hflip");
    arguments
              // The fastest preset is what the phone can encode as it records;
              // the rate cap keeps a noisy indoor scene from filling the disk.
              << "-c:v" << "libx264" << "-preset" << "ultrafast" << "-crf" << "25"
              << "-maxrate" << "12M" << "-bufsize" << "24M"
              << "-pix_fmt" << "yuv420p" << "-movflags" << "+faststart" << file;
    return arguments;
}

void Backend::startRecording() {
    if (!QDir().mkpath(m_places.videos)) {
        setProblem("recorder", m_places.videos);
        return;
    }
    m_recordingFile = m_places.videos + "/" + stampedName("VID", "mp4", QDateTime::currentDateTime());
    m_recorder = new QProcess(this);
    m_recorder->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(m_recorder, &QProcess::errorOccurred, this, [this, recorder = m_recorder](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && recorder == m_recorder) {
            stopRecording();
            setProblem("recorder", m_places.ffmpeg);
        }
    });
    m_recorder->start(m_places.ffmpeg, recorderArguments(previewSize(), m_cameras[m_camera].rotation, m_cameras[m_camera].front, m_recordingFile));
    m_recordedSeconds = 0;
    emit recordedSecondsChanged();
    m_recordingClock.start();
    m_recordingTick.start();
    m_capture.setRecording(true);
    emit recordingChanged();
}

void Backend::stopRecording() {
    if (!m_recorder)
        return;
    QProcess *recorder = m_recorder;
    const QString file = m_recordingFile;
    m_recorder = nullptr;
    m_capture.setRecording(false);
    m_recordingTick.stop();
    emit recordingChanged();
    // ffmpeg finishes the file once its input ends, which can outlast the
    // window: the app stays alive until it has.
    auto alive = std::make_shared<QEventLoopLocker>();
    connect(recorder, &QProcess::finished, this, [this, recorder, file, alive](int code, QProcess::ExitStatus status) {
        recorder->deleteLater();
        if (status == QProcess::NormalExit && code == 0 && QFile::exists(file)) {
            m_lastFile = file;
            emit lastFileChanged();
        } else if (m_problem.isEmpty()) {
            setProblem("recorder", file);
        }
    });
    if (recorder->state() == QProcess::NotRunning)
        recorder->deleteLater();
    else
        recorder->closeWriteChannel();
}

void Backend::selectCamera(int index) {
    if (index < 0 || index >= m_cameras.size() || index == m_camera || m_busy)
        return;
    m_camera = index;
    // Each camera has its own controls, and starts from its defaults.
    m_exposureBias = 6;
    m_autoFocus = true;
    m_locked = false;
    emit cameraChanged();
    emit controlsChanged();
    restart();
}

void Backend::nextCamera() {
    if (!m_cameras.isEmpty())
        selectCamera((m_camera + 1) % m_cameras.size());
}

void Backend::flip() {
    for (int i = 0; i < m_cameras.size(); ++i) {
        if (m_cameras[i].front != front()) {
            selectCamera(i);
            return;
        }
    }
}

void Backend::setVideoMode(bool video) {
    if (video == m_videoMode || m_busy)
        return;
    stopRecording();
    m_videoMode = video;
    emit videoModeChanged();
    restart();
}

void Backend::applyControls() {
    if (m_cameras.isEmpty())
        return;
    const QString &path = m_cameras[m_camera].path;
    setControl(path, V4L2_CID_AUTO_EXPOSURE_BIAS, m_exposureBias);
    setControl(path, V4L2_CID_FOCUS_AUTO, m_autoFocus);
    if (!m_autoFocus)
        setControl(path, V4L2_CID_FOCUS_ABSOLUTE, m_focusPosition);
    setControl(path, V4L2_CID_3A_LOCK, m_locked ? V4L2_LOCK_EXPOSURE | V4L2_LOCK_WHITE_BALANCE | V4L2_LOCK_FOCUS : 0);
}

void Backend::setExposureBias(int step) {
    step = qBound(0, step, 12);
    if (step == m_exposureBias)
        return;
    m_exposureBias = step;
    emit controlsChanged();
    applyControls();
}

void Backend::setAutoFocus(bool automatic) {
    if (automatic == m_autoFocus)
        return;
    m_autoFocus = automatic;
    if (!automatic && !m_cameras.isEmpty()) {
        // Manual focus starts from where the lens is.
        qint32 position = m_focusPosition;
        if (getControl(m_cameras[m_camera].path, V4L2_CID_FOCUS_ABSOLUTE, &position))
            m_focusPosition = position;
    }
    emit controlsChanged();
    applyControls();
}

void Backend::setFocusPosition(int position) {
    position = qBound(0, position, 255);
    if (position == m_focusPosition && !m_autoFocus)
        return;
    m_focusPosition = position;
    m_autoFocus = false;
    emit controlsChanged();
    applyControls();
}

void Backend::refocus() {
    if (!m_autoFocus || m_locked) {
        m_autoFocus = true;
        m_locked = false;
        emit controlsChanged();
        applyControls();
    }
    if (!m_cameras.isEmpty())
        setControl(m_cameras[m_camera].path, V4L2_CID_AUTO_FOCUS_START, 1);
}

void Backend::setLocked(bool locked) {
    if (locked == m_locked)
        return;
    m_locked = locked;
    emit controlsChanged();
    applyControls();
}

void Backend::openLast() {
    if (!m_lastFile.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastFile));
}

void Backend::setProblem(const QString &problem, const QString &detail) {
    if (problem == m_problem && detail == m_problemDetail)
        return;
    m_problem = problem;
    m_problemDetail = detail;
    emit problemChanged();
}

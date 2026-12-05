#pragma once

#include <QMutex>
#include <QSize>
#include <QString>
#include <QThread>
#include <QByteArray>
#include <QImage>

#include <atomic>

// What a V4L2 capture device says about itself, read once at start.
struct CameraInfo {
    QString path;
    QString name;
    bool front = false;
    // Degrees the picture has to turn clockwise to stand upright when the
    // device is held upright.
    int rotation = 0;
    QSize largest;
};

// One NV12 picture as the camera gave it: the luma lines, then the
// interleaved chroma lines at half height, each line stride bytes long.
struct RawFrame {
    QByteArray data;
    QSize size;
    int stride = 0;
};
Q_DECLARE_METATYPE(RawFrame)

// Turns NV12 into a picture, upright: rotation is the clockwise turn in
// degrees (0, 90, 180, 270), mirror flips it left to right afterwards, and
// shrink takes every nth pixel each way, for a preview that costs less.
QImage toImage(const uchar *data, const QSize &size, int stride, int rotation, bool mirror, int shrink);

// The cameras under devDir, in device order. Devices that can't capture NV12
// are left out.
QList<CameraInfo> findCameras(const QString &devDir);

// Sets one V4L2 control on a device, through its own file descriptor, so it
// works while the capture thread streams from the same device.
bool setControl(const QString &path, quint32 id, qint32 value);
bool getControl(const QString &path, quint32 id, qint32 *value);

// Streams NV12 frames from one camera on its own thread. A photo stops the
// preview, takes one frame at the sensor's full size, and starts it again.
class Capture : public QThread {
    Q_OBJECT

public:
    explicit Capture(QObject *parent = nullptr) : QThread(parent) {}
    ~Capture() override { stop(); }

    void begin(const CameraInfo &camera, const QSize &preview);
    void stop();
    void takePhoto(const QString &file);
    // While set, every frame is also sent raw, for the recorder.
    void setRecording(bool recording) { m_recording = recording; }
    // The receiver says when it is done with a frame; until then no further
    // frame is sent, so a slow window drops frames rather than queueing them.
    void consumed() { m_pending = false; }

signals:
    void preview(const QImage &image);
    void raw(const RawFrame &frame);
    void photoSaved(const QString &file);
    void failed(const QString &message);

protected:
    void run() override;

private:
    struct Stream;
    bool open(Stream &stream, const QSize &size, QString *error);
    void close(Stream &stream);
    // Waits for the next frame; false on a timeout or an error.
    bool next(Stream &stream, RawFrame *out, QString *error);

    CameraInfo m_camera;
    QSize m_preview;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_pending{false};
    std::atomic<bool> m_recording{false};
    QMutex m_mutex;
    QString m_photoFile;
};

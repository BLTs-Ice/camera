#include "capture.h"

#include <QDir>
#include <QImage>
#include <QImageWriter>
#include <QSaveFile>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace {

int xioctl(int fd, unsigned long request, void *arg) {
    int result;
    do {
        result = ioctl(fd, request, arg);
    } while (result == -1 && errno == EINTR);
    return result;
}

QString errnoText(const char *what) {
    return QString("%1: %2").arg(QString::fromLatin1(what), QString::fromLocal8Bit(strerror(errno)));
}

} // namespace

QImage toImage(const uchar *data, const QSize &size, int stride, int rotation, bool mirror, int shrink) {
    shrink = qMax(1, shrink);
    const int width = size.width() / shrink;
    const int height = size.height() / shrink;
    const bool sideways = rotation == 90 || rotation == 270;
    QImage image(sideways ? QSize(height, width) : QSize(width, height), QImage::Format_RGB32);
    if (image.isNull() || width <= 0 || height <= 0)
        return QImage();
    const uchar *chroma = data + size_t(stride) * size.height();
    const int outWidth = image.width();
    const int outHeight = image.height();
    QRgb *pixels = reinterpret_cast<QRgb *>(image.bits());
    const qsizetype outStride = image.bytesPerLine() / qsizetype(sizeof(QRgb));
    // Where a source pixel lands, as a start and a step per source column,
    // so the inner loop has no branches for the turn or the mirror.
    for (int y = 0; y < height; ++y) {
        const int sy = y * shrink;
        const uchar *luma = data + size_t(stride) * sy;
        const uchar *uv = chroma + size_t(stride) * (sy / 2);
        qsizetype at;
        qsizetype step;
        switch (rotation) {
        case 90: // (x, y) lands at (height - 1 - y, x)
            at = mirror ? y : (outWidth - 1 - y);
            step = outStride;
            break;
        case 180:
            at = qsizetype(outHeight - 1 - y) * outStride + (mirror ? 0 : outWidth - 1);
            step = mirror ? 1 : -1;
            break;
        case 270: // (x, y) lands at (y, width - 1 - x)
            at = qsizetype(outHeight - 1) * outStride + (mirror ? (outWidth - 1 - y) : y);
            step = -outStride;
            break;
        default:
            at = qsizetype(y) * outStride + (mirror ? outWidth - 1 : 0);
            step = mirror ? -1 : 1;
            break;
        }
        QRgb *to = pixels + at;
        for (int x = 0; x < width; ++x, to += step) {
            const int sx = x * shrink;
            // Full-range BT.601, in 8.8 fixed point.
            const int luminance = luma[sx] << 8;
            const int u = uv[sx & ~1] - 128;
            const int v = uv[(sx & ~1) + 1] - 128;
            const int red = (luminance + 359 * v) >> 8;
            const int green = (luminance - 88 * u - 183 * v) >> 8;
            const int blue = (luminance + 454 * u) >> 8;
            *to = qRgb(qBound(0, red, 255), qBound(0, green, 255), qBound(0, blue, 255));
        }
    }
    return image;
}

QList<CameraInfo> findCameras(const QString &devDir) {
    QList<CameraInfo> cameras;
    const QStringList names = QDir(devDir).entryList({"video*"}, QDir::System | QDir::Files, QDir::Name);
    for (const QString &name : names) {
        const QString path = QDir(devDir).filePath(name);
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability cap{};
        bool usable = xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0
            && (cap.device_caps & V4L2_CAP_VIDEO_CAPTURE) && (cap.device_caps & V4L2_CAP_STREAMING);
        CameraInfo info;
        info.path = path;
        info.name = QString::fromUtf8(reinterpret_cast<const char *>(cap.card));
        if (usable) {
            // The largest NV12 size is the photo size.
            for (quint32 i = 0;; ++i) {
                v4l2_frmsizeenum size{};
                size.index = i;
                size.pixel_format = V4L2_PIX_FMT_NV12;
                if (xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &size) != 0)
                    break;
                if (size.type != V4L2_FRMSIZE_TYPE_DISCRETE)
                    continue;
                const QSize found(size.discrete.width, size.discrete.height);
                if (found.width() * found.height() > info.largest.width() * info.largest.height())
                    info.largest = found;
            }
            usable = info.largest.isValid();
        }
        if (usable) {
            v4l2_control control{};
            control.id = V4L2_CID_CAMERA_ORIENTATION;
            if (xioctl(fd, VIDIOC_G_CTRL, &control) == 0)
                info.front = control.value == V4L2_CAMERA_ORIENTATION_FRONT;
            control.id = V4L2_CID_CAMERA_SENSOR_ROTATION;
            if (xioctl(fd, VIDIOC_G_CTRL, &control) == 0)
                info.rotation = (360 - control.value % 360) % 360;
            cameras << info;
        }
        ::close(fd);
    }
    return cameras;
}

bool setControl(const QString &path, quint32 id, qint32 value) {
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    v4l2_control control{};
    control.id = id;
    control.value = value;
    const bool ok = xioctl(fd, VIDIOC_S_CTRL, &control) == 0;
    ::close(fd);
    return ok;
}

bool getControl(const QString &path, quint32 id, qint32 *value) {
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    v4l2_control control{};
    control.id = id;
    const bool ok = xioctl(fd, VIDIOC_G_CTRL, &control) == 0;
    if (ok)
        *value = control.value;
    ::close(fd);
    return ok;
}

struct Capture::Stream {
    int fd = -1;
    QSize size;
    int stride = 0;
    struct Buffer {
        void *start = nullptr;
        size_t length = 0;
    };
    QList<Buffer> buffers;
    bool streaming = false;
};

void Capture::begin(const CameraInfo &camera, const QSize &preview) {
    stop();
    m_camera = camera;
    m_preview = preview;
    m_stop = false;
    m_pending = false;
    start();
}

void Capture::stop() {
    m_stop = true;
    wait();
}

void Capture::takePhoto(const QString &file) {
    QMutexLocker lock(&m_mutex);
    m_photoFile = file;
}

bool Capture::open(Stream &stream, const QSize &size, QString *error) {
    stream.fd = ::open(m_camera.path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (stream.fd < 0) {
        *error = errnoText("open");
        return false;
    }
    v4l2_format format{};
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    format.fmt.pix.width = size.width();
    format.fmt.pix.height = size.height();
    format.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
    format.fmt.pix.field = V4L2_FIELD_NONE;
    if (xioctl(stream.fd, VIDIOC_S_FMT, &format) != 0 || format.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12) {
        *error = errnoText("VIDIOC_S_FMT");
        return false;
    }
    stream.size = QSize(format.fmt.pix.width, format.fmt.pix.height);
    stream.stride = format.fmt.pix.bytesperline ? int(format.fmt.pix.bytesperline) : stream.size.width();

    v4l2_requestbuffers request{};
    request.count = 4;
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    request.memory = V4L2_MEMORY_MMAP;
    if (xioctl(stream.fd, VIDIOC_REQBUFS, &request) != 0 || request.count < 2) {
        *error = errnoText("VIDIOC_REQBUFS");
        return false;
    }
    for (quint32 i = 0; i < request.count; ++i) {
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = i;
        if (xioctl(stream.fd, VIDIOC_QUERYBUF, &buffer) != 0) {
            *error = errnoText("VIDIOC_QUERYBUF");
            return false;
        }
        void *start = mmap(nullptr, buffer.length, PROT_READ, MAP_SHARED, stream.fd, buffer.m.offset);
        if (start == MAP_FAILED) {
            *error = errnoText("mmap");
            return false;
        }
        stream.buffers << Stream::Buffer{start, buffer.length};
        if (xioctl(stream.fd, VIDIOC_QBUF, &buffer) != 0) {
            *error = errnoText("VIDIOC_QBUF");
            return false;
        }
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(stream.fd, VIDIOC_STREAMON, &type) != 0) {
        *error = errnoText("VIDIOC_STREAMON");
        return false;
    }
    stream.streaming = true;
    return true;
}

void Capture::close(Stream &stream) {
    if (stream.fd >= 0 && stream.streaming) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(stream.fd, VIDIOC_STREAMOFF, &type);
    }
    for (const Stream::Buffer &buffer : std::as_const(stream.buffers))
        munmap(buffer.start, buffer.length);
    if (stream.fd >= 0)
        ::close(stream.fd);
    stream = Stream();
}

bool Capture::next(Stream &stream, RawFrame *out, QString *error) {
    pollfd waiting{stream.fd, POLLIN, 0};
    const int ready = poll(&waiting, 1, 250);
    if (ready == 0)
        return false;
    if (ready < 0) {
        if (errno != EINTR)
            *error = errnoText("poll");
        return false;
    }
    v4l2_buffer buffer{};
    buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buffer.memory = V4L2_MEMORY_MMAP;
    if (xioctl(stream.fd, VIDIOC_DQBUF, &buffer) != 0) {
        if (errno != EAGAIN)
            *error = errnoText("VIDIOC_DQBUF");
        return false;
    }
    bool ok = false;
    const size_t needed = size_t(stream.stride) * stream.size.height() * 3 / 2;
    if (!(buffer.flags & V4L2_BUF_FLAG_ERROR) && buffer.index < quint32(stream.buffers.size())
        && needed <= stream.buffers[buffer.index].length) {
        // Copied out, so the buffer can go straight back to the driver.
        out->data = QByteArray(static_cast<const char *>(stream.buffers[buffer.index].start), qsizetype(needed));
        out->size = stream.size;
        out->stride = stream.stride;
        ok = true;
    }
    if (xioctl(stream.fd, VIDIOC_QBUF, &buffer) != 0) {
        *error = errnoText("VIDIOC_QBUF");
        return false;
    }
    return ok;
}

void Capture::run() {
    Stream stream;
    QString error;
    if (!open(stream, m_preview, &error)) {
        close(stream);
        emit failed(error);
        return;
    }
    int silent = 0;
    while (!m_stop) {
        QString photoFile;
        {
            QMutexLocker lock(&m_mutex);
            photoFile.swap(m_photoFile);
        }
        if (!photoFile.isEmpty()) {
            // The sensor's full size needs its own stream: stop the preview,
            // let exposure settle over a few frames, keep one, and go back.
            close(stream);
            RawFrame still;
            bool got = false;
            if (open(stream, m_camera.largest, &error)) {
                int seen = 0;
                for (int tries = 0; tries < 80 && !m_stop && seen < 8; ++tries) {
                    if (next(stream, &still, &error)) {
                        ++seen;
                        got = true;
                    } else if (!error.isEmpty()) {
                        break;
                    }
                }
            }
            close(stream);
            if (got) {
                // A front camera's photo is kept as the preview showed it,
                // mirrored, so what was framed is what is saved.
                const QImage image = toImage(reinterpret_cast<const uchar *>(still.data.constData()), still.size,
                                             still.stride, m_camera.rotation, m_camera.front, 1);
                // Written beside the target and renamed, so a photo is never
                // left half written.
                QSaveFile file(photoFile);
                file.setDirectWriteFallback(false);
                QImageWriter writer(&file, "jpeg");
                writer.setQuality(92);
                if (!image.isNull() && file.open(QIODevice::WriteOnly) && writer.write(image) && file.commit())
                    emit photoSaved(photoFile);
                else
                    emit failed(file.error() != QFileDevice::NoError ? file.errorString() : writer.errorString());
            } else {
                emit failed(error.isEmpty() ? QStringLiteral("no frame") : error);
            }
            error.clear();
            if (m_stop)
                break;
            if (!open(stream, m_preview, &error)) {
                close(stream);
                emit failed(error);
                return;
            }
            silent = 0;
            continue;
        }
        RawFrame frame;
        if (next(stream, &frame, &error)) {
            silent = 0;
            if (m_recording)
                emit raw(frame);
            // The preview is converted here, off the window's thread, and
            // at half size when the frames are large: the phone draws
            // without a GPU.
            if (!m_pending.exchange(true)) {
                const int shrink = frame.size.width() > 1280 ? 2 : 1;
                emit preview(toImage(reinterpret_cast<const uchar *>(frame.data.constData()), frame.size,
                                     frame.stride, m_camera.rotation, m_camera.front, shrink));
            }
        } else if (!error.isEmpty()) {
            emit failed(error);
            break;
        } else if (++silent > 20) {
            // Five seconds without a frame: the camera has stopped answering.
            emit failed(QStringLiteral("timeout"));
            break;
        }
    }
    close(stream);
}

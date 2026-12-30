#include "SizeTrial.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QQuickImageProvider>
#include <QTemporaryDir>
#include <mpv/client.h>
#include <vector>
#include "CutSaver.h"
#include "HdrTone.h"

namespace {

constexpr double Length = 2, Look = 1.2; // seconds written, and which of them is looked at: the encoder has settled by then
constexpr int Patience = 30000;          // ms for one step; a slow disk or a sleeping one

using Options = CutSaver::Options;
using Stopped = std::shared_ptr<std::atomic_bool>;

class Provider : public QQuickImageProvider
{
public:
    explicit Provider(SizeTrial *trial) : QQuickImageProvider(QQuickImageProvider::Image), m_trial(trial) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = m_trial->image(id.section('/', 0, 0));
        if (size) *size = image.size();
        return image;
    }

private:
    SizeTrial *m_trial;
};

// One hidden mpv and one file, on this thread.
class Player
{
public:
    Player(const QString &file, const Options &options, const Stopped &stopped) : m_stopped(stopped), m_mpv(mpv_create())
    {
        if (!m_mpv) return;
        for (const char *off : {"sid", "sub-auto", "audio-file-auto", "ytdl", "load-scripts", "input-default-bindings", "hwdec"}) mpv_set_option_string(m_mpv, off, "no");
        mpv_set_option_string(m_mpv, "idle", "yes");
        for (const auto &[name, value] : options) mpv_set_option_string(m_mpv, name, value.constData());
        const QByteArray path = file.toUtf8();
        const char *load[] = {"loadfile", path.constData(), nullptr};
        m_open = mpv_initialize(m_mpv) >= 0 && mpv_command_async(m_mpv, 0, load) >= 0;
    }
    ~Player() { if (m_mpv) mpv_terminate_destroy(m_mpv); }
    Player(const Player &) = delete;
    Player &operator=(const Player &) = delete;

    bool wait(mpv_event_id wanted) // false: it failed, took too long or is not wanted any more
    {
        QElapsedTimer time;
        time.start();
        while (m_open && !*m_stopped && time.elapsed() < Patience) {
            const mpv_event *e = mpv_wait_event(m_mpv, 0.05);
            if (e->event_id == MPV_EVENT_END_FILE) {
                const auto *end = static_cast<mpv_event_end_file *>(e->data);
                return wanted == MPV_EVENT_END_FILE && end->reason == MPV_END_FILE_REASON_EOF;
            }
            if (e->event_id == wanted) return true;
            if (e->event_id == MPV_EVENT_SHUTDOWN) return false;
        }
        return false;
    }
    double number(const char *name) const
    {
        double value = 0;
        mpv_get_property(m_mpv, name, MPV_FORMAT_DOUBLE, &value);
        return value;
    }
    mpv_handle *handle() const { return m_mpv; }
    void set(const char *name, const QByteArray &value) { mpv_set_property_string(m_mpv, name, value.constData()); }

    QImage picture() // the middle ninth of it
    {
        const char *command[] = {"screenshot-raw", "video", nullptr};
        mpv_node result;
        if (mpv_command_ret(m_mpv, command, &result) < 0) return {};
        qint64 w = 0, h = 0, stride = 0;
        const mpv_byte_array *data = nullptr;
        for (int i = 0; result.format == MPV_FORMAT_NODE_MAP && i < result.u.list->num; ++i) {
            const QByteArray key = result.u.list->keys[i];
            const mpv_node &v = result.u.list->values[i];
            if (key == "w") w = v.u.int64;
            else if (key == "h") h = v.u.int64;
            else if (key == "stride") stride = v.u.int64;
            else if (key == "data" && v.format == MPV_FORMAT_BYTE_ARRAY) data = v.u.ba;
        }
        QImage image;
        if (data && w > 0 && h > 0 && stride >= w * 4 && qint64(data->size) >= stride * h)
            image = QImage(static_cast<const uchar *>(data->data), int(w), int(h), int(stride), QImage::Format_RGB32)
                        .copy(int(w / 3), int(h / 3), int(w / 3), int(h / 3));
        mpv_free_node_contents(&result);
        return image;
    }

private:
    Stopped m_stopped;
    mpv_handle *m_mpv;
    bool m_open = false;
};

QByteArray seconds(double value) { return QByteArray::number(value, 'f', 3); }

QPair<QImage, QImage> trial(const QString &file, double at, double length, double limit, bool sound, double upright, const Stopped &stopped)
{
    const QTemporaryDir dir;
    const Options still = {{"vo", "null"}, {"ao", "null"}, {"aid", "no"}, {"pause", "yes"}, {"hr-seek", "yes"}};
    const auto with = [](Options options, const Options &more) {
        options.insert(options.end(), more.begin(), more.end());
        return options;
    };
    CutSaver::Picture picture;
    QImage before;
    {
        Player player(file, with(still, {{"start", seconds(at)}}), stopped);
        if (!dir.isValid() || !player.wait(MPV_EVENT_PLAYBACK_RESTART)) return {};
        picture = {player.number("video-params/w"), player.number("video-params/h"), player.number("container-fps"), HdrTone::isHdr(player.handle()), upright};
        const QByteArray slice = CutSaver::slice(picture);
        if (picture.hdr || !slice.isEmpty()) { // as CutSaver writes it, or the two would differ in color or show different parts
            const QByteArray side = QByteArray::number(int(std::min(picture.width, picture.height)) / 2 * 2);
            player.set("vf", !picture.hdr ? "lavfi=[" + slice + ']'
                             : HdrTone::filter(!slice.isEmpty() ? slice + ",scale=w=iw:h=ih" : picture.width >= picture.height ? "scale=w=-2:h=" + side : "scale=w=" + side + ":h=-2"));
            const char *again[] = {"seek", "0", "relative+exact", nullptr}; // the picture is there, without the filter
            mpv_command_async(player.handle(), 0, again);
            if (!player.wait(MPV_EVENT_PLAYBACK_RESTART)) return {};
        }
        before = player.picture();
    }
    const QString small = dir.filePath("trial.mp4");
    const double from = std::max(0.0, at - Look);
    // As the save goes about it (CutSaver::stepDone): too big, and it is written smaller, then by the processor. A busy moment may
    // take more than its share, up to the encoder's own peak.
    const double share = limit * Length / std::max(length, Length) * 1.4;
    bool written = false, hardware = CutSaver::triesCard();
    double squeeze = 1;
    for (int tries = 0; tries < 6 && !*stopped; ++tries) {
        QFile::remove(small);
        {
            Player player(file, with(CutSaver::shrinkOptions(picture, limit, length, sound, squeeze, hardware), {{"o", small.toUtf8()}, {"start", seconds(from)}, {"length", seconds(Length)}, {"aid", "no"}}), stopped);
            written = player.wait(MPV_EVENT_END_FILE);
        } // its end writes the file's index
        const double size = double(QFileInfo(small).size());
        written = written && size > 0;
        if (written && size <= share) break;
        if (!written && !hardware) break;
        if (!written || (hardware && tries >= 2)) {
            hardware = false;
            squeeze = 1;
        } else {
            squeeze *= share / size * 0.92;
        }
    }
    if (!written || before.isNull()) return {};
    Player player(small, with(still, {{"start", seconds(at - from)}}), stopped);
    if (!player.wait(MPV_EVENT_PLAYBACK_RESTART)) return {};
    return {before, player.picture()};
}

} // namespace

SizeTrial::SizeTrial(QObject *parent) : QObject(parent) {}

SizeTrial::~SizeTrial()
{
    if (m_stopped) *m_stopped = true;
    for (QThread *thread : std::as_const(m_threads)) {
        thread->wait();
        delete thread;
    }
}

SizeTrial *SizeTrial::create(QQmlEngine *engine, QJSEngine *)
{
    if (!engine->imageProvider("sizetrial")) engine->addImageProvider("sizetrial", new Provider(s_instance));
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QImage SizeTrial::image(const QString &which) const
{
    QMutexLocker lock(&m_lock);
    return which == "before" ? m_before : m_after;
}

void SizeTrial::setState(const QString &state)
{
    m_state = state;
    emit changed();
}

void SizeTrial::look(const QString &file, double at, double seconds, double limit, bool sound, double upright)
{
    stop();
    const Stopped stopped = m_stopped = std::make_shared<std::atomic_bool>(false);
    auto *thread = QThread::create([this, file, at, seconds, limit, sound, upright, stopped] {
        const auto [before, after] = trial(file, at, seconds, limit, sound, upright, stopped);
        QMetaObject::invokeMethod(this, [this, before, after, stopped] {
            if (*stopped) return;
            {
                QMutexLocker lock(&m_lock);
                m_before = before;
                m_after = after;
            }
            ++m_serial;
            setState(before.isNull() || after.isNull() ? "failed" : "done");
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, this, [this, thread] {
        m_threads.removeOne(thread);
        thread->deleteLater();
    });
    m_threads.append(thread);
    setState("busy");
    thread->start(QThread::LowPriority); // the video goes on playing
}

void SizeTrial::stop()
{
    if (m_stopped) *m_stopped = true;
    if (m_state != "idle") setState("idle");
}

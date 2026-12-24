#include "CutSaver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <mpv/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "Mp4TrackNames.h"

namespace {
constexpr quint64 DumpReply = 1;
constexpr double KeyFrameRoom = 12; // s read before the start, so the key frame before it is in the cache

// 95 s -> "1.35", 3725 s -> "1.02.05": a time in a file name (Windows forbids ':').
QString nameTime(double seconds)
{
    const qint64 s = qint64(std::floor(std::max(0.0, seconds)));
    const QString ms = QString("%1.%2").arg(s / 60 % 60).arg(s % 60, 2, 10, QChar('0'));
    return s >= 3600 ? QString("%1.%2").arg(s / 3600).arg(ms.rightJustified(5, '0')) : ms;
}

const mpv_node *entry(const mpv_node &map, const char *key)
{
    if (map.format != MPV_FORMAT_NODE_MAP) return nullptr;
    for (int i = 0; i < map.u.list->num; ++i)
        if (!strcmp(map.u.list->keys[i], key)) return &map.u.list->values[i];
    return nullptr;
}

double number(const mpv_node &map, const char *key)
{
    const mpv_node *node = entry(map, key);
    return node && node->format == MPV_FORMAT_DOUBLE ? node->u.double_ : 0;
}

bool flag(const mpv_node &map, const char *key)
{
    const mpv_node *node = entry(map, key);
    return node && node->format == MPV_FORMAT_FLAG && node->u.flag;
}
} // namespace

CutSaver::CutSaver(QObject *parent) : QObject(parent) {}

CutSaver::~CutSaver() { cancel(); }

QString CutSaver::outputPath(const QString &file, double start, double end)
{
    const QFileInfo source(file);
    const QString type = source.suffix().toLower();
    const QString suffix = type == "mp4" || type == "m4v" ? ".mp4" : type == "mov" ? ".mov" : ".mkv";
    const QString stem = source.dir().filePath(source.completeBaseName() + ' ' + nameTime(start) + '-' + nameTime(end));
    QString path = stem + suffix;
    for (int n = 2; QFileInfo::exists(path); ++n) path = QString("%1 (%2)%3").arg(stem).arg(n).arg(suffix);
    return path;
}

bool CutSaver::save(const QString &file, double start, double end, int audioTracks)
{
    if (m_state == "saving" || end <= start) return false;
    m_file = file;
    m_start = start;
    m_end = end;
    m_output = outputPath(file, start, end);
    m_error.clear();
    m_progress = 0;
    m_writing = false;
    m_state = "saving";
    m_cache = std::make_unique<QTemporaryDir>();
    m_mpv = mpv_create();
    if (!m_mpv || !m_cache->isValid()) {
        finish("no temporary folder");
        return true;
    }
    // Only a graph selects more than one audio track at once. Nobody hears it: it is there for the cache.
    QByteArray graph;
    if (audioTracks > 1) {
        for (int i = 1; i <= audioTracks; ++i) graph += "[aid" + QByteArray::number(i) + ']';
        graph += "amix=inputs=" + QByteArray::number(audioTracks) + "[ao]";
    }
    const QByteArray from = QByteArray::number(std::max(0.0, start - KeyFrameRoom), 'f', 3),
                     ahead = QByteArray::number(end - start + 2 * KeyFrameRoom, 'f', 0), cacheDir = m_cache->path().toUtf8();
    const std::pair<const char *, const char *> options[] = {
        {"vo", "null"}, {"ao", "null"}, {"pause", "yes"}, {"idle", "yes"}, // idle=no: on a busy PC mpv quit, with nothing to play yet, before loadfile came
        {"hwdec", "no"}, {"start", from.constData()},
        {"cache", "yes"}, {"cache-on-disk", "yes"}, {"demuxer-cache-dir", cacheDir.constData()}, {"cache-secs", ahead.constData()},
        {"demuxer-max-bytes", "1TiB"}, {"demuxer-max-back-bytes", "1TiB"}, // on disk: what is in memory is only the index
        {"lavfi-complex", graph.constData()}, {"aid", audioTracks > 0 ? "auto" : "no"},
        {"sid", "no"}, {"sub-auto", "no"}, {"audio-file-auto", "no"}, {"ytdl", "no"}, {"load-scripts", "no"},
        {"input-default-bindings", "no"}, {"load-stats-overlay", "no"}, {"load-console", "no"},
        {"load-osd-console", "no"}, {"load-auto-profiles", "no"}, {"load-select", "no"}, {"load-positioning", "no"},
        {"load-commands", "no"}};
    for (const auto &[name, value] : options) mpv_set_option_string(m_mpv, name, value);
    if (mpv_initialize(m_mpv) < 0) {
        finish("mpv_initialize failed");
        return true;
    }
    mpv_request_log_messages(m_mpv, "error");
    mpv_observe_property(m_mpv, 0, "demuxer-cache-state", MPV_FORMAT_NODE);
    mpv_set_wakeup_callback(
        m_mpv, [](void *ctx) { QMetaObject::invokeMethod(static_cast<CutSaver *>(ctx), "drainEvents", Qt::QueuedConnection); },
        this);
    const QByteArray path = file.toUtf8();
    const char *load[] = {"loadfile", path.constData(), nullptr};
    mpv_command_async(m_mpv, 0, load);
    emit stateChanged();
    emit progressChanged();
    return true;
}

// The part is read once one cached range holds all of it. Then it is written out.
void CutSaver::cacheGrew(const mpv_node &state)
{
    const mpv_node *ranges = entry(state, "seekable-ranges");
    if (m_writing || !ranges || ranges->format != MPV_FORMAT_NODE_ARRAY) return;
    for (int i = 0; i < ranges->u.list->num; ++i) {
        const mpv_node &range = ranges->u.list->values[i];
        const double from = number(range, "start"), to = number(range, "end");
        if (from > m_start && !flag(state, "bof-cached")) continue;
        const double read = std::clamp((to - m_start) / (m_end - m_start), 0.0, 1.0) * 0.9; // writing is the rest
        if (read > m_progress) {
            m_progress = read;
            emit progressChanged();
        }
        if (to < m_end && !flag(state, "eof-cached")) continue;
        m_writing = true;
        const QByteArray start = QByteArray::number(m_start, 'f', 3), end = QByteArray::number(m_end, 'f', 3),
                         out = QDir::toNativeSeparators(m_output).toUtf8();
        const char *dump[] = {"dump-cache", start.constData(), end.constData(), out.constData(), nullptr};
        mpv_command_async(m_mpv, DumpReply, dump);
        return;
    }
}

void CutSaver::drainEvents()
{
    while (m_mpv) {
        mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) break;
        if (e->event_id == MPV_EVENT_LOG_MESSAGE) {
            m_error = QString::fromUtf8(static_cast<mpv_event_log_message *>(e->data)->text).trimmed(); // the last one
        } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            const auto *p = static_cast<mpv_event_property *>(e->data);
            if (p->format == MPV_FORMAT_NODE) cacheGrew(*static_cast<mpv_node *>(p->data));
        } else if (e->event_id == MPV_EVENT_COMMAND_REPLY && e->reply_userdata == DumpReply) {
            finish(e->error < 0 ? QString::fromUtf8(mpv_error_string(e->error)) : QString());
        } else if (e->event_id == MPV_EVENT_END_FILE) { // before the part was written: it could not be read
            const auto *end = static_cast<mpv_event_end_file *>(e->data);
            finish(QString::fromUtf8(mpv_error_string(end->error < 0 ? end->error : MPV_ERROR_LOADING_FAILED)));
        } else if (e->event_id == MPV_EVENT_SHUTDOWN) {
            finish("mpv ended");
        }
    }
}

void CutSaver::stop()
{
    if (m_mpv) mpv_terminate_destroy(m_mpv);
    m_mpv = nullptr;
    m_cache.reset(); // after mpv let go of its files
}

void CutSaver::finish(const QString &error)
{
    stop();
    QString why = error;
    if (why.isEmpty() && QFileInfo(m_output).size() <= 0) why = m_error.isEmpty() ? "no output" : m_error;
    if (!why.isEmpty()) {
        QFile::remove(m_output);
        m_state = "failed";
        m_error = why;
    } else {
        // The recorder's names ("System sounds", "Microphone") do not go through mpv: without them only Track 1, Track 2.
        const QStringList names = Mp4TrackNames::read(m_file).audio;
        if (!QStringList(names).join(QString()).isEmpty()) Mp4TrackNames::writeAudio(m_output, names);
        m_state = "done";
        m_error.clear();
        m_progress = 1;
    }
    emit progressChanged();
    emit stateChanged();
}

void CutSaver::cancel()
{
    if (m_state != "saving") return;
    stop();
    QFile::remove(m_output);
    m_state = "idle";
    emit stateChanged();
}

void CutSaver::dismiss()
{
    if (m_state == "saving" || m_state == "idle") return;
    m_state = "idle";
    emit stateChanged();
}

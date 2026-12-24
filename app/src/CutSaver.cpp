#include "CutSaver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <mpv/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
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

bool CutSaver::save(const QString &file, const QVariantList &parts, int audioTracks, const QString &mix)
{
    if (m_state == "saving") return false;
    m_parts.clear();
    for (const QVariant &part : parts) {
        const QVariantMap map = part.toMap();
        const double start = map.value("start").toDouble(), end = map.value("end").toDouble();
        if (end > start) m_parts.append({start, end});
    }
    if (m_parts.isEmpty()) return false;
    m_file = file;
    m_audioTracks = audioTracks;
    m_mix = audioTracks > 1 ? mix : QString(); // one track is its own mix
    m_part = 0;
    m_outputs.clear();
    m_error.clear();
    m_progress = 0;
    m_state = "saving";
    startPart();
    emit stateChanged();
    emit progressChanged();
    return true;
}

void CutSaver::startPart()
{
    m_cache = std::make_unique<QTemporaryDir>();
    if (!m_cache->isValid()) return finish("no temporary folder");
    m_outputs.append(outputPath(m_file, m_parts[m_part].first, m_parts[m_part].second));
    run(Step::Read);
}

void CutSaver::run(Step step)
{
    m_step = step;
    m_writing = m_writeFailed = false;
    m_lastLog.clear();
    m_mpv = mpv_create();
    if (!m_mpv) return finish("mpv_create failed");
    const QString suffix = '.' + QFileInfo(m_outputs.last()).suffix();
    const QByteArray part = temporary("part").toUtf8() + suffix.toUtf8(), sound = temporary("mix.m4a").toUtf8(),
                     cacheDir = m_cache->path().toUtf8();
    QByteArray load = part, graph, from = "0", ahead = "1000000", aid = "auto";
    std::vector<std::pair<const char *, QByteArray>> options = {
        {"hwdec", "no"}, {"idle", "yes"}, // idle=no: on a busy PC mpv quit, with nothing to play yet, before loadfile came
        {"sid", "no"}, {"sub-auto", "no"}, {"audio-file-auto", "no"}, {"ytdl", "no"}, {"load-scripts", "no"},
        {"input-default-bindings", "no"}, {"load-stats-overlay", "no"}, {"load-console", "no"},
        {"load-osd-console", "no"}, {"load-auto-profiles", "no"}, {"load-select", "no"}, {"load-positioning", "no"},
        {"load-commands", "no"}};
    switch (step) {
    case Step::Read:
        load = m_file.toUtf8();
        m_target = m_mix.isEmpty() ? m_outputs.last() : QString::fromUtf8(part);
        m_start = m_parts[m_part].first;
        m_end = m_parts[m_part].second;
        from = QByteArray::number(std::max(0.0, m_start - KeyFrameRoom), 'f', 3);
        ahead = QByteArray::number(m_end - m_start + 2 * KeyFrameRoom, 'f', 0);
        // Only a graph selects more than one audio track at once. Nobody hears it: it is there for the cache.
        if (m_audioTracks > 1) {
            for (int i = 1; i <= m_audioTracks; ++i) graph += "[aid" + QByteArray::number(i) + ']';
            graph += "amix=inputs=" + QByteArray::number(m_audioTracks) + "[ao]";
        } else if (m_audioTracks == 0) aid = "no";
        break;
    case Step::Mix:
        m_target = QString::fromUtf8(sound);
        graph = m_mix.toUtf8();
        break;
    case Step::Join: {
        // The part's picture and the mix as one source. mpv counts the part's own audio tracks first.
        const auto quoted = [](const QByteArray &path) { return '%' + QByteArray::number(path.size()) + '%' + path; };
        load = "edl://!no_clip;" + quoted(part) + ";!new_stream;!no_clip;" + quoted(sound);
        m_target = m_outputs.last();
        aid = QByteArray::number(m_audioTracks + 1);
        m_start = 0;
        m_end = m_parts[m_part].second - m_parts[m_part].first + 60; // all of it, the early start too
        break;
    }
    }
    const QByteArray target = QDir::toNativeSeparators(m_target).toUtf8();
    if (step == Step::Mix) {
        options.insert(options.end(), {{"o", target}, {"vid", "no"}, {"oac", "aac"}, {"oacopts", "b=256k"}});
    } else {
        options.insert(options.end(), {{"vo", "null"}, {"ao", "null"}, {"pause", "yes"}, {"start", from}, {"cache", "yes"},
                                       {"cache-on-disk", "yes"}, {"demuxer-cache-dir", cacheDir}, {"cache-secs", ahead},
                                       // on disk: what is in memory is only the index
                                       {"demuxer-max-bytes", "1TiB"}, {"demuxer-max-back-bytes", "1TiB"}, {"aid", aid}});
    }
    options.push_back({"lavfi-complex", graph});
    for (const auto &[name, value] : options) mpv_set_option_string(m_mpv, name, value.constData());
    if (mpv_initialize(m_mpv) < 0) return finish("mpv_initialize failed");
    mpv_request_log_messages(m_mpv, "error");
    if (step != Step::Mix) mpv_observe_property(m_mpv, 0, "demuxer-cache-state", MPV_FORMAT_NODE);
    mpv_set_wakeup_callback(
        m_mpv, [](void *ctx) { QMetaObject::invokeMethod(static_cast<CutSaver *>(ctx), "drainEvents", Qt::QueuedConnection); },
        this);
    const char *command[] = {"loadfile", load.constData(), nullptr};
    mpv_command_async(m_mpv, 0, command);
}

// Reading a part is most of the work; the mix and the join are short.
void CutSaver::setProgress(double ofStep)
{
    const double from = m_step == Step::Read ? 0 : m_step == Step::Mix ? 0.5 : 0.8;
    const double to = m_mix.isEmpty() ? 1 : m_step == Step::Read ? 0.5 : m_step == Step::Mix ? 0.8 : 1;
    const double all = (m_part + from + (to - from) * ofStep) / m_parts.size();
    if (all <= m_progress) return;
    m_progress = all;
    emit progressChanged();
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
        setProgress(std::clamp((to - m_start) / (m_end - m_start), 0.0, 1.0) * 0.9); // writing is the rest
        if (to < m_end && !flag(state, "eof-cached")) continue;
        m_writing = true;
        const QByteArray start = QByteArray::number(m_start, 'f', 3), end = QByteArray::number(m_end, 'f', 3),
                         out = QDir::toNativeSeparators(m_target).toUtf8();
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
            const auto *message = static_cast<mpv_event_log_message *>(e->data);
            m_lastLog = QString::fromUtf8(message->text).trimmed();
            const QByteArray from(message->prefix);
            if (from.contains("recorder") || from.contains("muxer") || from.contains("encode")) m_writeFailed = true;
        } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            const auto *p = static_cast<mpv_event_property *>(e->data);
            if (p->format == MPV_FORMAT_NODE) cacheGrew(*static_cast<mpv_node *>(p->data));
        } else if (e->event_id == MPV_EVENT_COMMAND_REPLY && e->reply_userdata == DumpReply) {
            stepDone(e->error < 0 ? QString::fromUtf8(mpv_error_string(e->error)) : QString());
        } else if (e->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(e->data);
            if (m_step == Step::Mix && end->reason == MPV_END_FILE_REASON_EOF) stepDone({}); // encoded to its end
            else stepDone(QString::fromUtf8(mpv_error_string(end->error < 0 ? end->error : MPV_ERROR_LOADING_FAILED)));
        } else if (e->event_id == MPV_EVENT_SHUTDOWN) {
            stepDone("mpv ended");
        }
    }
}

void CutSaver::stop()
{
    if (m_mpv) mpv_terminate_destroy(m_mpv); // in encode mode this also writes the file's index
    m_mpv = nullptr;
}

void CutSaver::stepDone(const QString &error)
{
    stop();
    QString why = error;
    if (why.isEmpty() && (m_writeFailed || QFileInfo(m_target).size() <= 0)) why = m_lastLog.isEmpty() ? "no output" : m_lastLog;
    if (!why.isEmpty()) return finish(why);
    if (m_step == Step::Read && !m_mix.isEmpty()) return run(Step::Mix);
    if (m_step == Step::Mix) return run(Step::Join);
    if (m_mix.isEmpty()) {
        // The recorder's names ("System sounds", "Microphone") do not go through mpv: without them only Track 1, Track 2.
        const QStringList names = Mp4TrackNames::read(m_file).audio;
        if (!names.join(QString()).isEmpty()) Mp4TrackNames::writeAudio(m_target, names);
    }
    if (++m_part == m_parts.size()) return finish({});
    startPart();
    emit stateChanged(); // outputs
}

void CutSaver::finish(const QString &error)
{
    stop();
    m_cache.reset(); // after mpv let go of its files
    m_error = error;
    if (error.isEmpty()) {
        m_state = "done";
        m_progress = 1;
    } else {
        removeOutputs();
        m_state = "failed";
    }
    emit progressChanged();
    emit stateChanged();
}

void CutSaver::removeOutputs()
{
    for (const QString &output : std::as_const(m_outputs)) QFile::remove(output);
    m_outputs.clear();
}

void CutSaver::cancel()
{
    if (m_state != "saving") return;
    stop();
    m_cache.reset();
    removeOutputs();
    m_state = "idle";
    emit stateChanged();
}

void CutSaver::dismiss()
{
    if (m_state == "saving" || m_state == "idle") return;
    m_state = "idle";
    emit stateChanged();
}

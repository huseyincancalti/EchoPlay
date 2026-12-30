#include "CutSaver.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>
#include <mpv/client.h>
#include <thread>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>
#include "HdrTone.h"
#include "Mp4TrackNames.h"

namespace {
constexpr quint64 DumpReply = 1, SeekReply = 2;
constexpr double KeyFrameRoom = 12; // s read before the start, so the key frame before it is in the cache
constexpr double EndRoom = 0.5;     // s written after the end where an edit list hides them: B-frames are not in time order
const QString TemporaryName = QStringLiteral(".echoplay-cut-");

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

bool endIsReadable(const QString &path)
{
    QFile file(path);
    char last;
    return file.open(QIODevice::ReadOnly) && file.seek(file.size() - 1) && file.read(&last, 1) == 1;
}

// A path in an EDL, whatever signs it has.
QByteArray quoted(const QString &path)
{
    const QByteArray utf8 = path.toUtf8();
    return '%' + QByteArray::number(utf8.size()) + '%' + utf8;
}

double number(mpv_handle *mpv, const char *name)
{
    double value = 0;
    return mpv_get_property(mpv, name, MPV_FORMAT_DOUBLE, &value) < 0 ? 0 : value;
}
} // namespace

CutSaver::CutSaver(QObject *parent) : QObject(parent) { m_reader->saver = this; }

CutSaver::~CutSaver()
{
    {
        const std::lock_guard guard(m_reader->lock);
        m_reader->saver = nullptr;
    }
    cancel();
}

QString CutSaver::typeFor(const QString &file)
{
    const QString type = QFileInfo(file).suffix().toLower();
    return type == "mp4" || type == "m4v" ? ".mp4" : type == "mov" ? ".mov" : ".mkv";
}

QStringList CutSaver::freeNames(const QString &folder, const QStringList &names, const QString &type)
{
    QStringList given;
    for (const QString &wanted : names) {
        const QString name = wanted.trimmed();
        QString free = name;
        for (int n = 2; given.contains(free, Qt::CaseInsensitive) || QFileInfo::exists(QDir(folder).filePath(free + type)); ++n)
            free = QString("%1 (%2)").arg(name).arg(n);
        given.append(free);
    }
    return given;
}

QString CutSaver::nameProblem(const QString &name)
{
    const QString plain = name.trimmed();
    if (plain.isEmpty()) return "empty";
    // Windows' rules everywhere: a clip made on Linux may end up on a Windows disk.
    static const QRegularExpression signs(R"([\\/:*?"<>|\x00-\x1f]|[. ]$|^\.)");
    static const QRegularExpression devices("^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\\..*)?$", QRegularExpression::CaseInsensitiveOption);
    if (signs.match(plain).hasMatch() || devices.match(plain).hasMatch()) return "signs";
#ifdef Q_OS_WIN
    const qsizetype size = plain.size();
#else
    const qsizetype size = plain.toUtf8().size();
#endif
    return size > 240 ? "long" : ""; // of 255, with room for " (12).mp4"
}

QVariantMap CutSaver::folderState(const QString &folder)
{
    // Tried, not asked: Windows' answer about rights is often wrong.
    const bool ok = QFileInfo(folder).isDir() && QTemporaryDir(QDir(folder).filePath(TemporaryName + "XXXXXX")).isValid();
    return {{"ok", ok}, {"free", ok ? double(QStorageInfo(folder).bytesAvailable()) : 0.0}};
}

void CutSaver::lookAt(const QString &folder, const QStringList &names, const QString &type)
{
    if (m_looking.contains(folder)) {
        m_asked[folder] = {names, type};
        return;
    }
    m_looking.append(folder);
    std::thread([reader = m_reader, folder, names, type] {
        QVariantMap state = folderState(folder);
        state["names"] = names;
        state["given"] = state.value("ok").toBool() ? freeNames(folder, names, type) : names;
        const std::lock_guard guard(reader->lock);
        if (!reader->saver) return;
        QMetaObject::invokeMethod(reader->saver, [saver = reader->saver, folder, state] {
            saver->m_looking.removeAll(folder);
            if (saver->m_folders.value(folder).toMap() != state) {
                saver->m_folders[folder] = state;
                emit saver->foldersChanged();
            }
            if (!saver->m_asked.contains(folder)) return;
            const auto [names, type] = saver->m_asked.take(folder);
            saver->lookAt(folder, names, type);
        }, Qt::QueuedConnection);
    }).detach();
}

double CutSaver::fileSize(const QString &file) { return double(QFileInfo(file).size()); }

bool CutSaver::save(const QString &file, const QVariantList &parts, const QVariantMap &options)
{
    if (m_state == "saving") return false;
    m_parts.clear();
    for (const QVariant &part : parts) {
        const QVariantMap map = part.toMap();
        const Part p{map.value("start").toDouble(), map.value("end").toDouble(), map.value("name").toString().trimmed()};
        if (p.end > p.start) m_parts.append(p);
    }
    if (m_parts.isEmpty()) return false;
    m_file = file;
    m_folder = options.value("folder").toString();
    if (m_folder.isEmpty()) m_folder = QFileInfo(file).absolutePath();
    m_type = typeFor(file);
    m_tracks.clear();
    for (const QVariant &id : options.value("tracks").toList()) m_tracks.append(id.toInt());
    std::sort(m_tracks.begin(), m_tracks.end());
    m_mix = m_tracks.isEmpty() ? QString() : options.value("mix").toString();
    m_join = options.value("join").toBool() && m_parts.size() > 1;
    m_between = ".mp4";
    m_limit = canShrink() ? options.value("limit").toDouble() : 0;
    m_upright = options.value("upright", -1).toDouble();
    if (m_limit > 0 && m_tracks.size() > 1 && m_mix.isEmpty()) return false;
    m_part = m_stepsDone = 0;
    const int perClip = m_mix.isEmpty() ? 0 : 2;
    m_steps = int(m_parts.size()) + (m_join ? 1 + perClip : perClip * int(m_parts.size())) + (m_limit <= 0 ? 0 : m_join ? 1 : int(m_parts.size()));
    m_pieces.clear();
    m_clips.clear();
    m_outputs.clear();
    m_missing = QVariantList(m_join ? 1 : m_parts.size(), 0.0);
    m_error.clear();
    m_problem.clear();
    m_progress = 0;
    m_state = "saving";
    // What a power cut left behind here, long ago.
    for (const QFileInfo &old : QDir(m_folder).entryInfoList({TemporaryName + "*"}, QDir::Dirs | QDir::Hidden))
        if (old.lastModified().daysTo(QDateTime::currentDateTime()) > 1) QDir(old.filePath()).removeRecursively();
    m_dir = std::make_unique<QTemporaryDir>(QDir(m_folder).filePath(TemporaryName + "XXXXXX"));
    if (!m_dir->isValid()) finish("cannot write to the folder");
    else run(Step::Read, m_file);
    if (m_state == "saving") {
        emit stateChanged();
        emit progressChanged();
    }
    return true;
}

void CutSaver::run(Step step, const QString &source)
{
    m_step = step;
    if (step != Step::Look) m_wrote = step;
    m_restarted = m_cached = m_seeking = m_writeFailed = m_over = false;
    m_lastLog.clear();
    m_mpv = mpv_create();
    if (!m_mpv) return finish("mpv_create failed");
    QByteArray load = source.toUtf8(), graph, from = "0", ahead = "1000000", aid = "no";
    std::vector<std::pair<const char *, QByteArray>> options = {
        {"hwdec", "no"}, {"idle", "yes"}, // idle=no: on a busy PC mpv quit, with nothing to play yet, before loadfile came
        {"audio-display", "no"}, // a song's cover is no picture to cut
        {"sid", "no"}, {"sub-auto", "no"}, {"audio-file-auto", "no"}, {"ytdl", "no"}, {"load-scripts", "no"},
        {"input-default-bindings", "no"}, {"load-stats-overlay", "no"}, {"load-console", "no"},
        {"load-osd-console", "no"}, {"load-auto-profiles", "no"}, {"load-select", "no"}, {"load-positioning", "no"},
        {"load-commands", "no"}};
    // Only a graph selects more than one audio track at once. Nobody hears it: it is there for the cache.
    const auto select = [&](const QList<int> &ids) {
        if (ids.size() == 1) aid = QByteArray::number(ids.first());
        if (ids.size() < 2) return;
        for (int id : ids) graph += "[aid" + QByteArray::number(id) + ']';
        graph += "amix=inputs=" + QByteArray::number(ids.size()) + "[ao]";
    };
    QList<int> all; // the chosen tracks in a file that holds only them
    for (int i = 1; i <= m_tracks.size(); ++i) all.append(i);
    const int serial = m_stepsDone;
    m_start = 0;
    switch (step) {
    case Step::Read:
        m_target = temporary(QString("part%1").arg(serial) + pieceType(!m_join && m_mix.isEmpty()));
        // Matroska does not say in which order B-frames are decoded, and without that mpv's writer refuses them: of a
        // recording with B-frames three frames in four were missing in the clip (2.3 to 2.5). libavformat does, asked to look closer.
        if (!exact()) options.push_back({"demuxer", "lavf"});
        m_start = m_parts[m_part].start;
        m_end = m_parts[m_part].end + (exact() ? EndRoom : 0);
        from = QByteArray::number(std::max(0.0, m_start - KeyFrameRoom), 'f', 3);
        ahead = QByteArray::number(m_end - m_start + 2 * KeyFrameRoom, 'f', 0);
        select(m_tracks);
        break;
    case Step::Together:
        m_target = temporary(QString("part%1").arg(serial) + pieceType(m_mix.isEmpty()));
        load = "edl://";
        m_end = 60;
        for (const Piece &piece : std::as_const(m_pieces)) {
            load += quoted(piece.path) + ",length=" + QByteArray::number(piece.length, 'f', 6) + ';';
            m_end += piece.length;
        }
        select(all);
        break;
    case Step::Mix:
        m_target = temporary(QString("mix%1.m4a").arg(serial));
        graph = m_mix.toUtf8();
        break;
    case Step::Join: // the picture and the mix as one source; mpv counts the picture file's own audio tracks first
        load = "edl://!no_clip;" + quoted(m_pieces.first().path) + ";!new_stream;!no_clip;" + quoted(source);
        m_target = temporary(QString("part%1").arg(serial) + m_type);
        aid = QByteArray::number(m_tracks.size() + 1);
        m_end = m_pieces.first().length + 60;
        break;
    case Step::Shrink:
        m_target = temporary(QString("small%1.mp4").arg(serial));
        aid = m_tracks.isEmpty() ? "no" : "1";
        break;
    case Step::Look:
        m_target.clear();
        aid = m_tracks.isEmpty() ? "no" : "1";
        break;
    }
    const QByteArray target = QDir::toNativeSeparators(m_target).toUtf8(), cacheDir = m_dir->path().toUtf8();
    if (step == Step::Shrink) {
        options.insert(options.end(), {{"o", target}, {"aid", aid}});
        for (const auto &option : shrinking()) options.push_back(option);
    } else if (step == Step::Mix) {
        options.insert(options.end(), {{"o", target}, {"vid", "no"}, {"oac", "aac"}, {"oacopts", "b=256k"}});
    } else {
        options.insert(options.end(), {{"vo", "null"}, {"ao", "null"}, {"pause", "yes"}, {"aid", aid}});
        if (step == Step::Look) options.push_back({"rebase-start-time", "no"}); // the file's own clock
        else options.insert(options.end(), {{"start", from}, {"cache", "yes"}, {"cache-on-disk", "yes"},
                                            {"demuxer-cache-dir", cacheDir}, {"cache-secs", ahead},
                                            // on disk: what is in memory is only the index
                                            {"demuxer-max-bytes", "1TiB"}, {"demuxer-max-back-bytes", "1TiB"}});
    }
    if (!exact()) options.push_back({"demuxer-lavf-probe-info", "yes"}); // works out that order
    options.push_back({"lavfi-complex", graph});
    for (const auto &[name, value] : options) mpv_set_option_string(m_mpv, name, value.constData());
    if (mpv_initialize(m_mpv) < 0) return finish("mpv_initialize failed");
    mpv_request_log_messages(m_mpv, "error");
    if (step == Step::Shrink) mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    else if (step != Step::Mix && step != Step::Look) mpv_observe_property(m_mpv, 0, "demuxer-cache-state", MPV_FORMAT_NODE);
    mpv_set_wakeup_callback(
        m_mpv, [](void *ctx) { QMetaObject::invokeMethod(static_cast<CutSaver *>(ctx), "drainEvents", Qt::QueuedConnection); },
        this);
    const char *command[] = {"loadfile", load.constData(), nullptr};
    mpv_command_async(m_mpv, 0, command);
}

void CutSaver::setProgress(double ofStep)
{
    const double all = std::min(1.0, (m_stepsDone + ofStep) / m_steps);
    if (all <= m_progress) return;
    m_progress = all;
    emit progressChanged();
}

// It is read once one cached range holds all of it. Then it is written out.
void CutSaver::cacheGrew(const mpv_node &state)
{
    const mpv_node *ranges = entry(state, "seekable-ranges");
    if (m_cached || !ranges || ranges->format != MPV_FORMAT_NODE_ARRAY) return;
    for (int i = 0; i < ranges->u.list->num; ++i) {
        const mpv_node &range = ranges->u.list->values[i];
        const double from = number(range, "start"), to = number(range, "end");
        if (from > m_start && !flag(state, "bof-cached")) continue;
        setProgress(std::clamp((to - m_start) / (m_end - m_start), 0.0, 1.0) * 0.9); // writing is the rest
        if (to < m_end && !flag(state, "eof-cached")) continue;
        m_cached = true;
        m_sourceEnd = to;
        dump();
        return;
    }
}

// Which key frame does the part start at? mpv says it itself: a key frame seek to the start, in the cache, lands on the one
// dump-cache takes. Not before the file's own first frame is there, or that would be taken for the seek's.
void CutSaver::dump()
{
    if (!m_cached || !m_restarted) return;
    const QByteArray start = QByteArray::number(m_start, 'f', 6), end = QByteArray::number(m_end, 'f', 6),
                     out = QDir::toNativeSeparators(m_target).toUtf8();
    if (m_step == Step::Read && !m_seeking) {
        m_seeking = true;
        m_restarted = false;
        const char *seek[] = {"seek", start.constData(), "absolute+keyframes", nullptr};
        mpv_command_async(m_mpv, SeekReply, seek);
        return;
    }
    m_keyFrame = number(m_mpv, "time-pos");
    const char *dump[] = {"dump-cache", start.constData(), end.constData(), out.constData(), nullptr};
    mpv_command_async(m_mpv, DumpReply, dump);
}

void CutSaver::drainEvents()
{
    while (m_mpv) {
        mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) {
            // Only now: mpv hands out its messages after its events, so "Failed writing packet" comes behind the reply.
            if (std::exchange(m_over, false)) stepDone({});
            break;
        }
        if (e->event_id == MPV_EVENT_LOG_MESSAGE) {
            const auto *message = static_cast<mpv_event_log_message *>(e->data);
            m_lastLog = QString::fromUtf8(message->text).trimmed();
            const QByteArray from(message->prefix);
            // Not "demuxer": what the recording did not give, looked() says.
            if (from.contains("recorder") || (from.contains("muxer") && !from.contains("demuxer")) || from.contains("encode")) m_writeFailed = true;
        } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            const auto *p = static_cast<mpv_event_property *>(e->data);
            if (p->format == MPV_FORMAT_NODE) cacheGrew(*static_cast<mpv_node *>(p->data));
            else if (p->format == MPV_FORMAT_DOUBLE && m_pieces.size() == 1) setProgress(std::clamp(*static_cast<double *>(p->data) / shownLength(m_pieces.first()), 0.0, 1.0));
        } else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART) {
            m_restarted = true;
            if (m_step == Step::Look) stepDone({});
            else if (m_step != Step::Mix && m_step != Step::Shrink) dump();
        } else if (e->event_id == MPV_EVENT_COMMAND_REPLY && e->reply_userdata == DumpReply) {
            if (e->error < 0) stepDone(QString::fromUtf8(mpv_error_string(e->error)));
            else m_over = true;
        } else if (e->event_id == MPV_EVENT_COMMAND_REPLY && e->reply_userdata == SeekReply && e->error < 0) {
            stepDone(QString::fromUtf8(mpv_error_string(e->error)));
        } else if (e->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(e->data);
            if ((m_step == Step::Mix || m_step == Step::Shrink) && end->reason == MPV_END_FILE_REASON_EOF) m_over = true; // encoded to its end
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
    if (error.isEmpty() && m_step == Step::Look) return looked();
    if (m_step == Step::Read && m_mpv) { // of the recording itself: a Matroska piece does not say its rate
        m_rate = number(m_mpv, "container-fps");
        m_pictures = number(m_mpv, "video-params/w") > 0;
        // A disk that stops answering looks to mpv like the end of the file, and so does a recording cut off by a crash.
        const Part &part = m_parts[m_part];
        const double missing = m_cached ? std::min(part.end, number(m_mpv, "duration")) - m_sourceEnd : 0;
        if (missing > 1) {
            if (!endIsReadable(m_file) || m_sourceEnd - part.start < 0.2) {
                m_problem = "source";
                return finish(QString("the recording can be read up to %1 s").arg(m_sourceEnd));
            }
            QVariant &ofClip = m_missing[m_join ? 0 : m_part];
            ofClip = ofClip.toDouble() + missing;
        }
    }
    stop();
    QString why = error;
    if (why.isEmpty() && (m_writeFailed || QFileInfo(m_target).size() <= 0)) why = m_lastLog.isEmpty() ? "no output" : m_lastLog;
    if (!why.isEmpty() && !exact() && m_target.endsWith(".mp4") && (m_step == Step::Read || m_step == Step::Together)) {
        QFile::remove(m_target);
        m_between = ".nut";
        return run(m_step, m_step == Step::Read ? m_file : QString());
    }
    if (m_step == Step::Shrink) {
        const double size = double(QFileInfo(m_target).size());
        if (!why.isEmpty() && m_hardware) m_hardware = false; // no encoder in this graphics card, or it is busy
        else if (why.isEmpty() && size > m_limit && ++m_tries < 6) {
            m_squeeze *= m_limit / size * 0.92; // enough for the next of those steps
            // Below some size a graphics card does not go, whatever it is asked for. Not after two tries: it takes the rate in steps,
            // and a little less can give the same file again.
            if (m_tries == 3 && m_hardware) {
                m_hardware = false;
                m_squeeze = 1;
            }
        }
        else if (why.isEmpty()) {
            if (size > m_limit) return finish("the clip does not get small enough");
            ++m_stepsDone;
            setProgress(0);
            Piece small{m_target, 0, 0, 0, {{0, shownLength(m_pieces.first())}}};
            QFile::remove(m_pieces.first().path);
            m_pieces.clear();
            m_clips.append(small);
            m_checking = true;
            m_target.clear();
            return run(Step::Look, small.path);
        } else return finish(why);
        QFile::remove(m_target);
        return run(Step::Shrink, m_pieces.first().path);
    }
    if (!why.isEmpty()) return finish(why);
    ++m_stepsDone;
    setProgress(0);
    if (m_step == Step::Mix) return run(Step::Join, m_target);
    m_checking = false;
    const QString file = m_target;
    m_target.clear();
    m_pieces.append({file, 0, 0, 0, {}}); // the last one, until looked() knows it
    run(Step::Look, file);
}

// A written file is open: its clock, and with that what of it the clip shows. Or a finished clip: is all of it there?
void CutSaver::looked()
{
    const double fileStart = number(m_mpv, "demuxer-start-time"), pictureStart = number(m_mpv, "time-pos"), length = number(m_mpv, "duration");
    int audio = 0;
    for (int i = 0, n = int(number(m_mpv, "track-list/count")); i < n; ++i) {
        char *type = mpv_get_property_string(m_mpv, QString("track-list/%1/type").arg(i).toUtf8().constData());
        audio += type && !strcmp(type, "audio");
        mpv_free(type);
    }
    m_width = number(m_mpv, "video-params/w");
    m_height = number(m_mpv, "video-params/h");
    m_hdr = HdrTone::isHdr(m_mpv);
    stop();
    if (audio != (m_mix.isEmpty() || (!m_checking && (m_wrote == Step::Read || m_wrote == Step::Together)) ? m_tracks.size() : 1))
        return finish(QString("the clip has %1 audio tracks").arg(audio));

    if (m_pictures && m_width <= 0) return finish("the clip has no picture");
    if (m_checking) {
        double wanted = 0;
        for (const auto &[from, to] : std::as_const(m_clips.last().shown)) wanted += to - from;
        if (length < wanted - 0.5) return finish(QString("the clip is %1 s long, not %2 s").arg(length).arg(wanted));
        if (m_join || ++m_part == m_parts.size()) return finish(giveNames() ? QString() : "the clip could not get its name");
        m_pieces.clear();
        return run(Step::Read, m_file);
    }

    Piece piece = m_pieces.takeLast();
    piece.fileStart = fileStart;
    piece.pictureStart = pictureStart;
    piece.length = length;
    if (m_wrote == Step::Read) {
        const Part &part = m_parts[m_part];
        const double from = std::max(fileStart, pictureStart + part.start - m_keyFrame);
        piece.shown = {{from, from + std::min(part.end, m_sourceEnd) - part.start}};
        m_pieces.append(piece);
        if (m_join && ++m_part < m_parts.size()) return run(Step::Read, m_file);
        if (m_join) return run(Step::Together, {});
    } else {
        // Made of the pieces one after the other. The first frame tells how far mpv moved all of it.
        double at = 0;
        const double moved = pictureStart - (m_pieces.first().pictureStart - m_pieces.first().fileStart);
        for (const Piece &source : std::as_const(m_pieces)) {
            for (const auto &[from, to] : source.shown)
                piece.shown.append({at + from - source.fileStart + moved, at + to - source.fileStart + moved});
            at += source.length;
        }
        for (const Piece &source : std::as_const(m_pieces)) QFile::remove(source.path); // the room they take
        m_pieces = {piece};
    }
    if (!m_mix.isEmpty() && m_wrote != Step::Join) return run(Step::Mix, piece.path);

    // The recorder's names ("System sounds", "Microphone") do not go through mpv: without them only Track 1, Track 2.
    QStringList names;
    if (m_mix.isEmpty() || m_tracks.size() == 1) {
        const QStringList all = Mp4TrackNames::read(m_file).audio;
        for (int id : std::as_const(m_tracks)) names.append(all.value(id - 1));
    }
    if (exact() && !Mp4TrackNames::writeAudio(piece.path, names, piece.shown)) return finish("the clip's start could not be written");
    if (m_limit > 0) {
        m_pieces = {piece};
        m_squeeze = 1;
        m_tries = 0;
        m_hardware = triesCard();
        return run(Step::Shrink, piece.path);
    }
    m_clips.append(piece);
    m_checking = true;
    run(Step::Look, piece.path);
}

bool CutSaver::canShrink()
{
    static const bool can = [] { // asked of libmpv itself: not every build has it
        mpv_handle *mpv = mpv_create();
        if (!mpv) return false;
        mpv_set_option_string(mpv, "vo", "null");
        mpv_set_option_string(mpv, "ao", "null");
        char *all = mpv_initialize(mpv) < 0 ? nullptr : mpv_get_property_string(mpv, "encoder-list");
        const bool found = all && strstr(all, "h264_mf");
        mpv_free(all);
        mpv_terminate_destroy(mpv);
        return found;
    }();
    return can;
}

// A recorder's 59.96 is 60: encoders know the usual rates.
static QByteArray rateName(double rate)
{
    if (rate <= 0) return "60";
    for (const auto &[usual, name] : {std::pair{23.976, "24000/1001"}, {24.0, "24"}, {25.0, "25"}, {29.97, "30000/1001"}, {30.0, "30"}, {50.0, "50"}, {59.94, "60000/1001"}, {60.0, "60"}})
        if (std::abs(rate - usual) < 0.012) return name;
    return QByteArray::number(std::max(1, qRound(rate)));
}

// Even sizes and an even start: colors are stored for two by two pixels.
QByteArray CutSaver::slice(const Picture &from)
{
    const int height = int(from.height) / 2 * 2, width = height * 9 / 16 / 2 * 2;
    if (from.upright < 0 || width < 2 || width >= from.width) return {};
    const int left = int((from.width - width) * std::min(from.upright, 1.0)) / 2 * 2;
    return QString("crop=w=%1:h=%2:x=%3:y=0").arg(width).arg(height).arg(left).toLatin1();
}

// The bits are shared out over the length, and the picture is made as small as those bits can still fill, or it would fall apart
// into blocks.
CutSaver::Options CutSaver::shrinkOptions(const Picture &from, double limit, double seconds, bool withSound, double squeeze, bool hardware)
{
    const double all = limit * 8 * Filling / std::max(0.5, seconds) * squeeze;
    const double sound = !withSound ? 0 : all > 800e3 ? SoundRate : 64e3, picture = std::clamp(all - sound, 60e3, 40e6);
    Options options = {
        {"ovc", "h264_mf"}, {"oac", "aac"}, {"oacopts", "b=" + QByteArray::number(qint64(sound))},
        // 100: High, or it is Constrained Baseline and falls apart sooner; "high" by name is not understood and not said. The
        // processor's encoder is quick and careless unless asked: compression_level.
        {"ovcopts", QByteArray("rate_control=pc_vbr,profile=100,hw_encoding=") + (hardware ? "1" : "0,compression_level=100") + ",b=" + QByteArray::number(qint64(picture)) + ",maxrate=" + QByteArray::number(qint64(picture * 1.4))},
        {"ofopts", "movflags=+faststart"}, {"audio-channels", "stereo"}};
    if (from.width <= 0 || from.height <= 0) return options;
    QByteArray slice = CutSaver::slice(from);
    const bool wide = slice.isEmpty() && from.width >= from.height;
    const double side = slice.isEmpty() ? std::min(from.width, from.height) : from.height * 9 / 16, wanted = picture >= 12e6 ? 2160 : picture >= 8e6 ? 1440
        // Measured with VMAF on game recordings: a graphics card fills a bigger picture with these, the processor's encoder does not.
        : picture >= (hardware ? 2.2e6 : 4e6) ? 1080 : picture >= (hardware ? 1e6 : 1.8e6) ? 720 : picture >= (hardware ? 500e3 : 800e3) ? 480 : 360;
    // Asked for less twice and still too big: at its coarsest an encoder goes no lower at this size of picture. Then a smaller one.
    const double less = squeeze > 0.65 ? 1 : squeeze > 0.4 ? 2.0 / 3 : squeeze > 0.2 ? 0.5 : 1.0 / 3;
    const QByteArray small = QByteArray::number(int(std::max(std::min(side, 144.0), std::min(side, wanted) * less)) / 2 * 2);
    const QByteArray scale = wide ? "scale=w=-2:h=" + small : "scale=w=" + small + ":h=-2";
    // First: the frames left out need no work. Always said: a Matroska piece does not know its rate, and Windows' own encoder, all there is
    // without a graphics card that has one, starts with none.
    const QByteArray slower = "fps=" + (picture < 3e6 && (from.rate > 31 || from.rate <= 0) ? "30" : rateName(from.rate)) + ',';
    if (!slice.isEmpty()) slice += ',';
    if (from.hdr) options.push_back({"vf", HdrTone::filter(slower + slice + scale)});
    else options.push_back({"vf", "lavfi=[" + slower + slice + scale + ",format=nv12]"});
    return options;
}

// The clip in m_pieces into the limit.
CutSaver::Options CutSaver::shrinking() const
{
    const Piece &piece = m_pieces.first();
    const double seconds = std::max(0.5, shownLength(piece));
    Options options = shrinkOptions({m_width, m_height, m_rate, m_hdr, m_upright}, m_limit, seconds, !m_tracks.isEmpty(), m_squeeze, m_hardware);
    if (!exact() && !m_join) { // Matroska begins at a key frame before the clip; encoded anew it can begin right
        options.push_back({"start", QByteArray::number(piece.shown.first().first - piece.fileStart, 'f', 3)});
        options.push_back({"length", QByteArray::number(seconds, 'f', 3)});
    }
    return options;
}

// Same disk, so a rename: a clip is there whole or not at all. QFile::rename never replaces a file.
bool CutSaver::giveNames()
{
    QStringList names;
    for (const Part &part : std::as_const(m_parts)) names.append(part.name);
    names = freeNames(m_folder, names.mid(0, m_clips.size()), outputType());
    for (int i = 0; i < m_clips.size(); ++i) {
        const QString output = QDir(m_folder).filePath(names[i] + outputType());
        if (!QFile::rename(m_clips[i].path, output)) return false;
        m_outputs.append(output);
    }
    return true;
}

void CutSaver::finish(const QString &error)
{
    stop();
    const double free = double(QStorageInfo(m_folder).bytesAvailable()); // before the half clip goes, which was what filled it
    m_dir.reset(); // after mpv let go of its files
    m_error = error;
    if (error.isEmpty()) {
        m_state = "done";
        m_progress = 1;
    } else {
        for (const QString &output : std::as_const(m_outputs)) QFile::remove(output); // this save's own
        m_outputs.clear();
        const QVariantMap folder = folderState(m_folder);
        QFile source(m_file);
        if (m_problem.isEmpty()) m_problem = !source.open(QIODevice::ReadOnly) ? "source" : !folder.value("ok").toBool() ? "folder"
                    : free < 64e6 ? "full" : "other";
        m_state = "failed";
    }
    emit progressChanged();
    emit stateChanged();
}

void CutSaver::cancel()
{
    if (m_state != "saving") return;
    stop();
    m_dir.reset();
    m_state = "idle";
    emit stateChanged();
}

void CutSaver::dismiss()
{
    if (m_state == "saving" || m_state == "idle") return;
    m_state = "idle";
    emit stateChanged();
}

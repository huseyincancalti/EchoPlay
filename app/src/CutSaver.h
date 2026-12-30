#pragma once

#include <QObject>
#include <QPair>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

struct mpv_handle;
struct mpv_node;

// Saves parts of a recording as clips of their own, exactly as they were recorded: nothing is encoded again, except the
// sound when several tracks become one. The recording is only read. No ffmpeg to ship: a second, hidden libmpv does each step.
//   Read      a part into mpv's cache, on disk so a long part costs no memory, and out into a file (mpv's dump-cache)
//   Together  all parts one after the other in one file (an EDL, dumped the same way)
//   Mix       the chosen tracks as one (mpv's encode mode)
//   Join      the untouched picture with that sound (an EDL again)
//   Shrink    the finished clip again as H.264, small enough for a limit: the one step that encodes the picture
//   Look      opens what was written: where its picture starts, how long it is, which tracks it has
// Video can only start at a key frame, so a written part starts at the last one before the start: up to 0.5 s early in
// NVIDIA's recordings, a few seconds in some others. In MP4 and MOV an edit list hides those frames: the clip plays from the
// exact start. Matroska has nothing like it: there the clip starts early (exactStart).
// Everything is written in a temporary folder inside the chosen one. Only when every clip opened again and holds what it
// should do they get their names, never one that is taken. All or none: an error, cancel() or closing EchoPlay leaves nothing.
class CutSaver : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)         // "idle", "saving", "done", "failed"
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged) // 0..1 while saving
    Q_PROPERTY(QStringList outputs READ outputs NOTIFY stateChanged) // after "done": the clips
    Q_PROPERTY(QVariantList missing READ missing NOTIFY stateChanged) // s, for each of outputs: how much the recording did not give (damaged)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)     // after "failed": "folder", "full", "source" or "other"
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)         // and mpv's reason
    Q_PROPERTY(QVariantMap folders READ folders NOTIFY foldersChanged) // lookAt()'s answers, by folder

public:
    explicit CutSaver(QObject *parent); // no default: QML would construct the singleton itself
    ~CutSaver() override;

    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QStringList outputs() const { return m_outputs; }
    QString problem() const { return m_problem; }
    QVariantList missing() const { return m_missing; }
    QString error() const { return m_error; }

    // parts: [{start, end, name}], seconds and a file name without its type. options: folder; tracks, the audio tracks to keep
    // (mpv's ids, any number of them); mix, empty or the graph that makes one track of those, counted from 1
    // (MixerController::mixOf); join, all parts in one clip under the first name; limit, the bytes a clip may have at most, 0 = as
    // recorded (then it is always an MP4, and several tracks need mix); upright, with a limit: Picture::upright. False when a save already runs or there is
    // nothing to save.
    Q_INVOKABLE bool save(const QString &file, const QVariantList &parts, const QVariantMap &options);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void dismiss(); // "done" or "failed" back to "idle"

    // The clips' type: the recording's own where mpv can write it, else Matroska, which takes every codec.
    Q_INVOKABLE static QString typeFor(const QString &file);
    Q_PROPERTY(bool canShrink READ canShrink CONSTANT) // Windows' own encoder does it
    static bool canShrink();
    using Options = std::vector<std::pair<const char *, QByteArray>>;
    // upright: which 9:16 slice of a wide picture is kept, 0 the left one to 1 the right one. Below 0: all of the picture.
    struct Picture { double width = 0, height = 0, rate = 0; bool hdr = false; double upright = -1; };
    static QByteArray slice(const Picture &picture); // that slice as a crop filter, empty: all of it
    // mpv's options that write so many seconds into so many bytes. squeeze: under 1 after a try that came out too big.
    static Options shrinkOptions(const Picture &picture, double limit, double seconds, bool sound, double squeeze, bool hardware);
    // The graphics card's encoder first. ECHOPLAY_NO_HARDWARE_ENCODER, for the tests: as on a computer without one.
    static bool triesCard() { return !qEnvironmentVariableIsSet("ECHOPLAY_NO_HARDWARE_ENCODER"); }
    // The longest clip that still looks like something in so many bytes, in seconds.
    Q_INVOKABLE static double longest(double bytes) { return bytes * 8 * Filling / (LeastPicture + SoundRate); }
    Q_INVOKABLE static bool exactStart(const QString &file) { return typeFor(file) != ".mkv"; }
    // The names the clips will get in that folder: " (2)" and on for one that is taken, there or earlier in the list.
    Q_INVOKABLE static QStringList freeNames(const QString &folder, const QStringList &names, const QString &type);
    // Why a file cannot have that name: "" (it can), "empty", "signs" or "long".
    Q_INVOKABLE static QString nameProblem(const QString &name);
    // {ok: a file can be written there, free: bytes}. A sleeping disk or a network folder can take its time.
    static QVariantMap folderState(const QString &folder);
    // folderState() on another thread, with `names` (what was asked) and `given` (freeNames of them). Then folders has it.
    // One at a time per folder: asked again meanwhile, it looks again with the newest names.
    Q_INVOKABLE void lookAt(const QString &folder, const QStringList &names = {}, const QString &type = {});
    QVariantMap folders() const { return m_folders; }
    Q_INVOKABLE static double fileSize(const QString &file);

    static CutSaver *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(CutSaver *saver) { s_instance = saver; }

signals:
    void stateChanged();
    void progressChanged();
    void foldersChanged();

private slots:
    void drainEvents();

private:
    enum class Step { Read, Together, Mix, Join, Shrink, Look };
    static constexpr double Filling = 0.94, LeastPicture = 300e3, SoundRate = 128e3; // of the limit; bits a second
    struct Part
    {
        double start = 0, end = 0;
        QString name;
    };
    // A file in the temporary folder.
    struct Piece
    {
        QString path;
        double fileStart = 0, pictureStart = 0, length = 0; // on its own clock
        QList<QPair<double, double>> shown;                 // what of it the clip shows
    };

    static double shownLength(const Piece &piece)
    {
        double all = 0;
        for (const auto &[from, to] : piece.shown) all += to - from;
        return all;
    }
    void run(Step step, const QString &source);
    void stepDone(const QString &error); // empty: it went well
    void written();
    void looked();
    Options shrinking() const;
    QString outputType() const { return m_limit > 0 ? QStringLiteral(".mp4") : m_type; }
    void cacheGrew(const mpv_node &state);
    void dump();
    void finish(const QString &error); // empty: done
    bool giveNames();
    void setProgress(double ofStep);
    void stop();
    bool exact() const { return m_type != ".mkv"; }
    QString pieceType(bool last) const { return exact() || last ? m_type : m_between; }
    QString temporary(const QString &name) const { return m_dir->filePath(name); }

    // A look can outlive this object (a network folder that never answers): it asks here whether there is still someone.
    struct Reader
    {
        std::mutex lock;
        CutSaver *saver = nullptr;
    };
    std::shared_ptr<Reader> m_reader = std::make_shared<Reader>();
    QVariantMap m_folders;
    QHash<QString, std::pair<QStringList, QString>> m_asked; // what to look for next, by folder being looked at
    QStringList m_looking;

    static inline CutSaver *s_instance = nullptr;
    mpv_handle *m_mpv = nullptr;
    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_state = QStringLiteral("idle");
    double m_progress = 0;
    QString m_file, m_folder, m_type, m_mix, m_problem, m_error, m_lastLog;
    QStringList m_outputs;
    QList<Part> m_parts;
    QList<int> m_tracks;
    bool m_join = false;
    double m_limit = 0;       // bytes, 0: none
    double m_upright = -1;    // Picture::upright
    double m_squeeze = 1;     // it came out too big: this much of the rate
    int m_tries = 0;
    bool m_hardware = true;   // the graphics card's encoder; without one Windows' own
    double m_rate = 0;       // the recording's pictures a second, 0: unknown
    bool m_pictures = false; // it has any
    double m_width = 0, m_height = 0; // the picture of what was looked at last
    bool m_hdr = false;
    // What is only a stage on the way to a Matroska clip: MP4 keeps the order in which B-frames are decoded, from the first
    // one on. NUT, which takes every codec, where MP4 refuses (VP8, FFV1: they have no B-frames).
    QString m_between;

    int m_part = 0;
    int m_stepsDone = 0, m_steps = 1;
    QList<Piece> m_pieces;   // Read, waiting for Together; or the one being worked on
    QList<Piece> m_clips;    // finished, waiting for their names
    Step m_step = Step::Read;
    Step m_wrote = Step::Read; // what Look looks at
    bool m_checking = false;   // Look at a finished clip
    double m_start = 0, m_end = 0; // what this step reads
    double m_keyFrame = 0;         // where the part really starts in the recording
    double m_sourceEnd = 0;        // the last second of it, as far as it was read
    QVariantList m_missing;
    QString m_target;              // where it writes
    bool m_restarted = false, m_cached = false, m_seeking = false;
    bool m_over = false;           // the step is over; what mpv has still to say about it comes after that
    bool m_writeFailed = false;    // a full disk, for one: dump-cache itself does not say
};

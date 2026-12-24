#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

struct mpv_handle;
struct mpv_node;

// Saves parts of a clip as clips of their own, exactly as they were recorded, with every audio track: nothing is encoded
// again. A second, hidden libmpv reads a part into its cache, on disk so a long part costs no memory, and writes it out from
// there (mpv's dump-cache). No ffmpeg to ship. Video can only start at a key frame, so a file starts at the last one before
// the start: up to 0.5 s early in NVIDIA's recordings, a few seconds in some others.
// With a mix, the clip has one audio track instead: the picture still goes over untouched, only the sound is encoded. Three
// steps: the part as above, its mix (mpv's encode mode), then both together (an EDL, dumped the same way).
// The files land next to the source: "<name> 1.05-1.35.mp4". One save at a time. All parts or none: Cancel, closing
// EchoPlay or an error removes what this save wrote.
class CutSaver : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)       // "idle", "saving", "done", "failed"
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged) // 0..1 while saving
    Q_PROPERTY(QString file READ file NOTIFY stateChanged)         // the recording the parts come from
    Q_PROPERTY(QStringList outputs READ outputs NOTIFY stateChanged) // the files written so far, the one being written last
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)       // mpv's reason after "failed"

public:
    explicit CutSaver(QObject *parent); // no default: QML would construct the singleton itself
    ~CutSaver() override;

    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QString file() const { return m_file; }
    QStringList outputs() const { return m_outputs; }
    QString error() const { return m_error; }

    // parts: [{start, end}] in seconds. audioTracks: how many the file itself has. mix: empty, or the lavfi-complex graph that
    // makes one track of them. False when a save already runs or there is nothing to save.
    Q_INVOKABLE bool save(const QString &file, const QVariantList &parts, int audioTracks, const QString &mix = {});
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void dismiss(); // "done" or "failed" back to "idle"

    // "<dir>/<name> 1.05-1.35.mp4", " (2)" and on when that exists. The source's own container where mpv can write it, else
    // Matroska, which takes every codec. Pure: unit-tested.
    static QString outputPath(const QString &file, double start, double end);

    static CutSaver *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(CutSaver *saver) { s_instance = saver; }

signals:
    void stateChanged();
    void progressChanged();

private slots:
    void drainEvents();

private:
    enum class Step { Read, Mix, Join }; // the part, its mixed sound, both in one file
    void startPart();
    void run(Step step);
    void stepDone(const QString &error); // empty: it went well
    void cacheGrew(const mpv_node &state);
    void finish(const QString &error); // empty: done
    void setProgress(double ofStep);
    void stop();
    void removeOutputs();
    QString temporary(const char *name) const { return m_cache->filePath(name); }

    static inline CutSaver *s_instance = nullptr;
    mpv_handle *m_mpv = nullptr;
    std::unique_ptr<QTemporaryDir> m_cache;
    QString m_state = QStringLiteral("idle");
    double m_progress = 0;
    QString m_file, m_mix, m_error, m_lastLog;
    QStringList m_outputs;
    QList<QPair<double, double>> m_parts;
    int m_part = 0;
    int m_audioTracks = 0;
    Step m_step = Step::Read;
    double m_start = 0, m_end = 0; // what this step reads
    QString m_target;              // where it writes
    bool m_writing = false;        // all of it is read: dump-cache runs
    bool m_writeFailed = false;    // a full disk, for one: dump-cache itself does not say
};

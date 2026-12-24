#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QTemporaryDir>
#include <QtQml/qqmlregistration.h>
#include <memory>

struct mpv_handle;
struct mpv_node;

// Saves a part of a clip (the A-B loop) exactly as it was recorded, with every audio track: nothing is encoded again. A
// second, hidden libmpv reads the part into its cache, on disk so a long part costs no memory, and writes it out from there
// (mpv's dump-cache). No ffmpeg to ship. Video can only start at a key frame, so the file starts at the last one before the
// start: up to 0.5 s early in NVIDIA's recordings, a few seconds in some others.
// The file lands next to the source: "<name> 1.05-1.35.mp4". One save at a time; closing EchoPlay or Cancel stops it and
// removes the half-written file.
class CutSaver : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)       // "idle", "saving", "done", "failed"
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged) // 0..1 while saving
    Q_PROPERTY(QString output READ output NOTIFY stateChanged)     // the file being written or written
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)       // mpv's reason after "failed"

public:
    explicit CutSaver(QObject *parent); // no default: QML would construct the singleton itself
    ~CutSaver() override;

    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QString output() const { return m_output; }
    QString error() const { return m_error; }

    // audioTracks: how many the file itself has. False when a save already runs or the part is empty.
    Q_INVOKABLE bool save(const QString &file, double start, double end, int audioTracks);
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
    void cacheGrew(const mpv_node &state);
    void finish(const QString &error); // empty: done
    void stop();

    static inline CutSaver *s_instance = nullptr;
    mpv_handle *m_mpv = nullptr;
    std::unique_ptr<QTemporaryDir> m_cache;
    QString m_state = QStringLiteral("idle");
    double m_progress = 0;
    QString m_file, m_output, m_error;
    double m_start = 0, m_end = 0;
    bool m_writing = false; // the part is read: dump-cache runs
};

#pragma once

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QThread>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>

// What a size limit does to the picture, before anything is saved: two seconds of the clip are written for real, with the options
// the save itself would use (CutSaver::shrinkOptions), and one picture of them stands beside the same picture of the recording.
// Both are the middle ninth of the picture: on a small preview the whole one would hide the difference. Nothing is kept.
class SizeTrial : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY changed) // "idle", "busy", "done", "failed"
    Q_PROPERTY(QUrl before READ before NOTIFY changed)
    Q_PROPERTY(QUrl after READ after NOTIFY changed)

public:
    explicit SizeTrial(QObject *parent); // no default: QML would construct the singleton itself
    ~SizeTrial() override;

    QString state() const { return m_state; }
    QUrl before() const { return url("before"); }
    QUrl after() const { return url("after"); }
    QImage image(const QString &which) const; // any thread

    // The picture at `at` seconds of the file, for a clip `seconds` long that may have `limit` bytes. upright: CutSaver::Picture's.
    // A new one ends the last.
    Q_INVOKABLE void look(const QString &file, double at, double seconds, double limit, bool sound, double upright = -1);
    Q_INVOKABLE void stop();

    static SizeTrial *create(QQmlEngine *engine, QJSEngine *);
    static void setInstance(SizeTrial *trial) { s_instance = trial; } // before QML loads

signals:
    void changed();

private:
    QUrl url(const char *which) const { return m_state == "done" ? QUrl(QString("image://sizetrial/%1/%2").arg(which).arg(m_serial)) : QUrl(); }
    void setState(const QString &state);

    static inline SizeTrial *s_instance = nullptr;
    QString m_state = QStringLiteral("idle");
    int m_serial = 0;
    std::shared_ptr<std::atomic_bool> m_stopped; // of the one that runs
    QList<QThread *> m_threads;
    mutable QMutex m_lock;
    QImage m_before, m_after;
};

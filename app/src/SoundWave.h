#pragma once

#include <QColor>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

struct mpv_handle;

// How loud each audio track of a recording is, for the cut screen's waves. Only what is looked at: ChunkSeconds at a time, a
// hidden libmpv writes one track as 8 kHz mono samples into a temporary file (as fast as it decodes) and the peaks are kept.
class SoundPeaks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY changed)

public:
    static constexpr int ChunkSeconds = 20, PeaksPerSecond = 50, Rate = 8000;

    explicit SoundPeaks(QObject *parent = nullptr) : QObject(parent) {}
    ~SoundPeaks() override;

    QString file() const { return m_file; }
    void setFile(const QString &file);
    // The tracks (mpv's ids) and the stretch that are shown now. It replaces what was wanted before.
    Q_INVOKABLE void want(const QVariantList &tracks, double from, double to);
    // 0..1; -1 where it is not known yet.
    float peak(int track, double from, double to) const;

signals:
    void changed();

private slots:
    void drainEvents();

private:
    static quint64 key(int track, int chunk) { return quint64(track) << 32 | quint32(chunk); }
    void next();
    void stop();

    mpv_handle *m_mpv = nullptr;
    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_file;
    QList<int> m_tracks;
    double m_from = 0, m_to = 0;
    quint64 m_current = 0;
    QHash<quint64, QList<float>> m_peaks;
};

class SoundWave : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(SoundPeaks *peaks MEMBER m_peaks NOTIFY changed)
    Q_PROPERTY(int track MEMBER m_track NOTIFY changed)
    Q_PROPERTY(double from MEMBER m_from NOTIFY changed)
    Q_PROPERTY(double to MEMBER m_to NOTIFY changed)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed)

public:
    explicit SoundWave(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    QPointer<SoundPeaks> m_peaks;
    int m_track = 1;
    double m_from = 0, m_to = 1;
    QColor m_color;
    QMetaObject::Connection m_repaint;
};

#include "SoundWave.h"

#include <QFile>
#include <QPainter>
#include <mpv/client.h>
#include <algorithm>
#include <cmath>
#include <utility>

SoundPeaks::~SoundPeaks() { stop(); }

void SoundPeaks::stop()
{
    if (m_mpv) mpv_terminate_destroy(m_mpv);
    m_mpv = nullptr;
}

void SoundPeaks::setFile(const QString &file)
{
    if (file == m_file) return;
    stop();
    m_file = file;
    m_peaks.clear();
    m_tracks.clear();
    emit changed();
}

void SoundPeaks::want(const QVariantList &tracks, double from, double to)
{
    m_tracks.clear();
    for (const QVariant &track : tracks) m_tracks.append(track.toInt());
    m_from = std::max(0.0, from);
    m_to = to;
    if (!m_mpv) next();
}

void SoundPeaks::next()
{
    if (m_file.isEmpty()) return;
    int track = 0, chunk = 0;
    for (int c = int(m_from / ChunkSeconds); c * ChunkSeconds < m_to && !track; ++c)
        for (int id : std::as_const(m_tracks))
            if (!m_peaks.contains(key(id, c))) { track = id, chunk = c; break; }
    if (!track) return;
    if (!m_dir) m_dir = std::make_unique<QTemporaryDir>();
    m_current = key(track, chunk);
    m_mpv = mpv_create();
    if (!m_mpv) return;
    const QByteArray out = m_dir->filePath("samples").toUtf8(), aid = QByteArray::number(track), rate = QByteArray::number(Rate),
                     start = QByteArray::number(chunk * ChunkSeconds), length = QByteArray::number(ChunkSeconds);
    QFile::remove(m_dir->filePath("samples"));
    const std::pair<const char *, const char *> options[] = {
        {"vid", "no"}, {"sid", "no"}, {"aid", aid.constData()}, {"ao", "pcm"}, {"ao-pcm-file", out.constData()}, {"ao-pcm-waveheader", "no"},
        {"audio-format", "s16"}, {"audio-samplerate", rate.constData()}, {"audio-channels", "mono"}, {"start", start.constData()},
        {"length", length.constData()}, {"idle", "yes"}, {"cache", "no"}, {"audio-file-auto", "no"}, {"sub-auto", "no"}, {"ytdl", "no"},
        {"load-scripts", "no"}, {"input-default-bindings", "no"}, {"load-stats-overlay", "no"}, {"load-console", "no"},
        {"load-osd-console", "no"}, {"load-auto-profiles", "no"}, {"load-select", "no"}, {"load-positioning", "no"}, {"load-commands", "no"}};
    for (const auto &[name, value] : options) mpv_set_option_string(m_mpv, name, value);
    if (mpv_initialize(m_mpv) < 0) return stop();
    mpv_set_wakeup_callback(
        m_mpv, [](void *ctx) { QMetaObject::invokeMethod(static_cast<SoundPeaks *>(ctx), "drainEvents", Qt::QueuedConnection); },
        this);
    const QByteArray file = m_file.toUtf8();
    const char *load[] = {"loadfile", file.constData(), nullptr};
    mpv_command_async(m_mpv, 0, load);
}

void SoundPeaks::drainEvents()
{
    while (m_mpv) {
        const mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) return;
        if (e->event_id != MPV_EVENT_END_FILE && e->event_id != MPV_EVENT_SHUTDOWN) continue;
        stop(); // the file is complete now
        QFile samples(m_dir->filePath("samples"));
        const QByteArray raw = samples.open(QIODevice::ReadOnly) ? samples.readAll() : QByteArray();
        const auto *s = reinterpret_cast<const qint16 *>(raw.constData());
        const qsizetype each = Rate / PeaksPerSecond, count = raw.size() / 2;
        QList<float> peaks(ChunkSeconds * PeaksPerSecond, 0.f); // past the end, or unreadable: silence
        for (qsizetype i = 0; i < count && i / each < peaks.size(); ++i) peaks[i / each] = std::max(peaks[i / each], std::abs(int(s[i])) / 32768.f);
        m_peaks.insert(m_current, peaks);
        next();
        emit changed();
        return;
    }
}

float SoundPeaks::peak(int track, double from, double to) const
{
    float most = -1;
    for (int i = int(std::max(0.0, from) * PeaksPerSecond), last = std::max(i, int(std::ceil(to * PeaksPerSecond)) - 1); i <= last; ++i) {
        const auto chunk = m_peaks.constFind(key(track, i / (ChunkSeconds * PeaksPerSecond)));
        if (chunk != m_peaks.constEnd()) most = std::max(most, chunk->value(i % (ChunkSeconds * PeaksPerSecond)));
    }
    return most;
}

SoundWave::SoundWave(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    connect(this, &SoundWave::changed, this, [this] {
        disconnect(m_repaint);
        if (m_peaks) m_repaint = connect(m_peaks, &SoundPeaks::changed, this, [this] { update(); });
        update();
    });
}

void SoundWave::paint(QPainter *painter)
{
    if (!m_peaks || m_to <= m_from) return;
    const double step = 3, middle = height() / 2, perPixel = (m_to - m_from) / width();
    for (double x = 0; x < width(); x += step) {
        const float peak = m_peaks->peak(m_track, m_from + x * perPixel, m_from + (x + step) * perPixel);
        // Quiet talk is seen too: loudness is not felt in a straight line.
        const double half = peak < 0 ? 0.5 : std::max(0.5, std::pow(double(peak), 0.6) * (middle - 1));
        painter->fillRect(QRectF(x, middle - half, 2, 2 * half), peak < 0 ? QColor(255, 255, 255, 50) : m_color);
    }
}

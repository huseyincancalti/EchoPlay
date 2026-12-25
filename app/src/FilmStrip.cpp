#include "FilmStrip.h"

#include <QPainter>
#include <cmath>

FilmFrames::FilmFrames(QObject *parent) : QObject(parent), m_thumbnails(nullptr)
{
    m_giveUp.setSingleShot(true);
    m_giveUp.setInterval(4000);
    connect(&m_giveUp, &QTimer::timeout, this, [this] {
        if (m_current >= 0) m_frames.insert(m_current, nearest(m_current));
        next();
    });
    connect(&m_thumbnails, &Thumbnailer::imageChanged, this, [this] {
        const QImage image = m_thumbnails.image();
        if (m_current < 0 || image.isNull()) return;
        m_frames.insert(m_current, image.scaledToHeight(Height, Qt::SmoothTransformation));
        next();
        emit changed();
    });
}

void FilmFrames::setFile(const QString &file)
{
    if (file == this->file()) return;
    m_current = -1;
    m_giveUp.stop();
    m_frames.clear();
    m_wanted.clear();
    m_thumbnails.setFile(file);
    emit changed();
}

bool FilmFrames::has(double time, double spacing) const
{
    const auto at = m_frames.lowerBound(time - spacing / 4);
    return at != m_frames.end() && at.key() <= time + spacing / 4;
}

void FilmFrames::want(int rank, const QList<double> &times, double spacing)
{
    m_wanted[rank] = {times, spacing};
    if (m_current < 0) next();
}

void FilmFrames::next()
{
    m_current = -1;
    m_giveUp.stop();
    if (file().isEmpty()) return;
    if (m_frames.size() > MaxFrames) {
        QMap<double, QImage> kept;
        for (const Wanted &wanted : std::as_const(m_wanted))
            for (double time : wanted.times)
                if (const auto at = m_frames.lowerBound(time - wanted.spacing / 4); at != m_frames.end()) kept.insert(at.key(), at.value());
        m_frames = kept;
    }
    for (const Wanted &wanted : std::as_const(m_wanted)) {
        for (double time : wanted.times) {
            if (has(time, wanted.spacing)) continue;
            m_current = time;
            m_giveUp.start();
            m_thumbnails.request(time);
            return;
        }
    }
}

QImage FilmFrames::nearest(double time) const
{
    if (m_frames.isEmpty()) return {};
    auto after = m_frames.lowerBound(time);
    if (after == m_frames.end()) return std::prev(after).value();
    if (after == m_frames.begin()) return after.value();
    const auto before = std::prev(after);
    return time - before.key() < after.key() - time ? before.value() : after.value();
}

FilmStrip::FilmStrip(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(120);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        if (!m_frames || width() < 1 || m_to <= m_from) return;
        QList<double> times;
        for (int i = 0; i < cells(); ++i) times.append(timeOf(i));
        m_frames->want(m_rank, times, (m_to - m_from) / cells());
    });
    connect(this, &FilmStrip::changed, this, [this] {
        disconnect(m_repaint);
        if (m_frames) m_repaint = connect(m_frames, &FilmFrames::changed, this, [this] { update(); });
        m_settle.start();
        update();
    });
}

int FilmStrip::cells() const { return std::max(1, qRound(width() / std::max(1.0, height() * 1.72))); }

void FilmStrip::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickPaintedItem::geometryChange(now, before);
    if (now.size() != before.size()) m_settle.start();
}

void FilmStrip::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    const int count = cells();
    const double wide = width() / count, gap = height() > 40 ? 1 : 0;
    for (int i = 0; i < count; ++i) {
        const QRectF cell(i * wide, 0, wide - gap, height());
        const QImage image = m_frames ? m_frames->nearest(timeOf(i)) : QImage();
        if (image.isNull()) {
            painter->fillRect(cell, QColor("#2A282C"));
            continue;
        }
        // Fills the cell: what does not fit is cut off at both sides, whatever shape the video has.
        const double scale = std::max(cell.width() / image.width(), cell.height() / image.height());
        const QSizeF part = cell.size() / scale;
        painter->drawImage(cell, image, QRectF((image.width() - part.width()) / 2, (image.height() - part.height()) / 2, part.width(), part.height()));
    }
}

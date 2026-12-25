#pragma once

#include <QImage>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include "Thumbnailer.h"

// Small pictures of a recording at many moments, for the cut screen's strips: a Thumbnailer of its own takes them one after
// the other (a key frame each, ~50 ms at 1080p) and they stay until the screen closes.
class FilmFrames : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed) // there is a picture to show

public:
    static constexpr int Height = 96, MaxFrames = 400;

    explicit FilmFrames(QObject *parent = nullptr);

    QString file() const { return m_thumbnails.file(); }
    void setFile(const QString &file);
    bool ready() const { return !m_frames.isEmpty(); }
    // The moments a strip shows, `spacing` s apart. Those of rank 0 are taken first.
    void want(int rank, const QList<double> &times, double spacing);
    QImage nearest(double time) const;

signals:
    void changed();

private:
    void next();
    bool has(double time, double spacing) const;

    Thumbnailer m_thumbnails;
    QMap<double, QImage> m_frames;
    struct Wanted { QList<double> times; double spacing = 1; };
    QMap<int, Wanted> m_wanted;
    double m_current = -1;
    QTimer m_giveUp; // a moment without a picture (a damaged spot) does not hold up the rest
};

// The recording from one second to another as a row of pictures. While a sharper one is on its way, the nearest there is.
class FilmStrip : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(FilmFrames *frames MEMBER m_frames NOTIFY changed)
    Q_PROPERTY(double from MEMBER m_from NOTIFY changed)
    Q_PROPERTY(double to MEMBER m_to NOTIFY changed)
    Q_PROPERTY(int rank MEMBER m_rank NOTIFY changed)

public:
    explicit FilmStrip(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void changed();

protected:
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    int cells() const;
    double timeOf(int cell) const { return m_from + (cell + 0.5) * (m_to - m_from) / cells(); }

    QPointer<FilmFrames> m_frames;
    double m_from = 0, m_to = 1;
    int m_rank = 0;
    QMetaObject::Connection m_repaint;
    QTimer m_settle; // the view moves while it zooms: ask for pictures when it rests
};

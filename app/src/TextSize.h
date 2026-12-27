#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

// How big the text around an item is (Settings > Appearance): every part of EchoPlay has its own size, or follows the general one.
// The part names itself once, at its root: TextSize.part: "bar". Anything inside asks for TextSize.scale, 1 = as designed.
// Label, Icon and the shared controls do that by themselves, so they need not know where they are used.
class TextSize : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("attached")
    QML_ATTACHED(TextSize)
    Q_PROPERTY(QString part READ part WRITE setPart NOTIFY scaleChanged)
    Q_PROPERTY(double scale READ scale NOTIFY scaleChanged)

public:
    explicit TextSize(QObject *owner);
    static TextSize *qmlAttachedProperties(QObject *owner) { return new TextSize(owner); }

    QString part() const { return m_part; }
    void setPart(const QString &part);
    double scale() const { return m_scale; }

signals:
    void scaleChanged();

private:
    void update();

    QPointer<QQuickItem> m_item;
    QString m_part;      // this item's own name, mostly empty
    double m_scale = 1;
};

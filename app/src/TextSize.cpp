#include "TextSize.h"

#include <QQuickWindow>
#include "Theme.h"

TextSize::TextSize(QObject *owner) : QObject(owner), m_item(qobject_cast<QQuickItem *>(owner))
{
    if (!m_item) return;
    // In a window all of its parents are known, not before: a part is built from the inside out.
    connect(m_item, &QQuickItem::windowChanged, this, &TextSize::update);
    connect(Theme::instance(), &Theme::textSizesChanged, this, &TextSize::update);
    update();
}

void TextSize::setPart(const QString &part)
{
    if (part == m_part) return;
    m_part = part;
    update();
}

void TextSize::update()
{
    if (!m_item) return;
    QString part = m_part;
    for (QQuickItem *item = m_item->parentItem(); item && part.isEmpty(); item = item->parentItem())
        if (const auto *attached = qobject_cast<TextSize *>(qmlAttachedPropertiesObject<TextSize>(item, false))) part = attached->m_part;
    const double scale = Theme::instance()->textScale(part);
    if (scale == m_scale) return;
    m_scale = scale;
    emit scaleChanged();
}

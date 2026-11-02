// SPDX-License-Identifier: MIT

#include "coverloader.h"

#include "thumbnailcache.h"

#include <QImage>
#include <QPointer>

namespace Kobold::Widgets
{

namespace
{
constexpr int MaxCoverHeight = 240;
}

CoverLoader::CoverLoader(ThumbnailCache *cache, QObject *parent)
    : QObject(parent)
    , m_cache(cache)
{
}

QPixmap CoverLoader::cover(const QString &address)
{
    QString key = address;
    key.remove(QStringLiteral("image://komga/"));
    key = key.section(QLatin1Char('?'), 0, 0);
    if (key.isEmpty()) {
        return {};
    }
    if (const auto it = m_covers.constFind(key); it != m_covers.constEnd()) {
        return it.value();
    }
    if (m_pending.contains(key)) {
        return {};
    }
    m_pending.insert(key);

    const auto kind = key.section(QLatin1Char('/'), 0, 0) == QLatin1String("series") ? ThumbnailCache::Kind::Series : ThumbnailCache::Kind::Book;
    const QString id = key.section(QLatin1Char('/'), 1);
    QPointer<CoverLoader> self(this);
    const int generation = m_generation;
    m_cache->thumbnail(kind, id, [self, key, generation](const QByteArray &bytes) {
        if (!self || self->m_generation != generation) {
            return;
        }
        QImage image = QImage::fromData(bytes);
        if (image.height() > MaxCoverHeight) {
            image = image.scaledToHeight(MaxCoverHeight, Qt::SmoothTransformation);
        }
        self->m_pending.remove(key);
        // A missing cover stays a null pixmap: it is not asked for again.
        self->m_covers.insert(key, QPixmap::fromImage(image));
        Q_EMIT self->loaded();
    });
    return {};
}

void CoverLoader::clear()
{
    ++m_generation;
    m_covers.clear();
    m_pending.clear();
    Q_EMIT loaded();
}

} // namespace Kobold::Widgets

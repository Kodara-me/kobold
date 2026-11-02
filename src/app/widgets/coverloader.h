// SPDX-License-Identifier: MIT

#pragma once

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>

namespace Kobold
{
class ThumbnailCache;
}

namespace Kobold::Widgets
{

// Covers of Komga series and books for the views: asked from the thumbnail cache without
// blocking, kept scaled in memory.
class CoverLoader : public QObject
{
    Q_OBJECT

public:
    explicit CoverLoader(ThumbnailCache *cache, QObject *parent = nullptr);

    // The cover of "series/<id>" or "book/<id>" (or an "image://komga/..." address). A null
    // pixmap while it loads, or when there is none; loaded() is emitted once it is known.
    QPixmap cover(const QString &address);
    // Forgets what was loaded, after an edited shelf cover.
    void clear();

Q_SIGNALS:
    void loaded();

private:
    ThumbnailCache *m_cache;
    QHash<QString, QPixmap> m_covers;
    QSet<QString> m_pending;
    int m_generation = 0;
};

} // namespace Kobold::Widgets

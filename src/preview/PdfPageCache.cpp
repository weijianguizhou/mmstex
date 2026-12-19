#include "preview/PdfPageCache.h"

#include <algorithm>

namespace mmstex::pdf {

PageCache::PageCache(qint64 maxBytes)
    : m_maxBytes(qMax<qint64>(0, maxBytes))
{
}

void PageCache::setMaxBytes(qint64 maxBytes)
{
    m_maxBytes = qMax<qint64>(0, maxBytes);
}

const PageCacheEntry *PageCache::find(int page) const
{
    const auto it = m_entries.constFind(page);
    return it == m_entries.constEnd() ? nullptr : &it.value();
}

PageCacheEntry *PageCache::find(int page)
{
    const auto it = m_entries.find(page);
    return it == m_entries.end() ? nullptr : &it.value();
}

void PageCache::insert(int page, const QImage &image, double scale, qreal dpr, int token)
{
    remove(page);
    PageCacheEntry entry;
    entry.image = image;
    entry.scale = scale;
    entry.dpr = dpr;
    entry.token = token;
    entry.bytes = image.isNull() ? 0 : static_cast<qint64>(image.sizeInBytes());
    m_bytes += entry.bytes;
    m_entries.insert(page, std::move(entry));
}

void PageCache::remove(int page)
{
    const auto it = m_entries.find(page);
    if (it == m_entries.end())
        return;
    m_bytes -= it.value().bytes;
    m_entries.erase(it);
}

void PageCache::clear()
{
    m_entries.clear();
    m_bytes = 0;
}

QList<int> PageCache::pages() const
{
    return m_entries.keys();
}

QList<int> PageCache::selectEvictions(qint64 targetBytes, const QSet<int> &keep,
                                      const std::function<double(int)> &distance,
                                      int protectedPage) const
{
    QList<int> victims;
    if (m_bytes <= targetBytes)
        return victims;

    qint64 remaining = m_bytes;
    const auto byDistanceDescending = [&](int a, int b) {
        const double distanceA = distance ? distance(a) : 0.0;
        const double distanceB = distance ? distance(b) : 0.0;
        if (distanceA != distanceB)
            return distanceA > distanceB;
        return a > b;
    };

    const auto collect = [&](bool onlyKeep) {
        QList<int> candidates;
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
            const int page = it.key();
            if (page == protectedPage)
                continue;
            const bool isKeep = keep.contains(page);
            if (onlyKeep ? !isKeep : isKeep)
                continue;
            candidates.append(page);
        }
        std::sort(candidates.begin(), candidates.end(), byDistanceDescending);
        for (int page : candidates) {
            if (remaining <= targetBytes)
                break;
            remaining -= m_entries.value(page).bytes;
            victims.append(page);
        }
    };

    collect(false);
    if (remaining > targetBytes)
        collect(true);
    return victims;
}

int PageCache::evictToLimit(const QSet<int> &keep,
                            const std::function<double(int)> &distance,
                            int protectedPage)
{
    const QList<int> victims = selectEvictions(m_maxBytes, keep, distance, protectedPage);
    for (int page : victims)
        remove(page);
    return victims.size();
}

} // namespace mmstex::pdf

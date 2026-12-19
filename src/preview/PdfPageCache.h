#pragma once

#include <QImage>
#include <QList>
#include <QMap>
#include <QSet>

#include <functional>

namespace mmstex::pdf {

constexpr qint64 kDefaultCacheBytes = 128LL * 1024 * 1024;

struct PageCacheEntry {
    QImage image;
    double scale = 0.0;
    qreal dpr = 1.0;
    int token = -1;
    qint64 bytes = 0;
};

class PageCache {
public:
    explicit PageCache(qint64 maxBytes = kDefaultCacheBytes);

    void setMaxBytes(qint64 maxBytes);
    qint64 maxBytes() const { return m_maxBytes; }
    qint64 currentBytes() const { return m_bytes; }
    int count() const { return m_entries.size(); }
    bool contains(int page) const { return m_entries.contains(page); }
    const PageCacheEntry *find(int page) const;
    PageCacheEntry *find(int page);

    void insert(int page, const QImage &image, double scale, qreal dpr, int token);
    void remove(int page);
    void clear();
    QList<int> pages() const;

    // Returns candidates to drop until the remaining bytes are <= targetBytes.
    // Entries in `keep` are evicted only if dropping all non-kept entries is
    // not enough; `protectedPage` is never selected. Farther pages (larger
    // distance) are selected first.
    QList<int> selectEvictions(qint64 targetBytes, const QSet<int> &keep,
                               const std::function<double(int)> &distance,
                               int protectedPage = -1) const;

    int evictToLimit(const QSet<int> &keep,
                     const std::function<double(int)> &distance,
                     int protectedPage = -1);

private:
    QMap<int, PageCacheEntry> m_entries;
    qint64 m_bytes = 0;
    qint64 m_maxBytes = kDefaultCacheBytes;
};

} // namespace mmstex::pdf

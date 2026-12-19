#pragma once

#include <QString>

namespace sketchy {

enum class EntityNameMatch { None, Unfiltered, Contains, Prefix, Exact };

inline EntityNameMatch matchEntityName(const QString &name, const QString &query) {
    if (query.isEmpty())
        return EntityNameMatch::Unfiltered;
    if (name.compare(query, Qt::CaseInsensitive) == 0)
        return EntityNameMatch::Exact;
    if (name.startsWith(query, Qt::CaseInsensitive))
        return EntityNameMatch::Prefix;
    if (name.contains(query, Qt::CaseInsensitive))
        return EntityNameMatch::Contains;
    return EntityNameMatch::None;
}

} // namespace sketchy

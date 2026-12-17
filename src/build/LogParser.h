#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

namespace mmstex {

enum class IssueSeverity {
    Error,
    Warning
};

struct Issue {
    IssueSeverity severity = IssueSeverity::Error;
    QString file;
    int line = 0; // 0 means the diagnostic has no source location.
    QString message;
};

// Converts engine output into navigable diagnostics. This is intentionally a
// best-effort log parser, not a TeX parser. With -file-line-error, errors carry
// an exact file and line; warnings use "on input line N" when TeX prints it.
class LogParser {
public:
    static QVector<Issue> parse(const QString &log,
                                const QString &baseDirectory,
                                const QString &rootFile = QString());
};

} // namespace mmstex

Q_DECLARE_METATYPE(mmstex::Issue)


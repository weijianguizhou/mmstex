#pragma once

#include <QString>

namespace mmstex {

// Resolves which file should be compiled for the given source: follows
// "% !TeX root = ..." directives, then the file itself or a unique sibling
// containing \documentclass, then a unique \documentclass file in an ancestor
// directory whose \include/\input chain reaches the source. Falls back to the
// given file when nothing else matches.
QString detectProjectRoot(const QString &filePath);

} // namespace mmstex

#pragma once

#include <QString>
#include <QStringList>

namespace mmstex::texenv {

QStringList supportedEngines();
bool directoryHasEngine(const QString &directory);
bool directoryHasSyncTex(const QString &directory);

// Returns the first candidate directory that contains at least one supported
// TeX engine, or an empty string when none is usable.
QString findTexBinDirectory(const QStringList &candidates);

// Common install locations derived from drives, environment variables and
// MiKTeX/TeX Live directory layouts. Does not modify the environment.
QStringList autoDetectCandidates();

// Prepends a directory to this process's PATH (child processes inherit it);
// does not touch user/system environment variables on disk.
void prependProcessPath(const QString &directory);

} // namespace mmstex::texenv

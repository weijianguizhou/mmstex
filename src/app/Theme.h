#pragma once

#include <QIcon>
#include <QString>

class QApplication;

namespace mmstex::theme {

void apply(QApplication &application);
QString styleSheet();

QIcon icon(const QString &name);
QIcon texFileIcon();
QIcon folderIcon();
QIcon genericFileIcon();
QIcon fileIconForPath(const QString &path);

} // namespace mmstex::theme

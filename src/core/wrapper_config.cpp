#include "wrapper_config.h"

namespace kairn {

WrapperConfig WrapperConfigEditor::parseFile(const QString &path) {
    WrapperConfig cfg;
    cfg.filePath = path;
    return cfg;
}

WrapperConfig WrapperConfigEditor::parseContent(const QString &, const QString &filePath) {
    WrapperConfig cfg;
    cfg.filePath = filePath;
    return cfg;
}

QString WrapperConfigEditor::rewriteArrays(const QString &originalContent, const QStringList &, const QStringList &,
                                           QString *) {
    return originalContent;
}

QString WrapperConfigEditor::diffPreview(const QString &, const QString &) { return {}; }

bool WrapperConfigEditor::validateShellSyntax(const QString &, QString *) { return false; }

bool WrapperConfigEditor::applyAtomically(const QString &, const QStringList &, const QStringList &, const QString &,
                                          QString *error) {
    if (error)
        *error = QStringLiteral("Not implemented yet.");
    return false;
}

} // namespace kairn

// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "LocalFiles.h"

#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <QVariantList>
#include <algorithm>
#include <optional>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Kwi::LocalFiles
{
namespace
{
constexpr qsizetype MaxEntries = 1000;

QVariantMap failure(const QString &error, bool conflict = false)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}, {QStringLiteral("conflict"), conflict}};
}

std::optional<QByteArray> readSmallFile(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.isSymLink() || !info.isFile() || info.size() > MaxPreviewBytes) {
        return std::nullopt;
    }
    QFile file(path);
#ifdef Q_OS_UNIX
    // Open the actual object without following the final link or blocking on
    // a raced FIFO/device. Recheck type after open.
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return std::nullopt;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > MaxPreviewBytes
        || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return std::nullopt;
    }
#else
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
#endif
    const auto bytes = file.read(MaxPreviewBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > MaxPreviewBytes || !file.atEnd()) {
        return std::nullopt;
    }
    return bytes;
}

QString revision(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool validText(const QString &value)
{
    for (const auto c : value) {
        if ((c.unicode() < 0x20 && c != QLatin1Char('\n') && c != QLatin1Char('\t') && c != QLatin1Char('\r'))
            || (c.unicode() >= 0x7f && c.unicode() <= 0x9f)) {
            return false;
        }
    }
    return true;
}

struct Content {
    QString text;
    bool bom{};
    bool crlf{};
    bool mixed{};
};

std::optional<Content> decode(const QByteArray &bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QString text = decoder(bytes);
    if (decoder.hasError() || !validText(text)) {
        return std::nullopt;
    }
    Content result;
    result.bom = bytes.startsWith("\xef\xbb\xbf");
    result.crlf = text.contains(QStringLiteral("\r\n"));
    result.mixed = result.crlf && text.count(QStringLiteral("\r\n")) != text.count(QLatin1Char('\n'));
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    result.mixed |= text.contains(QLatin1Char('\r'));
    result.text = text;
    return result;
}

std::optional<QByteArray> encode(const QString &text, bool crlf, bool bom)
{
    if (text.size() > MaxPreviewBytes || !text.isValidUtf16() || !validText(text) || text.contains(QLatin1Char('\r'))) {
        return std::nullopt;
    }
    QString output = text;
    if (crlf) {
        output.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    }
    QByteArray encoded = output.toUtf8();
    if (bom) {
        encoded.prepend("\xef\xbb\xbf");
    }
    if (encoded.size() > MaxPreviewBytes) {
        return std::nullopt;
    }
    return encoded;
}
}

QVariantMap list(const QString &directory, bool hidden)
{
    const QFileInfo dir(directory);
    if (!dir.isAbsolute() || !dir.isDir() || !dir.isReadable()) {
        return failure(i18n("Choose a readable local directory."));
    }
    const QString path = dir.canonicalFilePath();
    if (path.isEmpty()) {
        return failure(i18n("The directory is no longer available."));
    }
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
    if (hidden) {
        filters |= QDir::Hidden;
    }
    QDirIterator it(path, filters);
    QVariantList records;
    while (it.hasNext() && records.size() < MaxEntries) {
        it.next();
        const auto fi = it.fileInfo();
        records.append(QVariantMap{
            {QStringLiteral("name"), fi.fileName()}, {QStringLiteral("path"), fi.absoluteFilePath()},
            {QStringLiteral("directory"), fi.isDir()}, {QStringLiteral("link"), fi.isSymLink()},
            {QStringLiteral("previewable"), fi.isFile() && !fi.isSymLink() && fi.size() <= MaxPreviewBytes},
            {QStringLiteral("size"), fi.size()}});
    }
    const bool truncated = it.hasNext();
    std::ranges::sort(records, [](const QVariant &left, const QVariant &right) {
        const auto a = left.toMap();
        const auto b = right.toMap();
        if (a.value(QStringLiteral("directory")) != b.value(QStringLiteral("directory"))) {
            return a.value(QStringLiteral("directory")).toBool();
        }
        return QString::localeAwareCompare(a.value(QStringLiteral("name")).toString(), b.value(QStringLiteral("name")).toString()) < 0;
    });
    QDir parent(path);
    (void)parent.cdUp();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("path"), path}, {QStringLiteral("parent"), parent.absolutePath()},
            {QStringLiteral("entries"), records}, {QStringLiteral("truncated"), truncated}};
}

QVariantMap preview(const QString &path)
{
    const auto bytes = readSmallFile(path);
    if (!bytes) {
        return failure(i18n("Preview requires a readable, regular, non-symlink file of at most 128 KiB."));
    }
    const auto content = decode(*bytes);
    if (!content) {
        return failure(i18n("Only UTF-8 text is supported by the integrated preview."));
    }
    return {{QStringLiteral("ok"), true}, {QStringLiteral("text"), content->text}, {QStringLiteral("revision"), revision(*bytes)},
            {QStringLiteral("crlf"), content->crlf}, {QStringLiteral("bom"), content->bom},
            {QStringLiteral("editable"), !content->mixed && QFileInfo(path).isWritable()}};
}

QVariantMap saveCopy(const QString &source, const QString &name, const QString &text, bool crlf, bool bom)
{
    const QFileInfo original(source);
    if (!original.isAbsolute() || original.fileName().isEmpty() || name == original.fileName()
        || name.isEmpty() || name.size() > 255 || name.trimmed() != name || name == QLatin1String(".")
        || name == QLatin1String("..") || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1Char(':')) || !name.isValidUtf16()
        || std::ranges::any_of(name, [](QChar c) { return !c.isPrint(); })) {
        return failure(i18n("Enter a different filename without directory separators."));
    }
    const auto encoded = encode(text, crlf, bom);
    if (!encoded) {
        return failure(i18n("Use UTF-8 text up to 128 KiB without control characters."));
    }
    const auto folder = original.absoluteDir();
    const auto target = folder.filePath(name);
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
        return failure(i18n("That name is already in use. Choose another filename."));
    }
    // Stage beside the original. QFile rename refuses an existing destination.
    QTemporaryFile copy(folder.filePath(QStringLiteral(".kwing-edit-XXXXXX")));
    if (!copy.open() || !copy.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || copy.write(*encoded) != encoded->size() || !copy.flush()) {
        return failure(i18n("Cannot write a new copy in this folder. Your draft is still open."));
    }
    copy.close();
    if (!copy.rename(target)) {
        return failure(i18n("Cannot create the copy. Check the filename and folder permissions."));
    }
    copy.setAutoRemove(false);
    return {{QStringLiteral("ok"), true}, {QStringLiteral("path"), target},
            {QStringLiteral("revision"), revision(*encoded)}};
}

QVariantMap save(const QString &path, const QString &expectedRevision, const QString &text)
{
    const auto bytes = readSmallFile(path);
    if (!bytes || revision(*bytes) != expectedRevision) {
        return failure(i18n("The file changed or disappeared since preview. Compare versions or save a new copy."), true);
    }
    const auto content = decode(*bytes);
    if (!content || content->mixed || QFileInfo(path).isSymLink() || !QFileInfo(path).isWritable()) {
        return failure(i18n("This file is not supported for inline editing."));
    }
    const auto encoded = encode(text, content->crlf, content->bom);
    if (!encoded) {
        return failure(i18n("Use UTF-8 text up to 128 KiB without control characters."));
    }
    QSaveFile file(path);
    // Never fall back to partially overwriting an original.
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(*encoded) != encoded->size()) {
        return failure(i18n("Could not write the temporary file."));
    }
    const auto latest = readSmallFile(path);
    if (!latest || revision(*latest) != expectedRevision) {
        file.cancelWriting();
        return failure(i18n("The original file changed during editing. No changes were saved."), true);
    }
    if (!file.commit()) {
        return failure(i18n("Could not atomically replace the original file."));
    }
    return {{QStringLiteral("ok"), true}, {QStringLiteral("revision"), revision(*encoded)}};
}
}

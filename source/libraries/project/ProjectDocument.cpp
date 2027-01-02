#include "ProjectDocument.h"

#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QTemporaryFile>
#include <utility>

namespace {
bool fail(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}
}

bool ProjectDocument::isAsciiProject(const QByteArray& prefix)
{
    const auto newline = prefix.indexOf('\n');
    const QByteArray header = prefix.left(newline < 0 ? prefix.size() : newline).trimmed();
    return header.startsWith("#Inventor V") && header.endsWith(" ascii");
}

bool ProjectDocument::parse(const QByteArray& bytes, QString* error)
{
    if (!isAsciiProject(bytes))
        return fail(error, "Expected an Inventor ASCII project header.");

    // Build transactionally. A failed parse must not discard the current
    // authored document. Keep offsets instead of copying each field's text.
    std::vector<Block> blocks;
    std::vector<std::size_t> roots;
    std::vector<std::size_t> stack;
    bool inString = false;
    bool inComment = false;
    bool escaped = false;
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        const char c = bytes.at(i);
        if (c == '\0')
            return fail(error, "Unexpected NUL in ASCII project.");
        if (inComment) {
            if (c == '\n' || c == '\r')
                inComment = false;
            continue;
        }
        if (inString) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == '"')
                inString = false;
            continue;
        }
        if (c == '#') {
            inComment = true;
        } else if (c == '"') {
            inString = true;
        } else if (c == '{' || c == '[') {
            const auto index = blocks.size();
            blocks.push_back({i, 0, c, {}});
            if (stack.empty())
                roots.push_back(index);
            else
                blocks[stack.back()].children.push_back(index);
            stack.push_back(index);
        } else if (c == '}' || c == ']') {
            if (stack.empty() || blocks[stack.back()].delimiter != (c == '}' ? '{' : '['))
                return fail(error, QString("Unmatched delimiter at byte %1.").arg(i));
            blocks[stack.back()].end = i + 1;
            stack.pop_back();
        }
    }
    if (inString || !stack.empty())
        return fail(error, "Unterminated string or block in ASCII project.");
    if (roots.empty())
        return fail(error, "ASCII project contains no authored blocks.");

    m_bytes = bytes;
    m_blocks = std::move(blocks);
    m_roots = std::move(roots);
    m_valid = true;
    if (error)
        error->clear();
    return true;
}

bool ProjectDocument::read(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, file.errorString());
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return fail(error, file.errorString());
    if (!parse(bytes,error)) return false;
    m_assetDirectory=QFileInfo(path).absolutePath();
    return true;
}

bool ProjectDocument::replaceBlock(std::size_t index, const QByteArray& replacement, QString* error)
{
    if (!m_valid || index >= m_blocks.size())
        return fail(error, "Unknown authored block.");
    const auto& original = m_blocks[index];
    const QByteArray header("#Inventor V2.1 ascii\n");
    ProjectDocument fragment;
    if (!fragment.parse(header + replacement, error))
        return false;
    if (fragment.roots().size() != 1)
        return fail(error, "Expected exactly one replacement block.");
    const auto& block = fragment.blocks().at(fragment.roots().front());
    if (block.delimiter != original.delimiter || block.begin != header.size() ||
        block.end != header.size() + replacement.size())
        return fail(error, "Replacement must contain a complete matching block.");
    QByteArray candidate = m_bytes;
    candidate.replace(original.begin, original.end - original.begin, replacement);
    return parse(candidate, error);
}

bool ProjectDocument::write(const QString& path, bool replaceExisting, QString* error) const
{
    if (!m_valid)
        return fail(error, "No valid authored document to write.");
    if (!replaceExisting) {
        const QFileInfo target(path);
        if (target.exists())
            return fail(error, "Destination already exists.");
        QTemporaryFile temporary(target.absoluteDir().filePath(".tonatiuhpp-project-XXXXXX"));
        if (!temporary.open())
            return fail(error, temporary.errorString());
        if (temporary.write(m_bytes) != m_bytes.size() || !temporary.flush())
            return fail(error, temporary.errorString());
        temporary.close();
        if (!temporary.rename(target.absoluteFilePath()))
            return fail(error, temporary.errorString());
        temporary.setAutoRemove(false);
        if (error)
            error->clear();
        return true;
    }
    // Atomic replacement, never fall back to truncating the destination.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, file.errorString());
    if (file.write(m_bytes) != m_bytes.size()) {
        file.cancelWriting();
        return fail(error, file.errorString());
    }
    if (!file.commit())
        return fail(error, file.errorString());
    if (error)
        error->clear();
    return true;
}

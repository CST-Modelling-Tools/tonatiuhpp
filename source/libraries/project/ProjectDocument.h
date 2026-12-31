#pragma once

#include <QByteArray>
#include <QString>
#include <vector>
#include "libraries/TonatiuhLibraries.h"

// Lossless, Coin-independent representation of an Inventor ASCII project.
// Offsets refer to the owned original bytes; block nesting is independent
// of the legacy node factory. Unknown fields and references are preserved.
class TONATIUH_LIBRARIES ProjectDocument
{
public:
    struct Block
    {
        qsizetype begin;
        qsizetype end; // one past the closing delimiter
        char delimiter;
        std::vector<std::size_t> children;
    };

    static bool isAsciiProject(const QByteArray& prefix);
    bool parse(const QByteArray& bytes, QString* error = nullptr);
    bool read(const QString& path, QString* error = nullptr);
    bool write(const QString& path, bool replaceExisting, QString* error = nullptr) const;
    // Replace one complete brace/bracket block without rewriting any
    // unrelated fields. This is a structural edit, not semantic validation.
    bool replaceBlock(std::size_t index, const QByteArray& replacement, QString* error = nullptr);


    const QString& assetDirectory() const { return m_assetDirectory; }
    void setAssetDirectory(const QString& path) { m_assetDirectory=path; }
    bool isValid() const { return m_valid; }
    const QByteArray& bytes() const { return m_bytes; }
    const std::vector<Block>& blocks() const { return m_blocks; }
    const std::vector<std::size_t>& roots() const { return m_roots; }

private:
    QByteArray m_bytes;
    QString m_assetDirectory;
    std::vector<Block> m_blocks;
    std::vector<std::size_t> m_roots;
    bool m_valid = false;
};

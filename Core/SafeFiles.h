#pragma once

#include <juce_core/juce_core.h>

// Reading and writing the products' own files (projects, looks, banks, DAW
// state) when the file may have come from someone else.
//
// XML: JUCE's parser expands the entities a document declares in its own DTD,
// recursively, and can read an external entity from a file beside the one
// being parsed. A crafted file could so grow to gigabytes on open, or pull a
// neighbouring file's text into the tree. None of the products' files has a
// DTD, so a document with one is refused before it reaches the parser, and
// files are size-limited before they are read.
namespace SafeFiles
{
inline constexpr juce::int64 maximumProjectBytes = 256 * 1024 * 1024;
inline constexpr juce::int64 maximumLookBytes = 4 * 1024 * 1024;
// A project stores six bits per character. Host state is already binary and
// may legitimately be larger than the payload that fits in a project file.
inline constexpr size_t maximumDecodedBytes = (size_t)maximumProjectBytes * 3 / 4;
inline constexpr int maximumHostStateBytes = 256 * 1024 * 1024;

inline bool validHostStateSize(const void* data, int bytes)
{
    return data != nullptr && bytes > 0 && bytes <= maximumHostStateBytes;
}

// MemoryBlock's format is a decimal byte count, a dot, then JUCE's own
// unpadded alphabet. Its decoder allocates from the prefix before reading
// the body, so validate both first, without making a second body string.
inline bool decodeProjectState(const juce::String& text, juce::MemoryBlock& state)
{
    const char* p = text.toRawUTF8();
    size_t bytes = 0;
    while (*p >= '0' && *p <= '9')
    {
        bytes = bytes * 10 + (size_t)(*p++ - '0');
        if (bytes > maximumDecodedBytes) return false;
    }
    if (bytes == 0 || *p++ != '.') return false;
    const size_t chars = (bytes * 8 + 5) / 6;
    for (size_t i = 0; i < chars; ++i)
    {
        const auto c = *p++;
        if (c != '.' && c != '+' && !(c >= 'A' && c <= 'Z') &&
            !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) return false;
    }
    return *p == 0 && state.fromBase64Encoding(text);
}

inline bool hasDocumentType(const juce::String& text)
{
    return text.containsIgnoreCase("<!DOCTYPE") || text.containsIgnoreCase("<!ENTITY");
}

inline std::unique_ptr<juce::XmlElement> parseXml(const juce::String& text)
{
    if (text.isEmpty() || hasDocumentType(text)) return nullptr;
    return juce::XmlDocument::parse(text);
}

inline std::unique_ptr<juce::XmlElement> parseXml(const juce::File& file, juce::int64 maximumBytes = maximumProjectBytes)
{
    if (!file.existsAsFile() || file.getSize() > maximumBytes) return nullptr;
    return parseXml(file.loadFileAsString());
}

// Plug-in state as AudioProcessor::copyXmlToBinary writes it (from a DAW
// session or a project file): XML text after a short header. True when that
// text declares a DTD, which the products never write.
inline bool stateHasDocumentType(const void* data, size_t size)
{
    if (data == nullptr || size == 0) return false;
    const auto* bytes = static_cast<const char*>(data);
    const auto contains = [&](const char* word)
    {
        const size_t length = std::strlen(word);
        if (size < length) return false;
        for (size_t i = 0; i + length <= size; ++i)
            if (bytes[i] == '<' && bytes[i + 1] == '!' && juce::String(bytes + i, length).equalsIgnoreCase(word)) return true;
        return false;
    };
    return contains("<!DOCTYPE") || contains("<!ENTITY");
}

// Writes beside the destination and swaps the finished file in, so a crash
// or a full disk leaves the previous file whole.
inline bool writeTextAtomically(const juce::File& file, const juce::String& text)
{
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithText(text, false, false, "\n")) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

inline bool writeXmlAtomically(const juce::File& file, const juce::XmlElement& xml)
{
    juce::TemporaryFile temporary(file);
    if (!xml.writeTo(temporary.getFile())) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

inline bool writeDataAtomically(const juce::File& file, const void* data, size_t size)
{
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithData(data, size)) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

// A path on another computer (\\server\share on Windows, a mounted network
// volume's UNC form). Opening one named by a file from someone else makes the
// computer contact that server, so the products do not follow such paths out
// of a project on their own.
inline bool isNetworkPath(const juce::String& path)
{
    // Windows accepts either separator, including mixed and device prefixes.
    const auto separator = [](juce::juce_wchar c) { return c == '/' || c == '\\'; };
    return (separator(path[0]) && separator(path[1])) || path.startsWithIgnoreCase("file:");
}

inline bool localAsset(const juce::String& path)
{
    return !isNetworkPath(path) && juce::File::isAbsolutePath(path);
}
}

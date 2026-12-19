#pragma once

#include <JuceHeader.h>
#include <array>
#include <cstring>
#include <juce_cryptography/juce_cryptography.h>

namespace primo::bundle {
inline constexpr char magic[] = "PRIMO-BUNDLE-1";
inline constexpr size_t maxAsset = 64 * 1024 * 1024;
inline constexpr size_t maxState = 1024 * 1024;
inline constexpr size_t maxBundle = 192 * 1024 * 1024;
inline const std::array<juce::Identifier, 5> keys { "nam0", "nam1", "nam2", "nam3", "irPath" };

inline bool writeEntry(juce::OutputStream& out, const juce::MemoryBlock& bytes)
{
    if (!out.writeInt(static_cast<int>(bytes.getSize())))
        return false;
    if (bytes.isEmpty())
        return true;
    const auto hash = juce::SHA256(bytes).getRawData();
    return out.write(hash.getData(), hash.getSize())
        && out.write(bytes.getData(), bytes.getSize());
}

inline bool readEntry(juce::InputStream& in, juce::MemoryBlock& bytes, size_t limit)
{
    if (in.getTotalLength() - in.getPosition() < 4)
        return false;
    const int size = in.readInt();
    if (size < 0 || static_cast<size_t>(size) > limit)
        return false;
    if (size == 0) {
        bytes.reset();
        return true;
    }
    std::array<char, 32> stored{};
    if (in.getTotalLength() - in.getPosition() < size + static_cast<int>(stored.size()))
        return false;
    if (in.read(stored.data(), static_cast<int>(stored.size())) != static_cast<int>(stored.size()))
        return false;
    bytes.setSize(static_cast<size_t>(size));
    return in.read(bytes.getData(), size) == size
        && juce::SHA256(bytes).getRawData().matches(stored.data(), stored.size());
}

inline bool save(const juce::File& destination, const juce::MemoryBlock& state,
                 const std::array<juce::File, 5>& sources)
{
    if (state.isEmpty() || state.getSize() > maxState)
        return false;
    juce::TemporaryFile temp(destination);
    {
        juce::FileOutputStream stream(temp.getFile());
        if (!stream.openedOk() || !stream.write(magic, sizeof(magic)) || !writeEntry(stream, state))
            return false;
        for (const auto& source : sources) {
            juce::MemoryBlock bytes;
            if (source != juce::File{} &&
                (!source.existsAsFile() || source.getSize() <= 0 ||
                 source.getSize() > static_cast<juce::int64>(maxAsset) ||
                 !source.loadFileAsData(bytes) || bytes.isEmpty() || bytes.getSize() > maxAsset))
                return false;
            if (stream.getPosition() + static_cast<juce::int64>(bytes.getSize()) + 36 > static_cast<juce::int64>(maxBundle)
                || !writeEntry(stream, bytes))
                return false;
        }
        stream.flush();
        if (stream.getStatus().failed())
            return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

inline bool read(const juce::File& source, juce::MemoryBlock& state, std::array<juce::MemoryBlock, 5>& assets)
{
    juce::FileInputStream stream(source);
    if (!stream.openedOk() || stream.getTotalLength() > static_cast<juce::int64>(maxBundle))
        return false;
    std::array<char, sizeof(magic)> header{};
    if (stream.read(header.data(), static_cast<int>(header.size())) != static_cast<int>(header.size())
        || !std::equal(header.begin(), header.end(), std::begin(magic))
        || !readEntry(stream, state, maxState) || state.isEmpty())
        return false;
    for (auto& asset : assets)
        if (!readEntry(stream, asset, maxAsset))
            return false;
    return stream.getPosition() == stream.getTotalLength();
}

inline bool restoreAssets(juce::ValueTree& tree, const std::array<juce::MemoryBlock, 5>& assets,
                          const juce::File& directory)
{
    for (size_t i = 0; i < assets.size(); ++i) {
        tree.removeProperty(keys[i], nullptr);
        tree.removeProperty(i < 4 ? juce::Identifier("namRelative" + juce::String(static_cast<int>(i)))
                                  : juce::Identifier("irRelative"), nullptr);
        const juce::Identifier nameKey("bundleName" + juce::String(static_cast<int>(i)));
        auto name = juce::File::createLegalFileName(tree.getProperty(nameKey).toString()).trim().substring(0, 100);
        tree.removeProperty(nameKey, nullptr);
        const auto& asset = assets[i];
        if (asset.isEmpty())
            continue;
        const juce::SHA256 hash(asset);
        auto folder=directory.getChildFile(hash.toHexString());
        if (folder.createDirectory().failed())
            return false;
        if (name.isEmpty() || name.containsOnly(". "))
            name = "Asset";
        const bool aiff = asset.getSize() >= 4 && std::memcmp(asset.getData(), "FORM", 4) == 0;
        const auto extension = i < 4 ? ".nam" : (aiff ? ".aiff" : ".wav");
        auto file = folder.getChildFile("asset-" + name + extension);
        if (!file.existsAsFile() || file.getSize() != static_cast<juce::int64>(asset.getSize())
            || juce::SHA256(file) != hash) {
            if (!file.replaceWithData(asset.getData(), asset.getSize()))
                return false;
        }
        tree.setProperty(keys[i], file.getFullPathName(), nullptr);
    }
    return true;
}
}

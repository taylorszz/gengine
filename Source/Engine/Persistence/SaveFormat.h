//
// Helpers for detecting and validating GK3 save file formats.
//
#pragma once
#include <cstdint>

#include "BinaryReader.h"

enum class SaveFileFormat : uint8_t
{
    GEngine,
    RetailGK3,
};

inline SaveFileFormat DetectSaveFormatFromSaveId(const char saveId[4])
{
    // Original GK3 used mixed-case "Save"; gengine uses "SAVE".
    if(saveId[0] == 'S' && saveId[1] == 'a' && saveId[2] == 'v' && saveId[3] == 'e')
    {
        return SaveFileFormat::RetailGK3;
    }
    return SaveFileFormat::GEngine;
}

inline uint32_t GetPersistHeaderOffset(int32_t saveHeaderSize)
{
    // saveHeaderSize is the number of bytes in the header body that follow the first 16 bytes
    // (product id, save id, save version, and this size field).
    return 16 + static_cast<uint32_t>(saveHeaderSize);
}

// Original GK3 writes a null terminator after string payload bytes (not counted in the length prefix).
inline void SkipOptionalNullTerminator(BinaryReader* reader)
{
    if(reader == nullptr || !reader->CanRead())
    {
        return;
    }

    const uint32_t pos = reader->GetPosition();
    if(reader->ReadByte() == 0)
    {
        return;
    }

    reader->Seek(pos);
}

inline std::string ReadSummaryString(BinaryReader* reader, SaveFileFormat format)
{
    std::string value = reader->ReadString32();
    if(format == SaveFileFormat::RetailGK3)
    {
        SkipOptionalNullTerminator(reader);
    }
    return value;
}

// Original GK3 summary blocks omit the leading saveVersion int32 that gengine writes.
// Returns the user description length field and leaves the reader positioned after it.
inline bool ReadPersistDescriptionLength(BinaryReader* reader, uint32_t& descriptionLength)
{
    if(reader == nullptr || !reader->CanRead())
    {
        return false;
    }

    const uint32_t startPos = reader->GetPosition();
    const uint32_t firstValue = reader->ReadUInt();

    // gengine format: saveVersion (1) followed by description length.
    if(firstValue == 1)
    {
        const uint32_t maybeDescriptionLength = reader->ReadUInt();
        if(maybeDescriptionLength <= 256)
        {
            descriptionLength = maybeDescriptionLength;
            return true;
        }
    }
    // Original GK3 format: description length is the first field.
    else if(firstValue > 0 && firstValue <= 256)
    {
        descriptionLength = firstValue;
        reader->Seek(startPos + 4);
        return true;
    }

    reader->Seek(startPos);
    return false;
}

// Peek at the upcoming bytes to see if they look like a PersistHeader (save summary + thumbnail size).
// Does not consume any data from the reader.
inline bool LooksLikePersistHeader(BinaryReader* reader, SaveFileFormat format)
{
    if(reader == nullptr || !reader->CanRead())
    {
        return false;
    }

    const uint32_t startPos = reader->GetPosition();

    uint32_t descriptionLength = 0;
    if(!ReadPersistDescriptionLength(reader, descriptionLength))
    {
        reader->Seek(startPos);
        return false;
    }

    reader->Skip(descriptionLength);
    if(format == SaveFileFormat::RetailGK3)
    {
        SkipOptionalNullTerminator(reader);
    }

    const uint32_t locationLength = reader->ReadUInt();
    if(locationLength > 256)
    {
        reader->Seek(startPos);
        return false;
    }
    reader->Skip(locationLength);
    if(format == SaveFileFormat::RetailGK3)
    {
        SkipOptionalNullTerminator(reader);
    }

    const uint32_t timeblockLength = reader->ReadUInt();
    if(timeblockLength > 64)
    {
        reader->Seek(startPos);
        return false;
    }
    reader->Skip(timeblockLength);
    if(format == SaveFileFormat::RetailGK3)
    {
        SkipOptionalNullTerminator(reader);
    }

    // score, maxScore, cdNumber
    reader->Skip(12);

    const uint32_t thumbnailSize = reader->ReadUInt();
    if(thumbnailSize > 1024 * 1024)
    {
        reader->Seek(startPos);
        return false;
    }

    reader->Seek(startPos);
    return true;
}

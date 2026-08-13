//
// Clark Kromenaker
//
// Data stored at the beginning of a save file.
// Mostly bookkeeping, save file summary, and thumbnail.
//
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "PersistState.h"
#include "PNGCodec.h"
#include "SaveFormat.h"
#include "Texture.h"
#include "TextEncode.h"

struct SaveHeader
{
    // Constants for identifying the save file.
    char productId[4] = { 'G', 'K', '3', '!' };
    char saveId[4] = { 'S', 'A', 'V', 'E' };

    // Save file version.
    int32_t saveVersion = 4;

    // Size of this header (after this point); always 232.
    int32_t saveHeaderSize = 232;

    // A product version number; unused - always 65536
    int32_t productVersion = 65536;

    // An executable build number.
    int32_t exeBuildNumber = 1;

    // Config exe was built in. Known values are "Release" and "Production".
    std::string exeMode = "Production";

    // Screen width and height when save was made (why is this relevant?).
    int32_t screenWidth = 0;
    int32_t screenHeight = 0;

    // A number that starts at 1 and increments each time a save is made for the current game playthrough.
    int32_t sessionSerialId = 1;

    // Legacy engine fields present in original GK3 saves immediately after exeMode.
    uint8_t retailExeModeSuffix[8] = {};

    // Additional legacy bytes between exeMode suffix and session serial in original GK3 saves.
    uint8_t retailUnknown2[4] = {};

    // Four legacy bytes before the SYSTEMTIME-like date/time fields in original GK3 saves.
    uint8_t retailUnknown1[4] = {};

    uint16_t year = 0;
    uint16_t month = 0;
    uint16_t dayOfWeek = 0;
    uint16_t day = 0;
    uint16_t hour = 0;
    uint16_t minute = 0;
    uint16_t second = 0;
    uint16_t milliseconds = 0;

    // Name of the machine the save was made on, 32 chars max.
    char machineName[32] = "UNKNOWN-MACHINE";

    // Name of the user logged in when the save as made, 32 chars max.
    char userName[32] = "UNKNOWN-USER";

    // Copyright message.
    char copyright[100] = "Copyright © 1999 Sierra Studios. All rights reserved.";

    // Which on-disk header layout was used to read this save.
    SaveFileFormat fileFormat = SaveFileFormat::GEngine;

    // Whether the reader is positioned at a plausible PersistHeader after loading.
    bool persistHeaderLooksValid = false;

    void ReadHeaderBody(PersistState& ps, SaveFileFormat format)
    {
        ps.Xfer("ProductVersion", productVersion);
        ps.Xfer("Executable Build", exeBuildNumber);
        ps.Xfer("Executable Mode", exeMode);

        if(format == SaveFileFormat::RetailGK3)
        {
            ps.Xfer("Retail Exe Mode Suffix", retailExeModeSuffix, 8);
            ps.Xfer("Retail Unknown 2", retailUnknown2, 4);
            ps.Xfer("Session Serial ID", sessionSerialId);
            ps.Xfer("Retail Unknown 1", retailUnknown1, 4);
        }
        else
        {
            ps.Xfer("Screen Width", screenWidth);
            ps.Xfer("Screen Height", screenHeight);
            ps.Xfer("Session Serial ID", sessionSerialId);
        }

        ps.Xfer("Year", year);
        ps.Xfer("Month", month);
        ps.Xfer("DayOfWeek", dayOfWeek);
        ps.Xfer("Day", day);
        ps.Xfer("Hour", hour);
        ps.Xfer("Minute", minute);
        ps.Xfer("Second", second);
        ps.Xfer("Milliseconds", milliseconds);

        ps.Xfer("Machine Name", machineName, 32);
        ps.Xfer("User Name", userName, 32);
        ps.Xfer("Copyright Text", copyright, 100);
    }

    void SeekToPersistHeader(PersistState& ps)
    {
        ps.GetBinaryReader()->Seek(GetPersistHeaderOffset(saveHeaderSize));
    }

    void OnPersist(PersistState& ps)
    {
        if(ps.IsSaving())
        {
            fileFormat = SaveFileFormat::GEngine;
            persistHeaderLooksValid = true;

            ps.Xfer("Product ID", productId, 4);
            ps.Xfer("Save ID", saveId, 4);
            ps.Xfer("Save Version", saveVersion);
            ps.Xfer("Save Header Size", saveHeaderSize);

            ReadHeaderBody(ps, SaveFileFormat::GEngine);
            return;
        }

        ps.Xfer("Product ID", productId, 4);
        ps.Xfer("Save ID", saveId, 4);
        ps.Xfer("Save Version", saveVersion);
        ps.Xfer("Save Header Size", saveHeaderSize);

        persistHeaderLooksValid = false;
        fileFormat = DetectSaveFormatFromSaveId(saveId);

        ReadHeaderBody(ps, fileFormat);

        if(fileFormat == SaveFileFormat::RetailGK3)
        {
            // Original saves always place the summary block at 16 + saveHeaderSize.
            SeekToPersistHeader(ps);
        }
        else
        {
            // gengine persist header immediately follows the serialized header fields.
            // saveHeaderSize matches the retail layout and is often larger than the actual gengine header.
            const uint32_t parsedOffset = ps.GetBinaryReader()->GetPosition();
            if(!LooksLikePersistHeader(ps.GetBinaryReader(), SaveFileFormat::GEngine))
            {
                SeekToPersistHeader(ps);
                if(!LooksLikePersistHeader(ps.GetBinaryReader(), SaveFileFormat::RetailGK3))
                {
                    ps.GetBinaryReader()->Seek(parsedOffset);
                }
            }
        }

        persistHeaderLooksValid =
            LooksLikePersistHeader(ps.GetBinaryReader(), SaveFileFormat::GEngine) ||
            LooksLikePersistHeader(ps.GetBinaryReader(), SaveFileFormat::RetailGK3);
    }
};

struct PersistHeader
{
    int32_t saveVersion = 1;

    // User-specified save description.
    std::string userDescription;

    // Location and timeblock for the save.
    std::string location;
    std::string timeblock;

    // Current and max score.
    int32_t score = 0;
    int32_t maxScore = 0;

    // Current CD number.
    int32_t cdNumber = 1;

    // The thumbnail. Owned by this struct.
    std::unique_ptr<Texture> thumbnailTexture = nullptr;

    void OnPersist(PersistState& ps, SaveFileFormat fileFormat = SaveFileFormat::GEngine)
    {
        if(ps.IsSaving())
        {
            ps.Xfer("GK3 Save Version", saveVersion);
            ps.Xfer("User Description", userDescription);
            ps.Xfer("Location", location);
            ps.Xfer("TimeBlock", timeblock);
        }
        else if(ps.IsLoading())
        {
            BinaryReader* reader = ps.GetBinaryReader();
            uint32_t descriptionLength = 0;
            if(ReadPersistDescriptionLength(reader, descriptionLength))
            {
                userDescription = reader->ReadString(descriptionLength);
                if(fileFormat == SaveFileFormat::RetailGK3)
                {
                    SkipOptionalNullTerminator(reader);
                }
            }

            location = ReadSummaryString(reader, fileFormat);
            timeblock = ReadSummaryString(reader, fileFormat);
        }

        ps.Xfer("Score", score);
        ps.Xfer("Max Score", maxScore);
        ps.Xfer("Last CD", cdNumber);

        // Guard against any invalid characters in the user description.
        if(ps.IsLoading())
        {
            userDescription = utf8::replace_invalid(userDescription, Utf8::kWhiteSquareCodePoint);
        }

        if(ps.IsSaving())
        {
            uint32_t thumbnailSize = 0;
            uint8_t* thumbnailBytes = nullptr;
            if(thumbnailTexture != nullptr)
            {
                PNG::ImageData imageData;
                imageData.width = thumbnailTexture->GetWidth();
                imageData.height = thumbnailTexture->GetHeight();
                imageData.bytesPerPixel = thumbnailTexture->GetBytesPerPixel();
                imageData.pixelData = thumbnailTexture->GetPixelData();

                static const size_t kPngScratchSize = 83886080;
                static uint8_t pngScratch[kPngScratchSize];

                PNG::Encode(imageData, pngScratch, kPngScratchSize, thumbnailSize);
                thumbnailBytes = pngScratch;
            }

            ps.Xfer("Thumbnail-size", thumbnailSize);
            ps.Xfer("Thumbnail", thumbnailBytes, thumbnailSize);
        }
        else if(ps.IsLoading())
        {
            static const uint32_t kMaxThumbnailSize = 1024 * 1024;

            uint32_t thumbnailSize = 0;
            ps.Xfer("Thumbnail-size", thumbnailSize);

            if(thumbnailSize > 0 && thumbnailSize <= kMaxThumbnailSize)
            {
                BinaryReader* reader = ps.GetBinaryReader();
                const uint32_t thumbnailStart = reader->GetPosition();
                const uint16_t fileIdentifier = reader->ReadUShort();
                reader->Seek(thumbnailStart);

                if(fileIdentifier == 0x5089)
                {
                    thumbnailTexture = std::unique_ptr<Texture>(new Texture(*reader));
                }
                else
                {
                    // Misaligned thumbnail metadata - skip the declared blob rather than attempting PNG decode.
                    reader->Skip(thumbnailSize);
                }
            }
        }
    }
};

#include "catch.hh"

#include "BinaryReader.h"
#include "SaveFormat.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
    void AppendInt32(std::vector<uint8_t>& bytes, int32_t value)
    {
        bytes.push_back(static_cast<uint8_t>(value & 0xFF));
        bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
    }

    void AppendUInt32(std::vector<uint8_t>& bytes, uint32_t value)
    {
        AppendInt32(bytes, static_cast<int32_t>(value));
    }

    void AppendString32(std::vector<uint8_t>& bytes, const char* value)
    {
        const uint32_t length = static_cast<uint32_t>(strlen(value));
        AppendUInt32(bytes, length);
        for(uint32_t i = 0; i < length; ++i)
        {
            bytes.push_back(static_cast<uint8_t>(value[i]));
        }
    }

    void AppendUInt16(std::vector<uint8_t>& bytes, uint16_t value)
    {
        bytes.push_back(static_cast<uint8_t>(value & 0xFF));
        bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    }
}

TEST_CASE("ReadPersistDescriptionLength accepts empty gengine description")
{
    std::vector<uint8_t> bytes;
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);

    BinaryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    uint32_t descriptionLength = 999;
    REQUIRE(ReadPersistDescriptionLength(&reader, descriptionLength));
    REQUIRE(descriptionLength == 0);
    REQUIRE(reader.GetPosition() == 8);
}

TEST_CASE("LooksLikePersistHeader accepts gengine summary with empty description")
{
    std::vector<uint8_t> bytes;
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);
    AppendString32(bytes, "R25");
    AppendString32(bytes, "110A");
    AppendInt32(bytes, 0);
    AppendInt32(bytes, 965);
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);

    BinaryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    REQUIRE(LooksLikePersistHeader(&reader, SaveFileFormat::GEngine));
}

TEST_CASE("LooksLikePersistHeader accepts gengine summary after compact save header")
{
    std::vector<uint8_t> bytes;

    // SaveHeader prefix
    bytes.push_back('G'); bytes.push_back('K'); bytes.push_back('3'); bytes.push_back('!');
    bytes.push_back('S'); bytes.push_back('A'); bytes.push_back('V'); bytes.push_back('E');
    AppendInt32(bytes, 4);
    AppendInt32(bytes, 232);

    AppendInt32(bytes, 65536);
    AppendInt32(bytes, 1);
    AppendString32(bytes, "Production");
    AppendInt32(bytes, 0);
    AppendInt32(bytes, 0);
    AppendInt32(bytes, 1);
    AppendUInt16(bytes, 2026);
    AppendUInt16(bytes, 8);
    AppendUInt16(bytes, 4);
    AppendUInt16(bytes, 13);
    AppendUInt16(bytes, 6);
    AppendUInt16(bytes, 59);
    AppendUInt16(bytes, 51);
    AppendUInt16(bytes, 566);

    const char machineName[32] = "UNKNOWN-MACHINE";
    bytes.insert(bytes.end(), machineName, machineName + 32);
    const char userName[32] = "UNKNOWN-USER";
    bytes.insert(bytes.end(), userName, userName + 32);
    const char copyright[100] = "Copyright";
    bytes.insert(bytes.end(), copyright, copyright + 100);

    // PersistHeader immediately follows the compact gengine header (not padded to saveHeaderSize).
    REQUIRE(bytes.size() == 230);
    AppendInt32(bytes, 1);
    AppendString32(bytes, "test");
    AppendString32(bytes, "R25");
    AppendString32(bytes, "110A");
    AppendInt32(bytes, 0);
    AppendInt32(bytes, 965);
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);

    BinaryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    REQUIRE(bytes.size() > 230);
    reader.Seek(230);
    REQUIRE(LooksLikePersistHeader(&reader, SaveFileFormat::GEngine));
}

TEST_CASE("LooksLikePersistHeader accepts gengine summary prefix")
{
    std::vector<uint8_t> bytes;
    AppendInt32(bytes, 1);
    AppendString32(bytes, "Test Save");
    AppendString32(bytes, "RC01");
    AppendString32(bytes, "303P");
    AppendInt32(bytes, 42);
    AppendInt32(bytes, 100);
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);

    BinaryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    REQUIRE(LooksLikePersistHeader(&reader, SaveFileFormat::GEngine));
    REQUIRE(reader.GetPosition() == 0);
}

TEST_CASE("LooksLikePersistHeader accepts original GK3 summary prefix")
{
    std::vector<uint8_t> bytes;
    AppendString32(bytes, "Start");
    bytes.push_back(0); // Original GK3 null terminator after string bytes.
    AppendString32(bytes, "r25");
    bytes.push_back(0);
    AppendString32(bytes, "110a");
    bytes.push_back(0);
    AppendInt32(bytes, 0);
    AppendInt32(bytes, 965);
    AppendInt32(bytes, 1);
    AppendUInt32(bytes, 0);

    BinaryReader reader(bytes.data(), static_cast<uint32_t>(bytes.size()));
    REQUIRE(LooksLikePersistHeader(&reader, SaveFileFormat::RetailGK3));
}

TEST_CASE("GetPersistHeaderOffset matches original GK3 saves")
{
    REQUIRE(GetPersistHeaderOffset(232) == 0xF8);
}

TEST_CASE("DetectSaveFormatFromSaveId distinguishes retail magic")
{
    const char retailId[] = { 'S', 'a', 'v', 'e' };
    const char gengineId[] = { 'S', 'A', 'V', 'E' };

    REQUIRE(DetectSaveFormatFromSaveId(retailId) == SaveFileFormat::RetailGK3);
    REQUIRE(DetectSaveFormatFromSaveId(gengineId) == SaveFileFormat::GEngine);
}

#include "iGecko.h"
#include "iGeckoMemory.h"
#include "xPad.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{
using namespace Gecko;

struct Fixture
{
    const char* id;
    iGeckoFormat format;
    iGeckoCodeStatus expected;
    const char* text;
};

const Fixture atlas[] = {
#include "gecko/atlas_data_test.inc"
};

int count = 0;
int failures = 0;

void expect(bool yes, const char* message)
{
    ++count;
    if (!yes)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

const Fixture& find(const char* id)
{
    for (const auto& fixture : atlas)
        if (std::strcmp(fixture.id, id) == 0)
            return fixture;
    std::abort();
}

U32 read(Memory& memory, U32 address, U32 width)
{
    Transaction transaction(memory, false);
    Effect effect;
    U32 value = 0;
    expect(transaction.read({ address }, width, value, effect), "registered image is readable");
    return value;
}

void write(Memory& memory, U32 address, U32 value)
{
    Transaction transaction(memory, false);
    Effect effect;
    U8 bytes[] = { U8(value >> 24), U8(value >> 16), U8(value >> 8), U8(value) };
    std::vector<Image> restores;
    if (!transaction.write({ address }, bytes, sizeof(bytes), effect))
        std::abort();
    transaction.commit(restores);
}

void activate(const char* text, iGeckoFormat format = IGECKO_FORMAT_AR)
{
    const iGeckoActiveCode code = { "test", text, format };
    iGeckoSetActive(&code, 1);
}

void activateFixture(const char* id)
{
    const Fixture& fixture = find(id);
    activate(fixture.text, fixture.format);
}

void checkAtlas()
{
    U32 reports = 0;
    for (const auto& fixture : atlas)
    {
        iGeckoLineReport lines[80];
        const auto result = iGeckoCheck(fixture.text, fixture.format, lines, 80);
        if (result.status != fixture.expected)
        {
            std::fprintf(stderr, "%s: expected %d, got %d\n", fixture.id, fixture.expected, result.status);
            for (S32 i = 0; i < std::min(result.lineCount, 80); ++i)
                std::fprintf(stderr, "  %d [%d] %s\n", lines[i].line, lines[i].status, lines[i].text);
        }
        expect(result.status == fixture.expected, fixture.id);
        reports += result.lineCount;
        if (!std::strcmp(fixture.id, "WA-25") || !std::strcmp(fixture.id, "WA-26") ||
            !std::strcmp(fixture.id, "WA-29"))
            expect(result.changesSave, "atlas code changes a saved field");
        if (!std::strcmp(fixture.id, "WA-58"))
            expect(result.appliesNextLoad, "fruit lifetime is read on scene load");
    }
    std::printf("Atlas: %zu codes, %u lines checked\n", sizeof(atlas) / sizeof(atlas[0]), reports);
}

void checkTables(Memory& memory)
{
    const struct
    {
        const char* id;
        U32 address;
        U32 expected;
    } cases[] = {
        { "WA-61-release", 0x80393178, 0 },
        { "WA-52-release", 0x803626B4, 0 },
        { "WA-53-release", 0x8036DBF0, 2 },
        { "WA-63-release", 0x803622C8, 1 },
        { "WA-64-release", 0x80361DD8, 7 },
    };
    for (const auto& entry : cases)
    {
        std::vector<U32> before;
        for (const Field& field : memory.fields)
        {
            if (field.flags & Table)
                before.push_back(read(memory, field.address, field.width));
        }
        activateFixture(entry.id);
        iGeckoGameTick(1.0f / 30);
        expect(read(memory, entry.address, 4) == entry.expected, entry.id);
        if (!std::strcmp(entry.id, "WA-63-release"))
            expect(read(memory, 0x803622CC, 4) == 0x40000000, "corrected Fogger prediction stays 2.0");
        iGeckoSetActive(nullptr, 0);
        size_t index = 0;
        for (const Field& field : memory.fields)
        {
            if (field.flags & Table)
                expect(read(memory, field.address, field.width) == before[index++], "table field restores exactly");
        }
    }

    activateFixture("WA-63");
    iGeckoGameTick(1.0f / 30);
    expect(read(memory, 0x803622CC, 4) == 0, "pasted Fogger code changes neighboring float");
    iGeckoSetActive(nullptr, 0);

    activateFixture("WA-62");
    iGeckoGameTick(1.0f / 30);
    expect(read(memory, 0x803931AC, 4) == 0, "pickup scale end marker remains zero");
    expect(read(memory, 0x803931B0, 4) == 0, "pickup scale end marker stays null");
    iGeckoSetActive(nullptr, 0);

    const U32 saved = read(memory, 0x80393178, 4);
    activate("04393178 8039314c");
    iGeckoGameTick(1.0f / 30);
    expect(read(memory, 0x80393178, 4) == 0x8039314c, "typed scale pointer round trips");
    iGeckoSetActive(nullptr, 0);
    expect(read(memory, 0x80393178, 4) == saved, "typed scale pointer restores");
}

void checkParser()
{
    iGeckoLineReport lines[8] = {};
    auto status = iGeckoCheck("[ActionReplay]\r\n$Test [author]\r\n*details\r\n"
                              " 024AE9E2\t00000006  # health\r\n",
                              IGECKO_FORMAT_UNKNOWN, lines, 8);
    expect(status.status == IGECKO_CODE_RUNS && status.format == IGECKO_FORMAT_AR &&
           status.lineCount == 1 && lines[0].line == 4, "INI header, descriptions and comments");
    status = iGeckoCheck("1234-ABCD-12345\n004AE55D 000000XX\n004AE559 0000000Z\n",
                         IGECKO_FORMAT_AR, lines, 2);
    expect(status.lineCount == 3 && lines[0].status == IGECKO_LINE_SYNTAX &&
           lines[1].status == IGECKO_LINE_SYNTAX, "encrypted, placeholders, malformed and truncated reports");
    status = iGeckoCheck("0A3A9760 00000300\n424B0AF0 00024100", IGECKO_FORMAT_UNKNOWN, nullptr, 0);
    expect(status.format == IGECKO_FORMAT_AR && status.status == IGECKO_CODE_RUNS, "AR type detection");
    status = iGeckoCheck("C20037C0 00000000", IGECKO_FORMAT_UNKNOWN, lines, 8);
    expect(status.format == IGECKO_FORMAT_GECKO && lines[0].status == IGECKO_LINE_NEEDS_PATCH,
           "Gecko type detection and assembly refusal");
    status = iGeckoCheck("004AE55D 00000002", IGECKO_FORMAT_UNKNOWN, nullptr, 0);
    expect(status.format == IGECKO_FORMAT_UNKNOWN, "ambiguous type needs explicit format");
    status = iGeckoCheck("004B2433 00000101", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "cross-section writes are refused atomically");
    status = iGeckoCheck("00394AB0 000000C8", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "costume model index above ten is refused");
    status = iGeckoCheck("04393178 8123ABCD", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "raw pointer value is refused");
    status = iGeckoCheck("0436DC5B 01000100", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "chest end marker cannot change");
    status = iGeckoCheck("0436DC5C 00000000", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "direct even-zero end-marker write is refused");
    status = iGeckoCheck("42393178 000A3F80", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "static pointer stays within scale array");
    status = iGeckoCheck("0617FFFC 00000004\nF0FF0102 00000000", IGECKO_FORMAT_UNKNOWN, lines, 8);
    expect(status.format == IGECKO_FORMAT_GECKO, "Gecko byte run payload does not affect detection");
    status = iGeckoCheck("424B0AF0 00070001", IGECKO_FORMAT_AR, lines, 8);
    expect(status.status == IGECKO_CODE_DOES_NOT_RUN, "pointee range checked before use");
}

void checkConditions(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    const U32 old = read(memory, Points, 4);
    mPad[0].on = 0x40000;
    activateFixture("WA-29");
    iGeckoGameTick(1.0f / 60);
    iGeckoGameTick(1.0f / 60);
    expect(read(memory, Points, 4) == old + 2, "AR add executes on qualifying pad");
    mPad[0].on = 0;
    iGeckoGameTick(1.0f / 30);
    expect(read(memory, Points, 4) == old + 2, "AR skip-1 suppresses add");
    iGeckoSetActive(nullptr, 0);
    expect(read(memory, Points, 4) == old + 2, "live state stays changed");

    activate("283A9760 00000800\n"
             "044AF834 00000001\n"
             "E2100001 00000000\n"
             "044AF834 00000002\n"
             "E0000000 80008000\n"
             "F0000000 00000000\n", IGECKO_FORMAT_GECKO);
    iGeckoMenuTick(1.0f / 30);
    expect(read(memory, Points, 4) == 2, "Gecko else executes in menu");
    mPad[0].on = 0x40000;
    iGeckoGameTick(1.0f / 30);
    expect(read(memory, Points, 4) == 1, "Gecko then executes in game");
    iGeckoSetActive(nullptr, 0);

    const struct { U32 on; U16 retail; } chords[] = {
        { 0x41000, 0x0820 }, { 0x21000, 0x0420 }, { 0x90000, 0x0300 },
        { 0x102200, 0x0070 }, { 0x40000, 0x0800 }, { 0x10100, 0x0140 },
        { 0x200, 0x0050 },
    };
    for (const auto& chord : chords)
        expect(padButtons(chord.on) == chord.retail, "mapped retail chord");
    mPad[0].on = 0;
    write(memory, Points, old);
}

void checkCadence(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    const U32 old = read(memory, Points, 4);
    for (const U32 rate : { 30U, 60U, 120U, 144U })
    {
        write(memory, Points, 0);
        activate("844AF834 00000001");
        for (U32 frame = 0; frame < rate * 10; ++frame)
            iGeckoGameTick(1.0f / F32(rate));
        const U32 result = read(memory, Points, 4);
        std::printf("%u fps: %u ticks in ten seconds\n", rate, result);
        expect(result >= 599 && result <= 601, "frame-rate independent scheduler");
        iGeckoSetActive(nullptr, 0);
    }
    write(memory, Points, 0);
    activate("844AF834 00000001");
    iGeckoGameTick(1.0f);
    expect(read(memory, Points, 4) == 4, "hitch cap");
    iGeckoSetActive(nullptr, 0);
    write(memory, Points, old);
}

void checkImages()
{
    Memory memory;
    alignas(16) U32 integer = 0;
    F32 floating = 0.0f;
    U8 byte = 0;
    constexpr U32 start = 0x804B0000;
    memory.fields = {
        scalar(start, 4, "integer", integer),
        scalar(start + 4, 4, "float", floating),
        scalar(start + 8, 1, "byte", byte, 0, 10),
    };
    constexpr U8 pattern[] = { 0x12, 0x34, 0x56, 0x78, 0x7F, 0xC0, 0x00, 0x01 };
    for (U32 width : { 1U, 2U, 4U })
    {
        for (U32 i = 0; i + width <= sizeof(pattern); ++i)
        {
            integer = 0;
            floating = 0.0f;
            Transaction transaction(memory, false);
            Effect effect;
            std::vector<Image> restores;
            U32 expected = 0;
            for (U32 j = 0; j < width; ++j)
                expected = (expected << 8) | pattern[i + j];
            expect(transaction.write({ start + i }, pattern + i, width, effect), "mapped byte span stages");
            transaction.commit(restores);
            expect(read(memory, start + i, width) == expected, "big-endian byte span round-trip");
        }
    }
    write(memory, start + 4, 0x7FC01234);
    expect(read(memory, start + 4, 4) == 0x7FC01234, "NaN payload survives");
    Transaction transaction(memory, false);
    Effect effect;
    const U8 bad[] = { 1, 200 };
    expect(!transaction.write({ start + 7 }, bad, sizeof(bad), effect), "invalid final leaf rejects whole span");
    std::vector<Image> restores;
    transaction.commit(restores);
    expect(read(memory, start + 4, 4) == 0x7FC01234, "refused span did not change adjacent leaf");
}
}

int main()
{
    Memory memory;
    registerGame(memory);
    for (size_t i = 1; i < memory.fields.size(); ++i)
        expect(memory.fields[i - 1].address + memory.fields[i - 1].width <= memory.fields[i].address,
               "retail field registrations are disjoint");
    checkParser();
    checkAtlas();
    checkImages();
    checkTables(memory);
    checkConditions(memory);
    checkCadence(memory);
    std::printf("%zu-bit, %zu mapped leaves, %d checks, %d failures\n",
                sizeof(void*) * 8, memory.fields.size(), count, failures);
    return failures ? 1 : 0;
}

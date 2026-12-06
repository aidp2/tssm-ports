#include "iGecko.h"
#include "iGeckoMemory.h"
#include "xPad.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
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

    // E2100000, not E2100001: codehandler.s _terminator ends VV ifs before it inverts, so the
    // else of the only open if ends none (E2100001 is checked in checkHandlerSemantics).
    activate("283A9760 00000800\n"
             "044AF834 00000001\n"
             "E2100000 00000000\n"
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

void tickOnce()
{
    // A little over one 59.94 Hz period: exactly one tick per call for a few calls.
    iGeckoGameTick(1.0f / 59.0f);
}

void activateList(const std::vector<std::string>& texts, iGeckoFormat format = IGECKO_FORMAT_AR)
{
    std::vector<iGeckoActiveCode> codes;
    for (const std::string& text : texts)
        codes.push_back({ "test", text.c_str(), format });
    iGeckoSetActive(codes.data(), static_cast<S32>(codes.size()));
}

bool reportHas(const iGeckoLineReport& report, const char* text)
{
    return std::strstr(report.text, text) != nullptr;
}

// Start-up globals are restored on turn-off; the two fields port
// cheats share are restored only while they hold what the code left.
void checkRestoredGlobals(Memory& memory)
{
    const struct
    {
        const char* name;
        U32 address;
        U32 value;
    } globalsSetOnce[] = {
        { "MAX_NITROS restores", 0x804B015C, 0x63 },
        { "sFullScreenGlareEnabled restores", 0x804B1784, 1 },
        { "gSkipTimeFlythrough restores", 0x804B04AC, 0 },
        { "FriendlySelectMode restores", 0x804AE4A8, 1 },
        { "CheatAlwaysPortal restores while unchanged", 0x804AE4A0, 1 },
        { "CheatFlyToggle restores while unchanged", 0x804AE4A4, 1 },
    };
    for (const auto& entry : globalsSetOnce)
    {
        const U32 original = read(memory, entry.address, 4);
        char text[32];
        std::snprintf(text, sizeof(text), "04%06X %08X", entry.address & 0xFFFFFF, entry.value);
        activate(text);
        tickOnce();
        expect(read(memory, entry.address, 4) == entry.value && entry.value != original,
               "start-up global changes while the code is on");
        iGeckoSetActive(nullptr, 0);
        expect(read(memory, entry.address, 4) == original, entry.name);
    }

    for (const U32 address : { 0x804AE4A0U, 0x804AE4A4U })
    {
        const U32 original = read(memory, address, 4);
        char text[32];
        std::snprintf(text, sizeof(text), "04%06X 00000001", address & 0xFFFFFF);
        activate(text);
        tickOnce();
        write(memory, address, 2); // a port cheat or developer extra sets it meanwhile
        iGeckoSetActive(nullptr, 0);
        expect(read(memory, address, 4) == 2, "a cheat's later value is kept on turn-off");
        write(memory, address, original);
    }
}

// Over the limit, the codes that fit run and the rest are skipped.
void checkLimits(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    const U32 old = read(memory, Points, 4);
    char text[32];
    std::vector<std::string> codes;
    codes.push_back("004B2433 00000101"); // refused: does not count against the limit
    for (U32 i = 1; i <= 513; ++i)
    {
        std::snprintf(text, sizeof(text), "044AF834 %08X", i);
        codes.push_back(text);
    }
    write(memory, Points, 0);
    activateList(codes);
    tickOnce();
    expect(read(memory, Points, 4) == 512, "the first 512 passing codes run, the 513th is skipped");
    iGeckoSetActive(nullptr, 0);

    // 3000 + 3000 lines fit 8192; the third code and every code after it are skipped.
    codes.clear();
    for (U32 value : { 1U, 2U, 3U })
    {
        std::snprintf(text, sizeof(text), "044AF834 %08X\n", value);
        std::string code;
        for (U32 line = 0; line < 3000; ++line)
            code += text;
        codes.push_back(code);
    }
    codes.push_back("044AF834 00000004");
    write(memory, Points, 0);
    activateList(codes);
    tickOnce();
    expect(read(memory, Points, 4) == 2, "codes run up to the line limit, in list order");
    iGeckoSetActive(nullptr, 0);
    write(memory, Points, old);
}

// Refused assembly lines step over their instruction words.
void checkAssemblyPayload()
{
    iGeckoLineReport lines[8] = {};
    auto result = iGeckoCheck("C2000000 00000002\n044AF834 00000001\n044AF834 00000002",
                              IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && lines[0].status == IGECKO_LINE_NEEDS_PATCH &&
           lines[1].status == IGECKO_LINE_NEEDS_PATCH && lines[2].status == IGECKO_LINE_NEEDS_PATCH &&
           reportHas(lines[1], "payload") && reportHas(lines[2], "payload"),
           "C2 instruction words are payload, not data lines");
    result = iGeckoCheck("C0000000 00000001\n044AF834 4E800020", IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && reportHas(lines[1], "payload"), "C0 payload");
    result = iGeckoCheck("F2000000 12345601\n044AF834 00000001", IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && reportHas(lines[1], "payload"),
           "F2 payload is the value's low byte");
    result = iGeckoCheck("F4000000 12345601\n044AF834 00000001", IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && reportHas(lines[1], "payload"), "F4 payload");
    result = iGeckoCheck("F6000002 80008180\n044AF834 00000001\n044AF834 00000002",
                         IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && lines[0].status == IGECKO_LINE_NEEDS_PATCH &&
           reportHas(lines[2], "payload"), "F6 payload is the address's low byte");
    result = iGeckoCheck("C2000000 00000003\n044AF834 00000001", IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_DOES_NOT_RUN && lines[0].status == IGECKO_LINE_SYNTAX,
           "payload past the end of the code");
    result = iGeckoCheck("C2000000 00000002\n044AF834 00000001\n044AF834 00000002\n"
                         "044AF834 00000003", IGECKO_FORMAT_GECKO, lines, 8);
    expect(result.status == IGECKO_CODE_PARTLY && lines[3].status == IGECKO_LINE_RUNS,
           "the line after the payload is a code line again");
    result = iGeckoCheck("C2000000 00000001\n89ABCDEF 00000000", IGECKO_FORMAT_UNKNOWN, nullptr, 0);
    expect(result.format == IGECKO_FORMAT_GECKO, "instruction words do not affect detection");
}

// The pad image is a GameCube PADStatus: y up, PADClamp's range.
void checkPadImage()
{
    Memory memory;
    const _tagxPad saved = mPad[0];
    mPad[0].analog1.x = 127;
    mPad[0].analog1.y = -127; // the port's analog y is positive down: this is full up
    mPad[0].analog2.x = -127;
    mPad[0].analog2.y = 127;
    refreshPad(memory);
    expect(S8(memory.pad[2]) == 72 && S8(memory.pad[3]) == 72, "main stick right and up reach 72");
    expect(S8(memory.pad[4]) == -59 && S8(memory.pad[5]) == -59, "C stick left and down reach -59");
    mPad[0].analog1.x = 0;
    mPad[0].analog1.y = 0;
    refreshPad(memory);
    expect(memory.pad[2] == 0 && memory.pad[3] == 0, "centred stick is zero");
    mPad[0] = saved;
}

// Gecko conditional and terminator details, as in Dolphin's codehandler.s.
void checkHandlerSemantics(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    const U32 old = read(memory, Points, 4);
    // 16-bit if-equal: (0x0012 & ~0x00FF) == 0 is compared with the raw 0x0012: false.
    write(memory, Points, 0x12);
    activate("284AF836 00FF0012\n044AF834 00000005\nE0000000 80008000", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0x12, "16-bit mask applies to memory, not to the value");
    activate("284AF836 00FF0000\n044AF834 00000005\nE0000000 80008000", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 5, "16-bit masked compare matches the unmasked value");
    iGeckoSetActive(nullptr, 0);

    // E0 with a zero half keeps that register. A write through ba sees only ba's top seven
    // bits (codehandler.s line 158), so the kept ba is seen whole where 44 stores it (line 457):
    // at the kept ba's 80000000 plus 004AF834, which is Points.
    const char* keep = "42000000 80400000\nE0000000 00000000\n44010000 004AF834";
    expect(iGeckoCheck(keep, IGECKO_FORMAT_GECKO, nullptr, 0).status == IGECKO_CODE_RUNS,
           "E0 zero half keeps ba");
    activate(keep, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0x80400000, "write uses the kept ba");
    iGeckoSetActive(nullptr, 0);

    constexpr U32 Goober = 0x804AF83C;
    const U32 oldGoober = read(memory, Goober, 4);
    const _tagxPad saved = mPad[0];

    // E2100001 after the only if ends it, then inverts the list's own level: nothing runs
    // until the E0, in either branch.
    const char* outer = "283A9760 00000800\n044AF834 00000001\nE2100001 00000000\n"
                        "044AF834 00000002\nE0000000 80008000\n044AF83C 00000003";
    write(memory, Points, 0);
    write(memory, Goober, 0);
    mPad[0].on = 0;
    activate(outer, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0 && read(memory, Goober, 4) == 3,
           "E2100001 with the if false: neither branch runs, the E0 ends the skip");
    mPad[0].on = 0x40000;
    tickOnce();
    expect(read(memory, Points, 4) == 1 && read(memory, Goober, 4) == 3,
           "E2100001 with the if true: the then branch runs, the line after it does not");
    mPad[0].on = 0;
    iGeckoSetActive(nullptr, 0);

    // Nested: the else of the inner if (E2100000) is skipped while the outer if is false.
    const char* nested = "283A9760 00000800\n284AF83E 00000000\n044AF834 00000004\n"
                         "E2100000 00000000\n044AF834 00000005\nE0000000 80008000";
    write(memory, Points, 0);
    write(memory, Goober, 0);
    activate(nested, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0, "an else inside a false if stays skipped");
    mPad[0].on = 0x40000;
    tickOnce();
    expect(read(memory, Points, 4) == 4, "nested if true: its then branch");
    write(memory, Goober, 1);
    tickOnce();
    expect(read(memory, Points, 4) == 5, "nested if false: its else branch");
    mPad[0].on = 0;
    iGeckoSetActive(nullptr, 0);

    // A 32-bit conditional reads the word at (ba + address) aligned to 4 (_conditional32):
    // 204AF836 compares InvManlinessPoints at 0x804AF834.
    const char* aligned = "204AF836 00000007\n044AF83C 00000004\nE0000000 80008000";
    expect(iGeckoCheck(aligned, IGECKO_FORMAT_GECKO, nullptr, 0).status == IGECKO_CODE_RUNS,
           "32-bit conditional at an unaligned address checks");
    write(memory, Points, 7);
    write(memory, Goober, 0);
    activate(aligned, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Goober, 4) == 4, "32-bit conditional reads the aligned word: equal");
    write(memory, Points, 8);
    write(memory, Goober, 0);
    tickOnce();
    expect(read(memory, Goober, 4) == 0, "32-bit conditional reads the aligned word: not equal");
    iGeckoSetActive(nullptr, 0);

    // The codes are one list for the handler: po and the skip status a code leaves are the next
    // code's (ba/po are set once a run, _start). Each code still checks alone.
    write(memory, Points, 0);
    write(memory, Goober, 0);
    // 4A100000: po += 8. Run again, po starts at 0x80000000 again, so it is 0x80000008 each time.
    activateList({ "4A100000 00000008", "144AF834 0000000D" }, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0 && read(memory, Goober, 4) == 13,
           "po set by one code is the next code's");
    write(memory, Goober, 0);
    tickOnce();
    expect(read(memory, Goober, 4) == 13 && read(memory, 0x804AF844, 4) != 13,
           "each run starts po again at 0x80000000");
    iGeckoSetActive(nullptr, 0);
    write(memory, Goober, 0);
    activateList({ "4A000000 80000008\nE0000000 80008000", "144AF834 0000000D" }, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 13 && read(memory, Goober, 4) == 0,
           "a code's E0 sets po back for the next code");
    iGeckoSetActive(nullptr, 0);
    write(memory, Points, 0);
    activateList({ "283A9760 00000800", "044AF834 00000006" }, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0, "an if a code leaves open skips the next code");
    mPad[0].on = 0x40000;
    tickOnce();
    expect(read(memory, Points, 4) == 6, "and lets it run when true");
    iGeckoSetActive(nullptr, 0);

    // A code refused partway at run time (po carried in from the code before puts its write
    // outside the game's known fields) is dropped, and the next code starts clean, po and all.
    mPad[0] = saved;
    write(memory, Points, 0);
    write(memory, Goober, 0);
    activateList({ "4A000000 80200000", "144AF834 00000009", "144AF83C 00000003" },
                 IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0 && read(memory, Goober, 4) == 3,
           "after a code refused at run time the next code starts with fresh registers");
    iGeckoSetActive(nullptr, 0);

    mPad[0] = saved;
    write(memory, Goober, oldGoober);
    write(memory, Points, old);
}

// ba's kept top seven bits and F0, as in Dolphin's codehandler.s.
void checkBaseAndListEnd(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    constexpr U32 Goober = 0x804AF83C;
    const U32 old = read(memory, Points, 4);
    const U32 oldGoober = read(memory, Goober, 4);
    const _tagxPad saved = mPad[0];
    mPad[0].on = 0;

    // Line 158 (rlwinm r12,r6,0,0,6): with ba 80400000 a write to ba + 004AF834 lands at
    // 80000000 + 004AF834, Points (the whole ba would put it at 808AF834, outside the game).
    write(memory, Points, 0);
    activate("42000000 80400000\n044AF834 00000007", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 7, "a ba write uses ba's top seven bits");
    write(memory, Points, 0);
    activate("42000000 80400000\n064AF834 00000004\n0000000B 00000000", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 11, "a ba byte run uses ba's top seven bits");
    // Lines 321 and 328-330: a ba conditional reads at the kept ba too.
    write(memory, Points, 7);
    write(memory, Goober, 0);
    activate("42000000 80400000\n204AF834 00000007\n044AF83C 00000004\nE0000000 80008000",
             IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Goober, 4) == 4, "a ba conditional uses ba's top seven bits");
    // Lines 433-435: 42 with Y adds the kept ba (80000000 + 10), then 44 stores the whole ba.
    write(memory, Points, 0);
    activate("42000000 80400000\n42010000 00000010\n44010000 004AF834", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0x80000010, "42 with Y adds ba's top seven bits");
    iGeckoSetActive(nullptr, 0);

    // Lines 456-459: 44 and 4C never test Y, so without it they store at the kept ba plus the
    // address too (80000000 + 004AF834, Points), not at 004AF834 as given.
    write(memory, Points, 0);
    const char* storeBa = "42000000 80400000\n44000000 004AF834";
    expect(iGeckoCheck(storeBa, IGECKO_FORMAT_GECKO, nullptr, 0).status == IGECKO_CODE_RUNS,
           "44 without Y checks as running");
    activate(storeBa, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0x80400000, "44 without Y stores at the kept ba plus the address");
    write(memory, Points, 0);
    activate("42000000 80400000\n4A000000 80400010\n4C000000 004AF834", IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 0x80400010, "4C without Y stores po at the kept ba plus the address");
    iGeckoSetActive(nullptr, 0);

    // Lines 158 and 435: 48 and 4A with Y add the kept ba, not po (both have the pointer bit
    // clear). po 80400000 plus 004AF834 would be outside the game; ba's 80000000 gives Points.
    write(memory, Points, 0);
    activate("42000000 80400000\n4A000000 80400000\n4A010000 004AF834\n14000000 00000009",
             IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 9, "4A with Y adds ba's top seven bits, not po");
    iGeckoSetActive(nullptr, 0);
    expect(iGeckoCheck("4A000000 80400000\n48010000 00393178", IGECKO_FORMAT_GECKO, nullptr, 0).status ==
               IGECKO_CODE_RUNS,
           "48 with Y loads po from ba's top seven bits plus the address, not from po");

    // These two code bodies were run against retail GGVE78 in Dolphin. The load sees the
    // staged scratch word in the same code, and 44 stores the complete ba back out.
    const char* loadBaScratch = "044AF834 00000000\n057FF000 804AF834\n40010000 017FF000\n"
                                "44000000 017FF004\n217FF004 804AF834\n044AF834 00001389\n"
                                "E0000000 80008000";
    activate(loadBaScratch, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 5001, "40 with Y loads ba from a staged scratch word");
    iGeckoSetActive(nullptr, 0);

    const char* loadPoScratch = "057FF000 804AF834\n4A000000 80400000\n48010000 017FF000\n"
                                "14000000 0000138A\nE0000000 80008000";
    activate(loadPoScratch, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 5002, "48 with Y loads po from scratch relative to kept ba");
    iGeckoSetActive(nullptr, 0);

    iGeckoLineReport scratchPatch[3] = {};
    expect(iGeckoCheck("057FF000 800EA970\n48010000 017FF000\n14000000 00000001",
                       IGECKO_FORMAT_GECKO, scratchPatch, 3).status == IGECKO_CODE_PARTLY &&
               scratchPatch[2].status == IGECKO_LINE_NEEDS_PATCH,
           "an address loaded from scratch still cannot write PowerPC code");

    // Lines 915-924: F0 branches to _exitcodehandler, so the Gecko codes after it do not run
    // in that run; each run starts the list again. Action Replay codes are Dolphin's other
    // engine and still run.
    write(memory, Points, 0);
    write(memory, Goober, 0);
    activateList({ "044AF834 00000001\nF0000000 00000000", "044AF83C 00000003" }, IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Points, 4) == 1 && read(memory, Goober, 4) == 0,
           "F0 ends the whole Gecko list for the run");
    write(memory, Points, 0);
    tickOnce();
    expect(read(memory, Points, 4) == 1 && read(memory, Goober, 4) == 0,
           "the next run starts the list again and stops at F0 again");
    const iGeckoActiveCode mixed[] = {
        { "test", "F0000000 00000000", IGECKO_FORMAT_GECKO },
        { "test", "044AF834 00000002", IGECKO_FORMAT_GECKO },
        { "test", "044AF83C 00000005", IGECKO_FORMAT_AR },
        { "test", "044AF834 00000004", IGECKO_FORMAT_GECKO },
    };
    write(memory, Points, 0);
    write(memory, Goober, 0);
    iGeckoSetActive(mixed, 4);
    tickOnce();
    expect(read(memory, Points, 4) == 0 && read(memory, Goober, 4) == 5,
           "F0 ends the Gecko list, after an Action Replay code too; Action Replay codes still run");
    // No execution-status check comes before the exit: an F0 inside a false if still ends it.
    write(memory, Goober, 0);
    activateList({ "283A9760 00000800\nF0000000 00000000", "E0000000 80008000\n044AF83C 00000003" },
                 IGECKO_FORMAT_GECKO);
    tickOnce();
    expect(read(memory, Goober, 4) == 0, "F0 inside a false if still ends the list");
    iGeckoSetActive(nullptr, 0);

    mPad[0] = saved;
    write(memory, Goober, oldGoober);
    write(memory, Points, old);
}

// A serial write reports every field it writes.
void checkSerialReport()
{
    iGeckoLineReport lines[4] = {};
    auto result = iGeckoCheck("084AF840 00000001\n20020004 00000000", IGECKO_FORMAT_GECKO, lines, 4);
    expect(result.status == IGECKO_CODE_RUNS && lines[0].status == IGECKO_LINE_RUNS_SIDE_EFFECT &&
           reportHas(lines[0], "InvTreasureChest[0]") && reportHas(lines[0], "InvTreasureChest[1]") &&
           reportHas(lines[0], "InvTreasureChest[2]") && result.changesSave,
           "serial write names each element's field");
    result = iGeckoCheck("084AF840 00000001\n20000004 00000000", IGECKO_FORMAT_GECKO, lines, 4);
    expect(result.status == IGECKO_CODE_RUNS && lines[0].status == IGECKO_LINE_RUNS,
           "one-element serial write is a plain run");
}

// Slow frames keep their ticks; only a hitch is capped.
void checkSlowFrames(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    const U32 old = read(memory, Points, 4);
    for (const U32 rate : { 10U, 12U, 15U })
    {
        write(memory, Points, 0);
        activate("844AF834 00000001");
        for (U32 frame = 0; frame < rate * 10; ++frame)
            iGeckoGameTick(1.0f / F32(rate));
        const U32 result = read(memory, Points, 4);
        std::printf("%u fps: %u ticks in ten seconds\n", rate, result);
        expect(result >= 599 && result <= 601, "slow frames keep every tick");
        iGeckoSetActive(nullptr, 0);
    }
    write(memory, Points, 0);
    activate("844AF834 00000001");
    iGeckoGameTick(0.1f);
    expect(read(memory, Points, 4) == 5, "a 0.1 s frame runs its five whole ticks");
    iGeckoGameTick(0.3f);
    expect(read(memory, Points, 4) == 9, "a hitch frame runs at most four");
    iGeckoSetActive(nullptr, 0);
    write(memory, Points, old);
}

// An unchanged code keeps its state across a list change.
void checkCarryOver(Memory& memory)
{
    constexpr U32 Points = 0x804AF834;
    constexpr U32 Scale = 0x80393178;
    const U32 old = read(memory, Points, 4);
    const std::string unrelated = "044B015C 0000000A"; // MAX_NITROS to its own value

    // Accumulator: half a period, a list change, half a period again is one tick.
    write(memory, Points, 0);
    activate("844AF834 00000001");
    iGeckoGameTick(0.01f);
    activateList({ "844AF834 00000001", unrelated });
    iGeckoGameTick(0.01f);
    expect(read(memory, Points, 4) == 1, "tick accumulator carries over");
    iGeckoSetActive(nullptr, 0);

    // Restore records: a list change keeps the table changed and its first image.
    const U32 table = read(memory, Scale, 4);
    const std::string scale = "04393178 8039314c"; // a typed scale pointer
    activateList({ scale });
    tickOnce();
    const U32 changed = read(memory, Scale, 4);
    expect(changed != table, "table code changes its field");
    activateList({ scale, unrelated });
    expect(read(memory, Scale, 4) == changed, "unchanged table code is not restored by an unrelated edit");
    tickOnce();
    activateList({ unrelated });
    expect(read(memory, Scale, 4) == table, "dropping the code restores the original table value");
    iGeckoSetActive(nullptr, 0);

    // Scratch: a counter in scratch survives an unrelated edit and resets with its code.
    const std::string counter = "857FF000 00000001";
    const std::string reader = "0D7FF000 00000003\n044AF834 00000063";
    write(memory, Points, 0);
    activateList({ counter });
    tickOnce();
    tickOnce();
    activateList({ counter, reader });
    tickOnce();
    expect(read(memory, Points, 4) == 0x63, "scratch carries over for an unchanged code");
    write(memory, Points, 0);
    activateList({ reader });
    activateList({ counter, reader });
    tickOnce();
    tickOnce();
    expect(read(memory, Points, 4) == 0, "a dropped code's scratch bytes are cleared");
    tickOnce();
    expect(read(memory, Points, 4) == 0x63, "a re-added code counts from zero");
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
    checkRestoredGlobals(memory);
    checkLimits(memory);
    checkAssemblyPayload();
    checkPadImage();
    checkHandlerSemantics(memory);
    checkBaseAndListEnd(memory);
    checkSerialReport();
    checkSlowFrames(memory);
    checkCarryOver(memory);
    std::printf("%zu-bit, %zu mapped leaves, %d checks, %d failures\n",
                sizeof(void*) * 8, memory.fields.size(), count, failures);
    return failures ? 1 : 0;
}

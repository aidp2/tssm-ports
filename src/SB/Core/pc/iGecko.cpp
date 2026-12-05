#include "iGecko.h"
#include "iGeckoMemory.h"
#include "iGeckoTest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace
{
using namespace Gecko;

#ifdef __3DS__
constexpr U32 MaxCodes = 64;
constexpr U32 MaxLines = 1024;
#else
constexpr U32 MaxCodes = 512;
constexpr U32 MaxLines = 8192;
#endif
constexpr U32 MaxWriteBytes = 16384;
constexpr double TickPeriod = 1.0 / 59.94;

struct Line
{
    S32 number;
    U32 address = 0;
    U32 value = 0;
    std::string problem;
};

struct Code
{
    std::string name;
    iGeckoFormat format = IGECKO_FORMAT_UNKNOWN;
    std::vector<Line> lines;
    bool flythrough = false;
};

struct State
{
    Memory memory;
    std::vector<Code> codes;
    std::vector<Image> restores;
    double elapsed = 0.0;
};

std::unique_ptr<State> active;
TestRun testRun;

std::string trim(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return {};
    return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

bool word(const char* text, U32& result)
{
    result = 0;
    for (int i = 0; i < 8; ++i)
    {
        const char c = text[i];
        int digit = c >= '0' && c <= '9' ? c - '0' :
                    c >= 'A' && c <= 'F' ? c - 'A' + 10 :
                    c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0)
            return false;
        result = (result << 4) | U32(digit);
    }
    return true;
}

U32 geckoType(const Line& line)
{
    return (line.address >> 24) & 0xFE;
}

bool knownGecko(U32 type)
{
    return type == 0x00 || type == 0x02 || type == 0x04 || type == 0x06 || type == 0x08 ||
           type == 0x10 || type == 0x12 || type == 0x14 || type == 0x16 || type == 0x18 ||
           (type >= 0x20 && type <= 0x4E) || (type >= 0x60 && type <= 0x68) ||
           (type >= 0x80 && type <= 0x8C) || (type >= 0xA0 && type <= 0xAE) ||
           type == 0xC0 || type == 0xC2 || type == 0xC6 || type == 0xCC || type == 0xCE ||
           type == 0xE0 || type == 0xE2 || type == 0xF0 || type == 0xF2 ||
           type == 0xF4 || type == 0xF6;
}

iGeckoFormat detect(const std::vector<Line>& lines)
{
    bool gecko = false;
    bool ar = false;
    bool wordWrites = true;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const Line& line = lines[i];
        if (!line.problem.empty())
            continue;
        const U32 type = geckoType(line);
        wordWrites &= type == 0x04;
        if ((line.address == 0 && line.value == 0x40000000) || !knownGecko(type) ||
            (line.address >> 24) == 0x89)
            ar = true;
        else if ((type == 0x06 || type == 0x16) && line.value &&
                 line.value <= (lines.size() - 1 - i) * 8)
        {
            gecko = true;
            i += (line.value + 7) / 8;
        }
        else if (type == 0xC0 || type == 0xC2 || type == 0xC6 || type == 0xE0 ||
                 type == 0xE2 || type == 0xF0 || type == 0x48)
            gecko = true;
    }
    if (gecko != ar)
        return gecko ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
    return wordWrites && !lines.empty() ? IGECKO_FORMAT_AR : IGECKO_FORMAT_UNKNOWN;
}

Code parse(const char* raw, iGeckoFormat requested)
{
    Code code;
    if (!raw)
        return code;
    iGeckoFormat section = IGECKO_FORMAT_UNKNOWN;
    S32 number = 0;
    for (const char* start = raw; *start;)
    {
        const char* end = std::strchr(start, '\n');
        const size_t length = end ? size_t(end - start) : std::strlen(start);
        ++number;
        if (code.lines.size() == MaxLines)
        {
            code.lines.push_back({ number, 0, 0, "code exceeds the line limit" });
            break;
        }
        if (length > 1024)
        {
            code.lines.push_back({ number, 0, 0, "line exceeds the text limit" });
            start += length + (end != nullptr);
            continue;
        }
        std::string text = trim(std::string(start, length));
        start += length + (end != nullptr);
        if (text.empty() || text[0] == '*' || text[0] == '$')
            continue;
        const auto comment = text.find_first_of("#;");
        const auto slash = text.find("//");
        text = trim(text.substr(0, std::min(comment, slash)));
        if (text.empty())
            continue;
        if (text == "[Gecko]" || text == "[ActionReplay]")
        {
            const iGeckoFormat next = text == "[Gecko]" ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
            if (section != IGECKO_FORMAT_UNKNOWN && section != next)
                code.lines.push_back({ number, 0, 0, "use one code format per code" });
            section = next;
            continue;
        }
        Line line = { number };
        size_t split = text.find_first_of(" \t");
        size_t second = split == std::string::npos ? split : text.find_first_not_of(" \t", split);
        if (text.size() == 15 && text[4] == '-' && text[9] == '-')
            line.problem = "encrypted Action Replay is unsupported";
        else if (text.find('X') != std::string::npos || text.find('x') != std::string::npos)
            line.problem = "replace value placeholders before checking this code";
        else if (split != 8 || second == std::string::npos || text.size() != second + 8 ||
                 !word(text.data(), line.address) || !word(text.data() + second, line.value))
            line.problem = "expected two eight-digit hexadecimal words";
        code.lines.push_back(std::move(line));
    }
    code.format = section != IGECKO_FORMAT_UNKNOWN ? section :
                  requested != IGECKO_FORMAT_UNKNOWN ? requested : detect(code.lines);
    if (code.lines.size() == 3)
    {
        const Line& first = code.lines[0];
        const Line& second = code.lines[1];
        const Line& third = code.lines[2];
        code.flythrough = first.problem.empty() && second.problem.empty() && third.problem.empty() &&
                          first.address == 0x044B04AC && first.value == 0 &&
                          second.address == 0x04258504 && second.value == 0x60000000 &&
                          third.address == 0x04258538 && third.value == 0x60000000;
    }
    return code;
}

bool offset(Address base, U32 delta, Address& result, Effect& effect)
{
    if (delta > UINT32_MAX - base.value)
    {
        effect.text = "address arithmetic overflow";
        return false;
    }
    result = { base.value + delta, base.dynamic, base.end };
    return true;
}

void wordBytes(U32 value, U32 width, U8* bytes)
{
    for (U32 i = 0; i < width; ++i)
        bytes[i] = U8(value >> (8 * (width - 1 - i)));
}

bool writeValue(Transaction& memory, Address address, U32 width, U32 value, U32 count, Effect& effect)
{
    if (count > MaxWriteBytes / width)
    {
        effect.text = "write exceeds the per-line byte limit";
        return false;
    }
    U8 bytes[4];
    wordBytes(value, width, bytes);
    if (count == 1)
        return memory.write(address, bytes, width, effect);
    std::vector<U8> span(count * width);
    for (U32 i = 0; i < count; ++i)
        std::copy_n(bytes, width, span.data() + i * width);
    return memory.write(address, span.data(), static_cast<U32>(span.size()), effect);
}

U32 widthMask(U32 width)
{
    return UINT32_MAX >> (32 - 8 * width);
}

int64_t signedValue(U32 value, U32 width)
{
    const uint64_t sign = uint64_t(1) << (8 * width - 1);
    return value & sign ? int64_t(value) - int64_t(sign * 2) : int64_t(value);
}

bool arCompare(U32 op, U32 width, U32 actual, U32 expected)
{
    actual &= widthMask(width);
    expected &= widthMask(width);
    switch (op)
    {
    case 1: return actual == expected;
    case 2: return actual != expected;
    case 3: return signedValue(actual, width) < signedValue(expected, width);
    case 4: return signedValue(actual, width) > signedValue(expected, width);
    case 5: return actual < expected;
    case 6: return actual > expected;
    case 7: return (actual & expected) != 0;
    default: return false;
    }
}

struct Verdict
{
    iGeckoLineStatus status;
    std::string text;
};

class Runner
{
public:
    Runner(Memory& memory, bool check, bool log = false)
        : transaction(memory, check), checking(check), logging(log) {}

    iGeckoCheckResult run(const Code& code);
    void commit(std::vector<Image>& restores) { transaction.commit(restores); }

    std::vector<Verdict> verdicts;

private:
    Verdict ar(const Line& line, U32& skip, bool& skipBlock, bool& end, Effect& effect);
    Verdict gecko(const std::vector<Line>& lines, size_t& i, bool& end, Effect& effect);
    bool execute() const { return conditions.empty() || conditions.back().enabled(); }

    struct Condition
    {
        bool outer;
        bool test;
        bool enabled() const { return outer && test; }
    };

    Transaction transaction;
    bool checking;
    bool logging;
    Address base = { Mem1 };
    Address pointer = { Mem1 };
    std::vector<Condition> conditions;
};

Verdict runs(const Effect& effect)
{
    const auto count = std::count_if(effect.images.begin(), effect.images.end(), [](const Image& entry) {
        return !(entry.field.flags & (Pad | ZeroTail | Preserve));
    });
    return { count > 1 ? IGECKO_LINE_RUNS_SIDE_EFFECT : IGECKO_LINE_RUNS, effect.text };
}

Verdict refused(const Effect& effect)
{
    return { effect.patch ? IGECKO_LINE_NEEDS_PATCH : IGECKO_LINE_UNKNOWN, effect.text };
}

Verdict Runner::ar(const Line& line, U32& skip, bool& skipBlock, bool& end, Effect& effect)
{
    if (line.address == 0 && (line.value == 0 || line.value == 0x40000000))
    {
        if (!line.value)
            end = true;
        skipBlock = false;
        return { IGECKO_LINE_RUNS, line.value ? "end of Action Replay block" : "end of code" };
    }
    if (!checking && (skipBlock || skip))
    {
        if (skip)
            --skip;
        return { IGECKO_LINE_RUNS, "condition skipped this line" };
    }
    if (!line.address)
        return { IGECKO_LINE_SYNTAX, "unsupported Action Replay zero code" };

    const U32 subtype = line.address >> 30;
    const U32 type = (line.address >> 27) & 7;
    const U32 size = (line.address >> 25) & 3;
    const U32 width = size == 3 ? 4 : 1U << size;
    Address address = { Mem1 + (line.address & 0x01FFFFFF) };
    if (type)
    {
        U32 bits;
        if (!transaction.read(address, width, bits, effect))
            return refused(effect);
        if (!checking && !arCompare(type, width, bits, line.value))
        {
            if (subtype <= 1)
                skip = subtype + 1;
            else if (subtype == 2)
                skipBlock = true;
            else
                end = true;
        }
        return runs(effect);
    }
    if (subtype == 3)
        return { IGECKO_LINE_NOT_NEEDED, "Action Replay master hook" };

    U32 value = line.value;
    U32 count = 1;
    if (subtype == 0 && width < 4)
        count += value >> (width * 8);
    if (subtype == 1)
    {
        Address target;
        if (!transaction.dereference(address, target, effect) ||
            !offset(target, width < 4 ? (value >> (width * 8)) * width : 0, address, effect))
            return refused(effect);
    }
    if (subtype == 2)
    {
        U32 old;
        if (!transaction.read(address, width, old, effect))
            return refused(effect);
        if (size == 3)
        {
            F32 oldFloat;
            F32 delta;
            std::memcpy(&oldFloat, &old, sizeof(oldFloat));
            std::memcpy(&delta, &value, sizeof(delta));
            oldFloat += delta;
            std::memcpy(&value, &oldFloat, sizeof(value));
        }
        else
        {
            value += old;
        }
    }
    return writeValue(transaction, address, width, value, count, effect) ? runs(effect) : refused(effect);
}

Verdict Runner::gecko(const std::vector<Line>& lines, size_t& i, bool& end, Effect& effect)
{
    const Line& line = lines[i];
    const U32 type = geckoType(line);
    const U32 kind = type & 0xEE;
    const U32 arg = line.address & 0x01FFFFFF;
    const U32 value = line.value;
    if (type >= 0x20 && type <= 0x3E)
    {
        if (arg & 1)
        {
            if (!conditions.empty())
                conditions.pop_back();
        }
        const bool outer = execute();
        const U32 test = (type & 6) >> 1;
        const U32 width = type & 8 ? 2 : 4;
        U32 bits = 0;
        bool result = false;
        if (checking || outer)
        {
            Address target;
            if (!offset(type & 0x10 ? pointer : base, arg & ~1U, target, effect) ||
                !transaction.read(target, width, bits, effect))
                return refused(effect);
            const U32 mask = width == 2 ? (~value >> 16) & 0xFFFF : UINT32_MAX;
            const U32 expected = value & mask;
            bits &= mask;
            result = test == 0 ? bits == expected : test == 1 ? bits != expected :
                     test == 2 ? bits > expected : bits < expected;
        }
        conditions.push_back({ outer, result });
        return runs(effect);
    }

    if (type == 0xE0)
    {
        conditions.clear();
        base = { (value >> 16) << 16 };
        pointer = { (value & 0xFFFF) << 16 };
        if (!base.value)
            base.value = Mem1;
        if (!pointer.value)
            pointer.value = Mem1;
        return { IGECKO_LINE_RUNS, "clear conditions and reset address registers" };
    }
    if (type == 0xE2)
    {
        const bool elseBranch = (line.address & 0x00100000) != 0;
        const U32 count = line.address & 0xFF;
        const size_t pops = elseBranch && count ? count - 1 : count;
        if (pops > conditions.size())
            return { IGECKO_LINE_SYNTAX, "endif has no matching condition" };
        conditions.resize(conditions.size() - pops);
        if (elseBranch)
        {
            if (conditions.empty())
                return { IGECKO_LINE_SYNTAX, "else has no matching condition" };
            conditions.back().test = !conditions.back().test;
        }
        if (value >> 16)
            base = { value & 0xFFFF0000 };
        if (value & 0xFFFF)
            pointer = { (value & 0xFFFF) << 16 };
        return { IGECKO_LINE_RUNS, elseBranch ? "else" : "endif" };
    }
    if (type == 0xF0)
    {
        end = true;
        return { IGECKO_LINE_RUNS, "end of code" };
    }
    if (type == 0x46 || type == 0x4E || type == 0xC0 || type == 0xC2 || type == 0xC6 ||
        type == 0xF2 || type == 0xF4)
        return { IGECKO_LINE_NEEDS_PATCH, "code needs PowerPC instructions or code memory" };

    if (type >= 0x40 && type <= 0x4C)
    {
        if (!checking && !execute())
            return { IGECKO_LINE_RUNS, "condition skipped this line" };
        Address& dest = type & 8 ? pointer : base;
        const U32 operation = type & 6;
        const U32 mode = (line.address >> 16) & 0xFF;
        if ((line.address & 0xFFFF) || (mode & ~0x11U))
            return { IGECKO_LINE_SYNTAX, "unsupported Gecko address-register mode" };
        Address target = { value };
        if ((mode & 1) && !offset(dest, value, target, effect))
            return refused(effect);
        if (operation == 0)
        {
            Address loaded;
            if (!transaction.dereference(target, loaded, effect))
                return refused(effect);
            target = loaded;
        }
        if (operation == 4)
        {
            if (dest.dynamic)
                return { IGECKO_LINE_UNKNOWN, "cannot store a live pointer as a retail number" };
            return writeValue(transaction, target, 4, dest.value, 1, effect) ? runs(effect) : refused(effect);
        }
        if ((mode & 0x10) && (target.dynamic || !offset(dest, target.value, target, effect)))
            return { IGECKO_LINE_UNKNOWN, "cannot add these address references" };
        dest = target;
        return { IGECKO_LINE_RUNS, type & 8 ? "set pointer reference" : "set base reference" };
    }
    if (type >= 0x20)
        return { IGECKO_LINE_SYNTAX, "unsupported Gecko code type" };

    const Address start = type & 0x10 ? pointer : base;
    Address target;
    if (!offset(start, arg, target, effect))
        return refused(effect);
    if (kind == 6)
    {
        if (value > MaxWriteBytes || size_t((uint64_t(value) + 7) / 8) > lines.size() - 1 - i)
            return { IGECKO_LINE_SYNTAX, "invalid Gecko byte-run length" };
        const size_t payload = (value + 7) / 8;
        std::vector<U8> bytes(payload * 8);
        for (size_t j = 0; j < payload; ++j)
        {
            const Line& data = lines[i + j + 1];
            if (!data.problem.empty())
                return { IGECKO_LINE_SYNTAX, "malformed Gecko byte-run payload" };
            wordBytes(data.address, 4, bytes.data() + j * 8);
            wordBytes(data.value, 4, bytes.data() + j * 8 + 4);
        }
        i += payload;
        if (!checking && !execute())
            return { IGECKO_LINE_RUNS, "condition skipped this line" };
        return transaction.write(target, bytes.data(), value, effect) ? runs(effect) : refused(effect);
    }
    if (kind == 8)
    {
        if (i + 1 == lines.size() || !lines[i + 1].problem.empty())
            return { IGECKO_LINE_SYNTAX, "missing Gecko serial-write payload" };
        const Line& data = lines[++i];
        const U32 size = data.address >> 28;
        const U32 count = ((data.address >> 16) & 0xFFF) + 1;
        const U32 stride = data.address & 0xFFFF;
        if (size > 2)
            return { IGECKO_LINE_SYNTAX, "invalid Gecko serial-write width" };
        if (!checking && !execute())
            return { IGECKO_LINE_RUNS, "condition skipped this line" };
        for (U32 j = 0; j < count; ++j)
        {
            Address element;
            Effect part;
            if (!offset(target, j * stride, element, part) ||
                !writeValue(transaction, element, 1U << size, value + j * data.value, 1, part))
                return refused(part);
            if (j == 0)
                effect = std::move(part);
            else
            {
                effect.save |= part.save;
                effect.nextLoad |= part.nextLoad;
                effect.startup |= part.startup;
            }
        }
        effect.text += " (serial write)";
        return runs(effect);
    }
    if (kind > 4)
        return { IGECKO_LINE_SYNTAX, "unsupported Gecko code type" };
    if (!checking && !execute())
        return { IGECKO_LINE_RUNS, "condition skipped this line" };
    const U32 width = 1U << (kind / 2);
    // PowerPC direct writes use the handler's aligned target. Action Replay uses the exact address.
    target.value &= ~(width - 1);
    const U32 count = width < 4 ? (value >> 16) + 1 : 1;
    return writeValue(transaction, target, width, value, count, effect) ? runs(effect) : refused(effect);
}

iGeckoCheckResult Runner::run(const Code& code)
{
    U32 skip = 0;
    bool skipBlock = false;
    bool end = false;
    bool any = false;
    bool bad = false;
    bool startup = false;
    const bool report = checking || logging;
    iGeckoCheckResult result = { IGECKO_CODE_DOES_NOT_RUN, code.format, false, false,
                                 static_cast<S32>(code.lines.size()) };
    if (report)
        verdicts.resize(code.lines.size());
    for (size_t i = 0; i < code.lines.size(); ++i)
    {
        const size_t header = i;
        const Line& line = code.lines[i];
        Verdict verdict;
        Effect effect;
        if (!line.problem.empty())
            verdict = { IGECKO_LINE_SYNTAX, line.problem };
        else if (code.format != IGECKO_FORMAT_GECKO && code.format != IGECKO_FORMAT_AR)
            verdict = { IGECKO_LINE_SYNTAX, "choose Gecko or Action Replay for this code" };
        else if (end)
        {
            if (!checking)
                break;
            verdict = { IGECKO_LINE_NOT_NEEDED, "after end of code" };
        }
        else if (code.flythrough && i > 0)
            verdict = { IGECKO_LINE_NOT_NEEDED, "the port uses the mapped flythrough timer" };
        else
            verdict = code.format == IGECKO_FORMAT_AR ? ar(line, skip, skipBlock, end, effect) :
                      gecko(code.lines, i, end, effect);

        const bool ok = verdict.status == IGECKO_LINE_RUNS || verdict.status == IGECKO_LINE_RUNS_SIDE_EFFECT;
        any |= ok;
        bad |= !ok && verdict.status != IGECKO_LINE_NOT_NEEDED;
        if (ok)
        {
            result.changesSave |= effect.save;
            result.appliesNextLoad |= effect.nextLoad;
            startup |= effect.startup;
        }
        if (report)
        {
            verdicts[header] = std::move(verdict);
            for (size_t j = header + 1; j <= i; ++j)
                verdicts[j] = { verdicts[header].status, "payload for preceding Gecko line" };
        }
        if (bad && !checking)
            break;
    }
    if (any)
        result.status = bad ? IGECKO_CODE_PARTLY : startup ? IGECKO_CODE_RUNS_AFTER_RESTART : IGECKO_CODE_RUNS;
    return result;
}

bool runnable(iGeckoCodeStatus status)
{
    return status == IGECKO_CODE_RUNS || status == IGECKO_CODE_RUNS_AFTER_RESTART;
}

void executeCodes(State& state, bool log)
{
    for (const Code& code : state.codes)
    {
        Runner runner(state.memory, false, log);
        const iGeckoCheckResult result = runner.run(code);
        if (runnable(result.status))
            runner.commit(state.restores);
        if (log)
        {
            for (size_t i = 0; i < runner.verdicts.size(); ++i)
            {
                const Verdict& verdict = runner.verdicts[i];
                if (!verdict.text.empty())
                    std::printf("tssm: gecko test: frame %u %s line %d [%d] %s\n",
                                testRun.frame, code.name.c_str(), code.lines[i].number,
                                verdict.status, verdict.text.c_str());
            }
        }
    }
}

void tick(F32 dt)
{
    if (testRun.offFrame || testRun.every)
    {
        ++testRun.frame;
        if (testRun.frame == testRun.offFrame)
        {
            std::printf("tssm: gecko test: frame %u disabling codes, restoring %zu fields\n",
                        testRun.frame, active ? active->restores.size() : size_t(0));
            if (active)
            {
                for (const Image& entry : active->restores)
                    std::printf("tssm: gecko test: restore %s = %llX\n", entry.field.name,
                                static_cast<unsigned long long>(entry.before));
            }
            iGeckoSetActive(nullptr, 0);
        }
    }
    if (!active || !(dt > 0.0f) || !std::isfinite(dt))
        return;
    State& state = *active;
    state.elapsed += dt;
    const auto runs = static_cast<U32>(std::min(4.0, state.elapsed / TickPeriod));
    if (!runs)
        return;
    state.elapsed = std::fmod(state.elapsed, TickPeriod);
    refreshPad(state.memory);
    for (U32 i = 0; i < runs; ++i)
        executeCodes(state, i == 0 && testRun.every && testRun.frame % testRun.every == 0);
}
}

iGeckoCheckResult iGeckoCheck(const char* text, iGeckoFormat format, iGeckoLineReport* reports, S32 maxReports)
{
    Code code = parse(text, format);
    Memory memory;
    if (!code.lines.empty())
        registerGame(memory);
    Runner runner(memory, true, false);
    const auto result = runner.run(code);
    if (reports)
    {
        for (S32 i = 0; i < maxReports && i < result.lineCount; ++i)
        {
            const Verdict& verdict = runner.verdicts[i];
            reports[i].line = code.lines[i].number;
            reports[i].status = verdict.status;
            std::snprintf(reports[i].text, sizeof(reports[i].text), "%s", verdict.text.c_str());
        }
    }
    return result;
}

void iGeckoSetActive(const iGeckoActiveCode* codes, S32 n)
{
    if (active)
    {
        restoreTables(active->memory, active->restores);
        active.reset();
    }
    if (!codes || n <= 0 || static_cast<U32>(n) > MaxCodes)
        return;
    std::unique_ptr<State> next(new State);
    registerGame(next->memory);
    U32 lines = 0;
    for (S32 i = 0; i < n; ++i)
    {
        Code code = parse(codes[i].text, codes[i].format);
        if (testRun.every && codes[i].name)
            code.name = codes[i].name;
        lines += static_cast<U32>(code.lines.size());
        if (lines > MaxLines)
            return;
        if (runnable(Runner(next->memory, true, false).run(code).status))
            next->codes.push_back(std::move(code));
    }
    if (!next->codes.empty())
        active = std::move(next);
}

void iGeckoGameTick(F32 dt)
{
    tick(dt);
}

void iGeckoMenuTick(F32 dt)
{
    tick(dt);
}

void iGeckoStartupPass()
{
    testRun = loadTestRun();
    if (!testRun.codes.empty())
    {
        std::vector<iGeckoActiveCode> enabled;
        for (const TestCode& code : testRun.codes)
        {
            if (!code.enabled)
                continue;
            enabled.push_back({ code.name.c_str(), code.text.c_str(), code.format });
            if (testRun.every)
            {
                const Code parsed = parse(code.text.c_str(), code.format);
                std::vector<iGeckoLineReport> reports(parsed.lines.size());
                const auto result = iGeckoCheck(code.text.c_str(), code.format, reports.data(),
                                                static_cast<S32>(reports.size()));
                std::printf("tssm: gecko test: %s status %d\n", code.name.c_str(), result.status);
                for (const auto& line : reports)
                    std::printf("tssm: gecko test: check %s line %d [%d] %s\n",
                                code.name.c_str(), line.line, line.status, line.text);
            }
        }
        iGeckoSetActive(enabled.data(), static_cast<S32>(enabled.size()));
    }
    if (active)
        executeCodes(*active, testRun.every != 0);
}

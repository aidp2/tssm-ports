#include "iGeckoTest.h"

#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <set>
#include <utility>

namespace Gecko
{
namespace
{
U32 number(const char* name)
{
    const char* text = std::getenv(name);
    if (!text || *text < '0' || *text > '9')
        return 0;
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    return *end || value > UINT32_MAX ? 0 : static_cast<U32>(value);
}
}

TestRun loadTestRun()
{
    TestRun run;
    const char* path = std::getenv("TSSM_TEST_CODES");
    if (!path || !*path)
        return run;
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        std::printf("tssm: gecko test: could not open code file\n");
        return run;
    }

    std::set<std::pair<iGeckoFormat, std::string>> enabled;
    iGeckoFormat format = IGECKO_FORMAT_UNKNOWN;
    bool readingEnabled = false;
    size_t length = 0;
    TestCode* code = nullptr;
    for (std::string line; std::getline(stream, line);)
    {
        length += line.size() + 1;
        if (length > 1024 * 1024 || run.codes.size() >= 512)
        {
            std::printf("tssm: gecko test: code file exceeds limits\n");
            return {};
        }
        const size_t start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos)
            continue;
        line = line.substr(start, line.find_last_not_of(" \t\r") - start + 1);
        if (line[0] == '[')
        {
            format = line == "[Gecko]" || line == "[Gecko_Enabled]" ? IGECKO_FORMAT_GECKO :
                     line == "[ActionReplay]" || line == "[ActionReplay_Enabled]" ? IGECKO_FORMAT_AR :
                     IGECKO_FORMAT_UNKNOWN;
            readingEnabled = line == "[Gecko_Enabled]" || line == "[ActionReplay_Enabled]";
            code = nullptr;
        }
        else if (format != IGECKO_FORMAT_UNKNOWN && line[0] == '$')
        {
            std::string name = line.substr(1);
            if (format == IGECKO_FORMAT_GECKO)
            {
                const size_t creator = name.find(" [");
                if (creator != std::string::npos)
                    name.resize(creator);
            }
            if (readingEnabled)
            {
                enabled.emplace(format, std::move(name));
            }
            else
            {
                run.codes.push_back({ std::move(name), {}, format });
                code = &run.codes.back();
            }
        }
        else if (code)
        {
            code->text += line;
            code->text += '\n';
        }
    }

    for (TestCode& entry : run.codes)
        entry.enabled = enabled.count({ entry.format, entry.name }) != 0;
    run.every = number("TSSM_TEST_CODELOG");
    run.offFrame = number("TSSM_TEST_CODE_OFF_FRAME");
    return run;
}
}

#ifndef IGECKO_TEST_H
#define IGECKO_TEST_H

#include "iGecko.h"

#include <string>
#include <vector>

namespace Gecko
{
struct TestCode
{
    std::string name;
    std::string text;
    iGeckoFormat format;
    bool enabled = false;
};

struct TestRun
{
    std::vector<TestCode> codes;
    U32 every = 0;
    U32 offFrame = 0;
    U32 frame = 0;
};

TestRun loadTestRun();
}

#endif

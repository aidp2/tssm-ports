// PC-only, co-op (docs/MULTIPLAYER.md 19, docs/GHOST.md "Co-op"): the GHOST
// message's body check, apart from iNetProto.cpp so the wire protocol itself
// stays free of game headers. A body is accepted only when the time trial
// ghost's own decoders (iGhostNet.h, pure) take it: BEST, WANT, PART or MODE at its
// exact size, every field in range. Those decoders are canonical (what they
// take encodes back to the same bytes), so the GHOST message is too.

#include "iNetProto.h"

#include "iGhostNet.h"

namespace iNet {

static_assert((size_t)kGhostMsgMax == (size_t)iGhostNet::kMaxMessage,
              "GHOST's body is one iGhostNet message");

bool ghost_body_valid(const uint8_t* d, size_t n)
{
    if (d == NULL || n == 0 || n > kGhostMsgMax)
        return false;
    switch (d[0])
    {
    case iGhostNet::MSG_BEST:
    {
        iGhostNet::Best b;
        return iGhostNet::DecodeBest(d, n, &b);
    }
    case iGhostNet::MSG_WANT:
    {
        iGhostNet::Want w;
        return iGhostNet::DecodeWant(d, n, &w);
    }
    case iGhostNet::MSG_MODE:
    {
        bool mine = false;
        return iGhostNet::DecodeMode(d, n, &mine);
    }
    case iGhostNet::MSG_PART:
    {
        iGhostNet::Part p;
        return iGhostNet::DecodePart(d, n, &p);
    }
    default:
        return false;
    }
}

} // namespace iNet

#pragma once

/** What a pad's buttons say about a combination, apart from SDL and the stream so that it can be tested. */
namespace PadCombo
{
    /** Whether this event is the press that completes the combination: exactly its buttons are down now,
     *  and one of them was not before. A release that leaves them down completes nothing. */
    inline bool completed(int before, int now, int mask)
    {
        return mask != 0 && now == mask && (now & ~before) != 0;
    }
}

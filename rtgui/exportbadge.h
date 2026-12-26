// SPDX-License-Identifier: GPL-3.0-or-later
// The small count beside the Export tab: how many jobs wait in the queue, and whether it is running.
#pragma once

#include <string>

namespace exportbadge
{

struct Badge {
    bool visible;
    std::string text;
    bool running;
};

// No badge for an empty queue; the count up to 99, then "99+".
inline Badge badgeFor(int qsize, bool running)
{
    if (qsize <= 0) {
        return Badge{false, std::string(), running};
    }
    return Badge{true, qsize > 99 ? std::string("99+") : std::to_string(qsize), running};
}

}

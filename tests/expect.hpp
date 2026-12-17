#pragma once

#include <cstdlib>
#include <iostream>

#define DOG_ASSERT(cond)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::cerr << "ASSERTION FAILED (" << __FILE__ << ":" << __LINE__ << "): " \
                      << #cond << "\n";                                               \
            std::abort();                                                             \
        }                                                                             \
    } while (false)

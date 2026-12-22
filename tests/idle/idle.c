/* A Queen that claims her type-ID and then does nothing. The rules are wrong if this wins matches, so CI
 * plays every sample against it. */
#include "ants.h"

int main(void) {
    for (;;) {
        ants_kick();
        ants_set_type(*(const uint32_t *)ANTS_SCRATCHPAD);
        ants_yield();
    }
}

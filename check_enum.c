#include "tuxcorert/tuxcorert_proto.h"
#include <stdio.h>

int main() {
    printf("sizeof(tuxcorertd_msg_flags_t) = %zu\n", sizeof(tuxcorertd_msg_flags_t));
    printf("sizeof(uint32_t) = %zu\n", sizeof(uint32_t));
    return 0;
}
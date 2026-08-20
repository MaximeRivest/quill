#include "demo_cli.h"

#include <errno.h>
#include <stdlib.h>

int quill_demo_parse_delay(const char *text, int max_ms, int *delay_ms) {
    if (!text || !text[0] || !delay_ms || max_ms < 0 ||
        text[0] < '0' || text[0] > '9')
        return -1;

    errno = 0;
    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || parsed < 0 ||
        parsed > max_ms)
        return -1;

    *delay_ms = (int)parsed;
    return 0;
}

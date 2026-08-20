#pragma once

#include <stddef.h>
#include <string.h>

enum quill_input_role {
    QUILL_INPUT_ROLE_PEN = 0,
    QUILL_INPUT_ROLE_POWER,
    QUILL_INPUT_ROLE_TOUCH,
    QUILL_INPUT_ROLE_COUNT,
};

static inline const char *quill_input_role_name(enum quill_input_role role) {
    switch (role) {
        case QUILL_INPUT_ROLE_PEN: return "pen";
        case QUILL_INPUT_ROLE_POWER: return "power";
        case QUILL_INPUT_ROLE_TOUCH: return "touch";
        default: return "unknown";
    }
}

static inline int quill_input_name_matches(const char *name,
                                           enum quill_input_role role) {
    char lower[128] = {0};
    for (size_t i = 0; i + 1 < sizeof lower && name[i]; ++i)
        lower[i] = name[i] >= 'A' && name[i] <= 'Z' ? name[i] + ('a' - 'A') : name[i];

    switch (role) {
        case QUILL_INPUT_ROLE_PEN:
            return strstr(lower, "marker") || strstr(lower, "wacom") ||
                   strstr(lower, "digitizer");
        case QUILL_INPUT_ROLE_POWER:
            return strstr(lower, "powerkey") || strstr(lower, "power key");
        case QUILL_INPUT_ROLE_TOUCH:
            return strstr(lower, "touch") || strstr(lower, "_mt");
        default:
            return 0;
    }
}

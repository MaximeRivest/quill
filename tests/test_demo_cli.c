#include "demo_cli.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>

int main(void) {
    int parsed = -1;
    assert(quill_demo_parse_delay("0", 0, &parsed) == 0);
    assert(parsed == 0);
    assert(quill_demo_parse_delay("1", 0, &parsed) == -1);
    assert(quill_demo_parse_delay("12", 12, &parsed) == 0);
    assert(parsed == 12);
    assert(quill_demo_parse_delay("13", 12, &parsed) == -1);
    assert(quill_demo_parse_delay("+1", 12, &parsed) == -1);
    assert(quill_demo_parse_delay("-1", 12, &parsed) == -1);
    assert(quill_demo_parse_delay(" 1", 12, &parsed) == -1);
    assert(quill_demo_parse_delay("1ms", 12, &parsed) == -1);
    assert(quill_demo_parse_delay("", 12, &parsed) == -1);
    assert(quill_demo_parse_delay(NULL, 12, &parsed) == -1);
    assert(quill_demo_parse_delay("1", -1, &parsed) == -1);
    assert(quill_demo_parse_delay("1", 12, NULL) == -1);

    char int_limit[32];
    snprintf(int_limit, sizeof int_limit, "%d", INT_MAX);
    assert(quill_demo_parse_delay(int_limit, INT_MAX, &parsed) == 0);
    assert(parsed == INT_MAX);

    const int doubled_delay_limit = INT_MAX / 2;
    char safe_delay[32];
    char unsafe_delay[32];
    snprintf(safe_delay, sizeof safe_delay, "%d", doubled_delay_limit);
    snprintf(unsafe_delay, sizeof unsafe_delay, "%lld",
             (long long)doubled_delay_limit + 1);
    assert(quill_demo_parse_delay(safe_delay, doubled_delay_limit, &parsed) == 0);
    assert(parsed == doubled_delay_limit);
    assert(quill_demo_parse_delay(unsafe_delay, doubled_delay_limit, &parsed) == -1);
    assert(parsed == doubled_delay_limit);
    assert(quill_demo_parse_delay("999999999999999999999999999", INT_MAX,
                                  &parsed) == -1);
    assert(parsed * 2 <= INT_MAX);
    return 0;
}

#include <stdio.h>
#include <string.h>

#include "semver.h"

static int failures;

static void expect(bool cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        failures++;
    } else {
        printf("PASS: %s\n", msg);
    }
}

int main(void)
{
    expect(semver_is_newer("1.1.0", "1.0.0"), "1.1.0 is newer than 1.0.0");
    expect(semver_is_newer("v1.0.1", "1.0.0"), "v prefix is accepted");
    expect(!semver_is_newer("1.0.0", "1.0.0"), "installed version is ignored");
    expect(!semver_is_newer("1.0.0", "1.0.1"), "older version is ignored");
    expect(semver_cmp("1.10.0", "1.9.0") > 0, "numeric compare beats lexicographic compare");
    expect(semver_at_least("1.0.0", "1.0.0"), "minimum upgrade version accepts equal");
    expect(!semver_at_least("0.9.0", "1.0.0"), "minimum upgrade version rejects older firmware");
    expect(!semver_parse("1.0", &(int){0}, &(int){0}, &(int){0}), "incomplete versions are rejected");
    return failures ? 1 : 0;
}

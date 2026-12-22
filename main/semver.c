#include "semver.h"

#include <ctype.h>
#include <stddef.h>

bool semver_parse(const char *text, int *major, int *minor, int *patch)
{
    if (text == NULL || major == NULL || minor == NULL || patch == NULL) {
        return false;
    }
    while (*text && isspace((unsigned char)*text)) {
        text++;
    }
    if (*text == 'v' || *text == 'V') {
        text++;
    }

    int parts[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
        if (!isdigit((unsigned char)*text)) {
            return false;
        }
        int value = 0;
        int digits = 0;
        while (isdigit((unsigned char)*text)) {
            value = (value * 10) + (*text - '0');
            if (value > 9999) {
                return false;
            }
            text++;
            digits++;
        }
        if (digits == 0) {
            return false;
        }
        parts[i] = value;
        if (i < 2) {
            if (*text != '.') {
                return false;
            }
            text++;
        }
    }

    *major = parts[0];
    *minor = parts[1];
    *patch = parts[2];
    return true;
}

int semver_cmp(const char *a, const char *b)
{
    int a_maj = 0, a_min = 0, a_pat = 0;
    int b_maj = 0, b_min = 0, b_pat = 0;
    (void)semver_parse(a, &a_maj, &a_min, &a_pat);
    (void)semver_parse(b, &b_maj, &b_min, &b_pat);
    if (a_maj != b_maj) {
        return a_maj - b_maj;
    }
    if (a_min != b_min) {
        return a_min - b_min;
    }
    return a_pat - b_pat;
}

bool semver_is_newer(const char *candidate, const char *installed)
{
    int c_maj = 0, c_min = 0, c_pat = 0;
    int i_maj = 0, i_min = 0, i_pat = 0;
    if (!semver_parse(candidate, &c_maj, &c_min, &c_pat) ||
        !semver_parse(installed, &i_maj, &i_min, &i_pat)) {
        return false;
    }
    return semver_cmp(candidate, installed) > 0;
}

bool semver_at_least(const char *installed, const char *minimum)
{
    int i_maj = 0, i_min = 0, i_pat = 0;
    int m_maj = 0, m_min = 0, m_pat = 0;
    if (!semver_parse(installed, &i_maj, &i_min, &i_pat)) {
        return false;
    }
    if (minimum == NULL || minimum[0] == '\0') {
        return true;
    }
    if (!semver_parse(minimum, &m_maj, &m_min, &m_pat)) {
        return false;
    }
    return semver_cmp(installed, minimum) >= 0;
}

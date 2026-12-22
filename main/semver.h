#pragma once

#include <stdbool.h>

/* Parse MAJOR.MINOR.PATCH, optional leading 'v'. Returns false if invalid. */
bool semver_parse(const char *text, int *major, int *minor, int *patch);

/* Negative if a < b, 0 if equal, positive if a > b. Invalid versions compare as 0.0.0. */
int semver_cmp(const char *a, const char *b);

bool semver_is_newer(const char *candidate, const char *installed);
bool semver_at_least(const char *installed, const char *minimum);

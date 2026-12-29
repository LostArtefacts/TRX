// Reads the plain text strings files, one "key = value" line each.
#pragma once

#include <stddef.h>

typedef void (*GS_TEXT_ENTRY_FUNC)(
    const char *key, const char *value, void *user_data);

// Calls func for each entry of the strings file text, in file order. Lines
// that start with # and blank lines are skipped. The key is the text before
// the first =, and the value is the text after it, both trimmed. A value in
// double quotes keeps the spaces at its start and end. In a value, \n stands
// for a line break, \f for a page break and \\ for a backslash; any other
// backslash stays as it is.
// A line without = is reported with name and its line number, and skipped.
void GS_Text_Parse(
    const char *name, const char *data, size_t size, GS_TEXT_ENTRY_FUNC func,
    void *user_data);

// Returns the value of the last entry with key in the strings file text, for
// the caller to free, or nullptr if the text has no such entry.
char *GS_Text_GetValue(const char *data, size_t size, const char *key);

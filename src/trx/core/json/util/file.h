#pragma once

#include <trx/core/json.h>
#include <trx/core/result.h>
#include <trx/core/vfs.h>

typedef struct JSON_READ_IO JSON_READ_IO;

// Reads and parses the JSON5 file at path in vfs. A missing file sets the
// value to nullptr and is not a failure; a file that does not parse is
// reported with the path, the line and the column. Free the value with
// JSON_ValueFree().
RESULT JSONFile_ReadFrom(VFS *vfs, const char *path, JSON_VALUE **out_value);

// Parses size bytes of JSON5 text at data. A failure is reported with name,
// the line and the column. Free the value with JSON_ValueFree().
RESULT JSONFile_Parse(
    const char *name, const char *data, size_t size, JSON_VALUE **out_value);

// JSONFile_ReadFrom on the game tree.
RESULT JSONFile_Read(const char *path, JSON_VALUE **out_value);

// Reads and parses a JSON5 file that has to be there, reporting its absence as
// well as anything wrong with what it holds.
RESULT JSONFile_ReadRequired(const char *path, JSON_VALUE **out_value);

// Writes a JSON_VALUE pretty-printed to path in a writable folder of the game
// tree. A file that already holds the same text is left alone. Reports
// failure when the file cannot be opened.
RESULT JSONFile_Write(const char *path, JSON_VALUE *root);

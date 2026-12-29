#pragma once

#include <trx/core/vector.h>

// path names the copy in messages: its disk path, or its tree path for a copy
// that a source keeps off disk. data ends with a zero byte that size does not
// count. in_game_dir is true when the copy is also the file of the same name
// in the game folder given to GameStringLayers_Find.
typedef struct {
    char *lang;
    char *path;
    char *data;
    size_t size;
    bool in_game_dir;
} GAME_STRING_LAYER_FILE;

// Finds the string files that belong to the strings file at path in the
// virtual filesystem, such as cfg/strings.txt and cfg/strings-de.txt for
// "cfg/strings.txt". Returns a vector of GAME_STRING_LAYER_FILE with one entry
// for each layer that has such a file. Entries of one file come lowest layer
// first. game_dir is the tree path of a game folder, such as games/tr1, or
// nullptr. The caller releases the vector with GameStringLayers_Free.
VECTOR *GameStringLayers_Find(const char *path, const char *game_dir);

void GameStringLayers_Free(VECTOR *files);

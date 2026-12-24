#pragma once

#include <trx/game/items/types.h>

// Whether a clockwork beetle has already walked the path of the mapper.
bool Mapper_IsClaimed(const ITEM *item);
void Mapper_SetClaimed(ITEM *item, bool is_claimed);

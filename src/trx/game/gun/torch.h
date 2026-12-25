#pragma once

#include <trx/game/collision/types.h>
#include <trx/game/items/types.h>
#include <trx/game/objects/types.h>

// Puts the TR4 torch in Lara's left hand, burning or not, as she picks one up.
void Gun_Torch_Take(bool is_lit);

// Gives the position of the flame of the torch that Lara holds. Returns false
// if she holds no burning torch.
bool Gun_Torch_GetFlamePos(XYZ_32 *out_pos);

// Lets Lara light her torch from a fire, or light the fire from her torch,
// as she stands still before it with the action key held.
void Gun_Torch_FireCollision(
    int16_t item_num, ITEM *lara_item, COLL_INFO *coll);

// Lets Lara light the item with her burning torch. She starts as she stands
// still within the bounds before the item with the action key held, and holds
// the torch to it with the animation of the torch that is the given number
// of steps from the first one, raised by how far she stands above the item.
// Returns true on the frame of that animation in which the torch reaches the
// item.
bool Gun_Torch_LightItem(
    int16_t item_num, ITEM *lara_item, const OBJECT_BOUNDS *bounds,
    int32_t first_anim_idx, int32_t frame_num);

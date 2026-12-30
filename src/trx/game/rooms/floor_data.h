#pragma once

#include <trx/game/rooms/types.h>

void Room_ParseFloorData(const int16_t *floor_data, int32_t floor_data_size);
void Room_PopulateSectorData(
    SECTOR *sector, const int16_t *floor_data, int32_t floor_data_size,
    uint16_t start_index, uint16_t null_index);
void Room_ReadTriangulation(
    SURFACE *surface, int16_t func_data, int16_t tilt_data);

void Room_RegisterTriggerHandler(
    TRIGGER_OBJECT type,
    void (*handle_func)(
        const TRIGGER *trigger, const TRIGGER_CMD *cmd,
        TRIGGER_STATUS *status));
bool Room_TestTriggers(const ITEM *item);
bool Room_TestSectorTrigger(const ITEM *item, const SECTOR *sector);
// As Room_TestTriggers, with the heaviness stated rather than derived from the
// item. The flyby camera needs it: on the title level it tests the same point
// both ways.
bool Room_TestTriggersEx(const ITEM *item, bool is_heavy);
// Tests the heavy triggers of the sector of the item, where the item answers
// to a heavy switch whose targets hold exactly the required mask, as 1 to 30.
// Each such target turns on, and the mask on the trigger is ignored.
bool Room_TestHeavyTriggers(const ITEM *item, int32_t required_mask);
// Fires the items that the trigger on the sector of the item targets, and
// nothing else the trigger holds, such as flip maps. The item itself is left
// out.
void Room_TriggerSectorItems(int16_t item_num, const ITEM *item);
bool Room_IsAntiTrigger(TRIGGER_TYPE type);
// Lets the next key trigger fire the given part of its commands while Lara is
// busy with the animation that uses the receptacle. The trigger fires that part
// once, and fires in full when the animation ends.
void Room_ArmKeyTrigger(KEY_TRIGGER_PART part);

#define REGISTER_TRIGGER_HANDLER(cmd_type, handle_func)                        \
    __attribute__((constructor)) static void                                   \
    M_RegisterTriggerHandler##cmd_type(void)                                   \
    {                                                                          \
        Room_RegisterTriggerHandler(cmd_type, handle_func);                    \
    }

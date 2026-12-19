#pragma once

#include <trx/game/input/backends/base.h>

extern INPUT_BACKEND_IMPL g_Input_Controller;

// Uses recorded button and axis input when no controller is attached.
void Input_Controller_SetAssumeAttached(bool enabled);

// Returns the D-pad icon of a menu direction role, which the D-pad drives
// with or without a binding, and nullptr for any other role.
const char *Input_Controller_GetMenuDirectionName(INPUT_ROLE role);

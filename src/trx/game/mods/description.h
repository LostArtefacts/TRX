#pragma once

#include <stdint.h>

// Returns the sentence that says why a mod does not apply or why its startup
// scripts stopped, in the language with the code lang, for the caller to free:
// that it failed on its own, or which required mod it lacks and why. Returns
// nullptr where neither holds, such as for a mod that applies or is only
// switched off. A hidden mod is never named.
char *GameModDescription_GetReasonText(int32_t index, const char *lang);

// Returns the description of the switch of a mod in the language with the
// code lang, for the caller to free. It holds the description from the
// strings files of the mod, the sentence of GameModDescription_GetReasonText,
// and when a change of the switch applies.
char *GameModDescription_Build(int32_t index, const char *lang);

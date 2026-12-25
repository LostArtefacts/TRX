#pragma once

// Puts the first scales that stand tipped by the wrong amount of water back to
// rest, and sets back the switch target that the tip turned on. Returns false
// when no scales are waiting for a reset.
bool Scales_ResetTipped(void);

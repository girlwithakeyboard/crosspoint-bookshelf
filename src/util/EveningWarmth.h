#pragma once

// Warmer front light in the evening: between Evening Starts and Morning
// Starts the light uses Evening Warmth, otherwise the everyday warmth. The
// switch happens only when the period changes, so a warmth swipe in between
// stays as set (and is saved to that period's value).
namespace eveningWarmth {
// Call from the main loop; checks the clock about every 30 seconds.
void tick();
// True while the evening warmth applies.
bool isEvening();
}  // namespace eveningWarmth

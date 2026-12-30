#pragma once

// How many samples the audio device asks for at a time. The device fills its
// buffer from its own thread, so a small one is enough and keeps the delay
// short.
#define AUDIO_SAMPLES 500

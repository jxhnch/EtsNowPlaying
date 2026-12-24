#pragma once

#include "semantic_pulse.h"

#include <cstdint>

struct scs_input_init_params_t;

namespace ep {

// The game's radio has no API, but its controls can be "pressed" through the input SDK: the plugin registers a
// semantical input device whose inputs are named after the game mixes (radionext, radioprev, radioup, radiodown,
// radiotoggle). The default controls.sii already ORs "semantical.<mix>?0" into each of these mixes.
//
// RadioInputInit/Shutdown are called from scs_input_init/scs_input_shutdown (game thread). The game may call them before
// or after the telemetry init, so they do not depend on anything else of the plugin.
int32_t RadioInputInit(uint32_t version, const scs_input_init_params_t* params);
void RadioInputShutdown();
bool RadioInputRegistered();
// Any thread: press the control once. Ignored (false) if the device is not registered.
bool RadioInputPress(RadioControl c);
// True if the game has activated the device (it asks it for events). Activation state as reported by the game.
bool RadioInputActive();

}  // namespace ep

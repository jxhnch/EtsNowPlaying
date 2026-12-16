#include "radio_input.h"

#include "common.h"
#include "log.h"

extern "C" {
#include <scssdk_input.h>
}

namespace ep {
namespace {

SemanticPulser g_pulser;
std::atomic<bool> g_registered{false};
std::atomic<bool> g_active{false};

// The input names must be the game mix names: a semantical device feeds "semantical.<name>" in controls.sii.
const scs_input_device_input_t kInputs[kRadioControlCount] = {
    {"radionext", "Radio next station", SCS_VALUE_TYPE_bool},
    {"radioprev", "Radio previous station", SCS_VALUE_TYPE_bool},
    {"radioup", "Radio volume up", SCS_VALUE_TYPE_bool},
    {"radiodown", "Radio volume down", SCS_VALUE_TYPE_bool},
    {"radiotoggle", "Radio on off", SCS_VALUE_TYPE_bool},
};

SCSAPI_VOID OnActive(const scs_u8_t active, const scs_context_t) {
    g_active = active != 0;
    Logf("RADIO-INPUT device %s", active ? "active" : "inactive");
}

SCSAPI_RESULT OnEvent(scs_input_event_t* const event, const scs_u32_t flags, const scs_context_t) {
    PulseEvent pe;
    const bool first = (flags & SCS_INPUT_EVENT_CALLBACK_FLAG_first_in_frame) != 0;
    const bool activation = (flags & SCS_INPUT_EVENT_CALLBACK_FLAG_first_after_activation) != 0;
    if (!event || !g_pulser.Next(GetTickCount64(), first, activation, pe)) return SCS_RESULT_not_found;
    event->input_index = static_cast<scs_u32_t>(pe.input);
    event->value_bool.value = pe.pressed ? 1 : 0;
    if (pe.pressed) Logf("RADIO-INPUT press %s", RadioControlMix(static_cast<RadioControl>(pe.input)));
    return SCS_RESULT_ok;
}

}  // namespace

// Called from scs_input_init in plugin.cpp.
scs_result_t RadioInputInit(const scs_u32_t version, const scs_input_init_params_t* const params) {
    if (version != SCS_INPUT_VERSION_1_00 || !params) return SCS_RESULT_unsupported;
    const auto* p = static_cast<const scs_input_init_params_v100_t*>(params);
    if (!p->register_device) return SCS_RESULT_unsupported;
    static_assert(sizeof(kInputs) / sizeof(kInputs[0]) == kRadioControlCount, "one input per radio control");
    g_pulser.Clear();

    scs_input_device_t device{};
    device.name = "etsnowplaying";
    device.display_name = "EtsNowPlaying gamepad media";
    device.type = SCS_INPUT_DEVICE_TYPE_semantical;
    device.input_count = kRadioControlCount;
    device.inputs = kInputs;
    device.callback_context = nullptr;
    device.input_active_callback = OnActive;
    device.input_event_callback = OnEvent;
    const scs_result_t r = p->register_device(&device);
    g_registered = r == SCS_RESULT_ok;
    if (p->common.log) {
        p->common.log(r == SCS_RESULT_ok ? SCS_LOG_TYPE_message : SCS_LOG_TYPE_warning,
                      r == SCS_RESULT_ok ? "[EtsNowPlaying] radio input device registered"
                                         : "[EtsNowPlaying] radio input device could not be registered");
    }
    // Not fatal: the plugin keeps working, gamepad commands for the radio are simply ignored.
    return SCS_RESULT_ok;
}

void RadioInputShutdown() {
    g_registered = false;
    g_active = false;
    g_pulser.Clear();
}

bool RadioInputRegistered() { return g_registered.load(); }
bool RadioInputActive() { return g_active.load(); }

bool RadioInputPress(RadioControl c) {
    if (!g_registered.load()) return false;
    g_pulser.Request(c, GetTickCount64());
    return true;
}

}  // namespace ep

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct WcProbeCheck {
    std::string name;
    bool ok;
    std::string detail;
};

using WcProbeStepFn = void (*)(const char *step_msg, void *ctx);

/* Initialize WTF + JSC + WebCore names and render a real HTML5 + CSS3 + JS
 * document into a pre-allocated ARGB32 (PPC32 BE 0xAARRGGBB) framebuffer.
 * Returns true if the document parsed, executed JS, laid out, and painted. */
bool wc_probe_run(
    int width,
    int height,
    uint8_t *argb_buf,
    int stride_bytes,
    std::vector<WcProbeCheck> &checks_out,
    WcProbeStepFn step_cb,
    void *step_ctx);

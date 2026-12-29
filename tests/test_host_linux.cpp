// renderer_test on Linux: what it takes of the window's side (platform/linux/linux_host.h)
#include <imgui.h>

#include "platform/linux/linux_host.h"

namespace linuxhost {
WindowView& View() {
    static WindowView v;
    return v;
}
void Post(uint32_t) {}
void UiNewFrame() {
    ImGui::GetIO().DisplaySize = ImVec2(float(View().width), float(View().height));
    ImGui::GetIO().DeltaTime = 1.0f / 60;
}
}  // namespace linuxhost

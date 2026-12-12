#include "render.h"

#include <memory>
#include <utility>

#include "application/gui_application.h"

namespace crossdesk {

Render::Render() : Render(nullptr) {}

Render::Render(std::unique_ptr<ConfigCenter> config)
    : application_(std::make_unique<GuiApplication>(std::move(config))) {}

Render::~Render() = default;

int Render::Run(bool login_launch, const SupportConfig& support_config) {
  return application_->Run(login_launch, support_config);
}
#ifdef _WIN32
int Render::RunUnattended(void* stop_event, UnattendedPower& power) {
  return application_->RunUnattended(stop_event, power);
}
#endif

} // namespace crossdesk

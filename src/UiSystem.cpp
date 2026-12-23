#include "lazuli/UiSystem.hpp"
#include "lazuli/Binding.hpp"
#include "lazuli/Log.hpp"
#include <SDL3/SDL.h>
#include <stb_image_write.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>
namespace lazuli {
namespace {
using ScrollStates = std::vector<std::pair<std::string, std::pair<float, float>>>;
void capture_scroll(const Element *element, const std::string &path,
                    ScrollStates &states) {
  const auto state = element->scroll_state();
  if (state.first != 0.0F || state.second != 0.0F) {
    states.emplace_back(path, state);
  }
  const auto &children = element->children();
  for (std::size_t i = 0; i < children.size(); ++i) {
    capture_scroll(children[i].get(), path + "/" + std::to_string(i), states);
  }
}

void restore_scroll(Element *element, const std::string &path,
                    const ScrollStates &states) {
  for (const auto &entry : states) {
    if (entry.first == path) {
      element->set_scroll_state(entry.second.first, entry.second.second);
      break;
    }
  }
  const auto &children = element->children();
  for (std::size_t i = 0; i < children.size(); ++i) {
    restore_scroll(children[i].get(), path + "/" + std::to_string(i), states);
  }
}

Element *find_blocking_element(Element *element, const Vec2 &point) {
  if (element == nullptr || !element->style().visible ||
      !element->bounds().contains(point)) {
    return nullptr;
  }
  const ComputedStyle &style = element->visual_style();
  if (style.background.has_value() || style.borderImage.has_value() ||
      style.backgroundImage.has_value()) {
    return element;
  }
  for (const ElementPtr &child : element->children()) {
    if (Element *found = find_blocking_element(child.get(), point)) {
      return found;
    }
  }
  return nullptr;
}
std::string base64_encode(const std::uint8_t *data, std::size_t size) {
  static constexpr char table[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 2 < size) {
    const std::uint32_t value = (static_cast<std::uint32_t>(data[i]) << 16) |
                                (static_cast<std::uint32_t>(data[i + 1]) << 8) |
                                static_cast<std::uint32_t>(data[i + 2]);
    out.push_back(table[(value >> 18) & 0x3F]);
    out.push_back(table[(value >> 12) & 0x3F]);
    out.push_back(table[(value >> 6) & 0x3F]);
    out.push_back(table[value & 0x3F]);
    i += 3;
  }
  if (i < size) {
    const std::uint32_t value = static_cast<std::uint32_t>(data[i]) << 16 |
                                (i + 1 < size
                                     ? static_cast<std::uint32_t>(data[i + 1]) << 8
                                     : 0);
    out.push_back(table[(value >> 18) & 0x3F]);
    out.push_back(table[(value >> 12) & 0x3F]);
    out.push_back(i + 1 < size ? table[(value >> 6) & 0x3F] : '=');
    out.push_back('=');
  }
  return out;
}

std::string escape_dump(std::string value) {
  std::string out;
  out.reserve(value.size());
  for (const char c : value) {
    if (c == '\\') {
      out += "\\\\";
    } else if (c == '"') {
      out += "\\\"";
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else if (c == '\t') {
      out += "\\t";
    } else {
      out.push_back(c);
    }
  }
  return out;
}

void dump_element(const Element *element, std::ostringstream &out, int depth) {
  if (element == nullptr) {
    return;
  }
  const std::string indent(static_cast<std::size_t>(depth) * 2, ' ');
  out << indent << "<" << element->tag();
  if (!element->id().empty()) {
    out << " id=\"" << escape_dump(element->id()) << "\"";
  }
  if (!element->classes().empty()) {
    out << " class=\"";
    for (std::size_t i = 0; i < element->classes().size(); ++i) {
      if (i > 0) {
        out << " ";
      }
      out << escape_dump(element->classes()[i]);
    }
    out << "\"";
  }
  for (const auto &[key, value] : element->attributes()) {
    if (key == "id" || key == "class") {
      continue;
    }
    out << " " << key << "=\"" << escape_dump(value) << "\"";
  }
  const Rect bounds = element->bounds();
  const Size measured = element->measured();
  out << " bounds=(" << bounds.x << "," << bounds.y << "," << bounds.width << ","
      << bounds.height << ")";
  out << " measured=(" << measured.width << "," << measured.height << ")";
  if (element->has_click_handler()) {
    out << " onClick=\"" << escape_dump(element->click_handler()) << "\"";
  }
  if (!element->style().visible) {
    out << " hidden";
  }
  out << ">\n";
  for (const auto &child : element->children()) {
    dump_element(child.get(), out, depth + 1);
  }
  out << indent << "</" << element->tag() << ">\n";
}

bool element_in_tree(const Element *root, const Element *target) {
  if (root == nullptr || target == nullptr) {
    return false;
  }
  if (root == target) {
    return true;
  }
  for (const ElementPtr &child : root->children()) {
    if (element_in_tree(child.get(), target)) {
      return true;
    }
  }
  return false;
}
ControllerType controller_type(SDL_GamepadType type) {
  switch (type) {
  case SDL_GAMEPAD_TYPE_XBOX360:
    return ControllerType::Xbox360;
  case SDL_GAMEPAD_TYPE_XBOXONE:
    return ControllerType::Durango;
  case SDL_GAMEPAD_TYPE_PS3:
    return ControllerType::PS3;
  case SDL_GAMEPAD_TYPE_PS4:
  case SDL_GAMEPAD_TYPE_PS5:
    return ControllerType::Orbis;
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    return ControllerType::Switch;
  default:
    return ControllerType::Unknown;
  }
}

std::string tooltip_set_for(ControllerType type) {
  switch (type) {
  case ControllerType::Orbis:
    return "Orbis";
  case ControllerType::Xbox360:
    return "Xbox360";
  case ControllerType::PS3:
    return "PS3";
  case ControllerType::Switch:
  case ControllerType::Durango:
  case ControllerType::Unknown:
    return "Durango";
  }
  return "Durango";
}

UiSound default_sound_for(const std::string &handler) {
  if (handler.rfind("open:", 0) == 0 || handler.rfind("overlay.toasts.", 0) == 0 ||
      handler == "lazuli.modal.block") {
    return UiSound::None;
  }
  if (handler == "quit" ||
      (handler.size() > 5 && handler.rfind(".back") == handler.size() - 5)) {
    return UiSound::Back;
  }
  return UiSound::Press;
}
} // namespace

UiSystem::UiSystem(SDL_Renderer *renderer, std::filesystem::path ui_docs_root,
                   std::filesystem::path public_root,
                   std::filesystem::path i18n_root)
    : renderer_(renderer, std::move(public_root)),
      registry_(ElementRegistry::instance()),
      ui_docs_root_(std::move(ui_docs_root)), i18n_root_(std::move(i18n_root)) {
}

UiSystem::~UiSystem() = default;
bool UiSystem::initialize() {
  register_builtin_elements();
  if (!document_.load_directory(ui_docs_root_)) {
    for (const std::string &error : document_.errors()) {
      log::error(std::string{"ui: "} + error);
    }
    return false;
  }

  register_handlers();
  i18n_.load_language("en", i18n_root_);
  detect_controller_type();
  return true;
}

void UiSystem::set_language(const std::string &language) {
  i18n_.load_language(language, i18n_root_);
  renderer_.set_default_font(language_font_ ? language_font_(language)
                                            : i18n_.font_for_language());
  dirty_ = true;
}

void UiSystem::set_controller_type(ControllerType type) {
  if (controller_type_ == type) {
    return;
  }
  controller_type_ = type;
  renderer_.set_tooltip_set(tooltip_set_for(type));
}

void UiSystem::detect_controller_type() {
  int count = 0;
  SDL_JoystickID *ids = SDL_GetGamepads(&count);
  ControllerType detected = ControllerType::Unknown;
  if (ids != nullptr) {
    for (int i = 0; i < count; ++i) {
      const ControllerType type =
          controller_type(SDL_GetGamepadTypeForID(ids[i]));
      if (type != ControllerType::Unknown) {
        detected = type;
        break;
      }
    }
    SDL_free(ids);
  }
  set_controller_type(detected);
}

void UiSystem::register_screen(ScreenPtr screen) {
  if (screen == nullptr) {
    return;
  }
  std::string id(screen->id());
  screens_[std::move(id)] = std::move(screen);
}

void UiSystem::refresh_tooltips(const Json &data) {
  std::vector<TooltipHint> hints;
  const auto label_for = [this](const std::string &label) {
    std::string inner = label;
    if (inner.size() >= 4 && inner.starts_with("{{") && inner.ends_with("}}")) {
      inner = inner.substr(2, inner.size() - 4);
    }
    if (inner.starts_with("t:")) {
      const std::string key = inner.substr(2);
      if (translator_) {
        if (const std::optional<std::string> override_text = translator_(key)) {
          return *override_text;
        }
      }
      return i18n_.translate(key);
    }
    return inner;
  };
  if (data.is_object()) {
    const auto found = data.find("tooltips");
    if (found != data.end() && found->is_array()) {
      for (const Json &entry : *found) {
        if (!entry.is_object()) {
          continue;
        }
        TooltipHint hint;
        hint.icon = entry.value("icon", "");
        hint.label = label_for(entry.value("label", ""));
        hint.action = entry.value("action", "");
        hints.push_back(std::move(hint));
      }
      renderer_.set_tooltips(std::move(hints));
      return;
    }
  }
  if (const ViewDefinition *definition = document_.find_view(current_view_)) {
    hints.reserve(definition->tooltips.size());
    for (const TooltipDefinition &tooltip : definition->tooltips) {
      hints.push_back(
          TooltipHint{tooltip.icon, label_for(tooltip.label), tooltip.action});
    }
  }
  renderer_.set_tooltips(std::move(hints));
}

void UiSystem::focus_element(const std::string &id) {
  pending_focus_id_ = id;
  pending_focus_ = true;
  focus_engaged_ = true;
  dirty_ = true;
}

void UiSystem::set_focus_scope(const std::string &id) {
  focus_scope_id_ = id;
  pending_focus_id_.clear();
  pending_focus_ = true;
  focus_engaged_ = true;
  dirty_ = true;
}

void UiSystem::push_toast(std::string title, std::string message,
                          ToastVariant variant, std::string on_click) {
  Toast toast;
  toast.title = std::move(title);
  toast.message = std::move(message);
  toast.on_click = std::move(on_click);
  toast.variant = variant;
  toast.expires_at =
      SDL_GetTicks() + static_cast<std::uint64_t>(NotificationHub::kToastLifetimeMs);
  notifications_.push(std::move(toast));
  if (sounds_.effect) {
    sounds_.effect(variant == ToastVariant::Error ? "toast.error"
                                                  : "toast.show");
  }
  overlay_dirty_ = true;
}

void UiSystem::update_notifications() {
  if (notifications_.expire(SDL_GetTicks())) {
    if (sounds_.effect) {
      sounds_.effect("toast.hide");
    }
    overlay_dirty_ = true;
  }
}

void UiSystem::register_handlers() {
  handlers_.bind("go", [this](std::string_view argument) {
    navigate(std::string(argument));
  });
  handlers_.bind("open", [](std::string_view argument) {
    const std::string url(argument);
    if (url.empty() || url == "#") {
      return;
    }
    if (!SDL_OpenURL(url.c_str())) {
      log::warn(std::string{"ui: failed to open url "} + url);
    }
  });
  handlers_.bind("lazuli.modal.block", [](std::string_view) {});
}

void UiSystem::navigate(const std::string &view_id) {
  if (!screens_.contains(view_id) || !document_.has_view(view_id)) {
    log::warn(std::string{"ui: cannot navigate to "} + view_id);
    return;
  }
  if (!current_view_.empty() && current_view_ != view_id) {
    back_stack_.push_back(current_view_);
  }
  current_view_ = view_id;
  view_entered_ticks_ = SDL_GetTicks();
  const auto screen = screens_.find(current_view_);
  if (screen != screens_.end()) {
    screen->second->on_enter();
  }
  dirty_ = true;
}

void UiSystem::navigate_back() {
  if (back_stack_.empty()) {
    return;
  }
  current_view_ = back_stack_.back();
  back_stack_.pop_back();
  view_entered_ticks_ = SDL_GetTicks();
  const auto screen = screens_.find(current_view_);
  if (screen != screens_.end()) {
    screen->second->on_enter();
  }
  dirty_ = true;
}

bool UiSystem::load_view_xml(const std::string &view_id,
                             const std::filesystem::path &path,
                             std::string *error) {
  if (!screens_.contains(view_id) || !document_.has_view(view_id)) {
    if (error != nullptr) {
      *error = "unknown view " + view_id;
    }
    return false;
  }
  std::string message;
  if (!document_.replace_view_from_file(path, view_id, &message)) {
    if (error != nullptr) {
      *error = std::move(message);
    }
    return false;
  }
  dirty_ = true;
  return true;
}

void UiSystem::dispatch(const std::string &handler) {
  if (handler.rfind("overlay.toasts.click:", 0) == 0 ||
      handler.rfind("overlay.toasts.dismiss:", 0) == 0) {
    const std::size_t colon = handler.find(':');
    const std::string argument = handler.substr(colon + 1);
    const std::uint64_t id = std::strtoull(argument.c_str(), nullptr, 10);
    std::string action;
    if (const Toast *toast = notifications_.find(id)) {
      action = toast->on_click;
    }
    if (notifications_.dismiss(id, SDL_GetTicks())) {
      if (sounds_.effect) {
        sounds_.effect("toast.hide");
      }
      overlay_dirty_ = true;
    }
    if (!action.empty()) {
      dispatch(action);
    }
    return;
  }
  const std::size_t colon = handler.find(':');
  if (colon != std::string::npos) {
    const std::string name = handler.substr(0, colon);
    const std::string argument = handler.substr(colon + 1);
    if (handlers_.invoke(name, argument)) {
      dirty_ = true;
      return;
    }
  }
  const auto screen = screens_.find(current_view_);
  if (screen != screens_.end() &&
      screen->second->action(handler, services_)) {
    dirty_ = true;
    return;
  }
  if (handler == "quit" && quit_) {
    quit_();
  }
}

UiSound UiSystem::sound_for_handler(const std::string &handler) {
  return sound_for_ ? sound_for_(handler) : default_sound_for(handler);
}

void UiSystem::play_sound_for(const std::string &handler) {
  switch (sound_for_handler(handler)) {
  case UiSound::None:
    return;
  case UiSound::Back:
    if (sounds_.back) {
      sounds_.back();
    }
    return;
  case UiSound::Press:
    if (sounds_.press) {
      sounds_.press();
    }
    return;
  }
}

void UiSystem::rebuild() {
  hover_chain_.clear();
  active_text_ = nullptr;
  scroll_target_ = nullptr;
  scroll_finger_ = 0;
  scroll_dragged_ = false;
  touch_active_ = false;
  active_slider_ = nullptr;
  slider_finger_ = 0;
  slider_mouse_drag_ = false;
  active_slider_on_change_.clear();
  active_slider_start_value_ = 0;
  active_slider_last_value_ = 0;
  ScrollStates scroll_states;
  if (tree_ != nullptr && built_view_ == current_view_) {
    capture_scroll(tree_.get(), "", scroll_states);
  }
  built_view_ = current_view_;
  const auto screen = screens_.find(current_view_);
  if (screen == screens_.end()) {
    return;
  }
  update_panorama();
  const Json data = screen->second->data(services_);
  refresh_tooltips(data);
  DataContext context(data, &i18n_, translator_);
  ViewBuilder builder(document_, registry_);
  tree_ = builder.build(current_view_, context);
  if (tree_ == nullptr) {
    return;
  }
  ComputedStyle root_style = tree_->style();
  root_style.width = static_cast<float>(logical_width_);
  root_style.height = static_cast<float>(logical_height_);
  tree_->set_style(root_style);
  tree_->measure(renderer_);
  tree_->arrange(Rect{0.0F, 0.0F, static_cast<float>(logical_width_),
                      static_cast<float>(logical_height_)});
  if (!scroll_states.empty()) {
    restore_scroll(tree_.get(), "", scroll_states);
  }
  tree_->seed_clock(view_entered_ticks_);
  focus_order_.clear();
  Element *scope_root = tree_.get();
  if (!focus_scope_id_.empty()) {
    Element *scope = tree_->find_by_id(focus_scope_id_);
    if (scope == nullptr) {
      focus_scope_id_.clear();
    } else {
      scope_root = scope;
    }
  }
  collect_focusables(scope_root);
  if (pending_focus_) {
    pending_focus_ = false;
    int target = 0;
    if (!pending_focus_id_.empty()) {
      for (std::size_t index = 0; index < focus_order_.size(); ++index) {
        if (focus_order_[index]->id() == pending_focus_id_) {
          target = static_cast<int>(index);
          break;
        }
      }
    }
    pending_focus_id_.clear();
    if (!focus_order_.empty()) {
      focus_ = std::clamp(target, 0, static_cast<int>(focus_order_.size()) - 1);
      focus_engaged_ = true;
    }
  }
  if (focus_ >= static_cast<int>(focus_order_.size())) {
    focus_ =
        focus_order_.empty() ? 0 : static_cast<int>(focus_order_.size()) - 1;
  }
  if (focus_engaged_) {
    apply_focus();
  }
  dirty_ = false;
  rebuild_overlay();
}

void UiSystem::rebuild_overlay() {
  overlay_dirty_ = false;
  hover_chain_.clear();
  scroll_target_ = nullptr;
  scroll_finger_ = 0;
  scroll_dragged_ = false;
  touch_active_ = false;
  if (active_slider_ != nullptr &&
      element_in_tree(overlay_tree_.get(), active_slider_)) {
    active_slider_ = nullptr;
    slider_finger_ = 0;
    slider_mouse_drag_ = false;
    active_slider_on_change_.clear();
    active_slider_start_value_ = 0;
  }
  ScrollStates scroll_states;
  if (overlay_tree_ != nullptr) {
    if (element_in_tree(overlay_tree_.get(), active_text_)) {
      active_text_ = nullptr;
    }
    capture_scroll(overlay_tree_.get(), "", scroll_states);
  }
  overlay_tree_ = nullptr;
  const auto overlay = screens_.find("overlay");
  if (overlay == screens_.end()) {
    return;
  }
  const Json data = overlay->second->data(services_);
  if (!data.value("overlayVisible", false)) {
    return;
  }
  DataContext context(data, &i18n_, translator_);
  ViewBuilder builder(document_, registry_);
  ElementPtr tree = builder.build("overlay", context);
  if (tree == nullptr) {
    return;
  }
  ComputedStyle root_style = tree->style();
  root_style.width = static_cast<float>(logical_width_);
  root_style.height = static_cast<float>(logical_height_);
  tree->set_style(root_style);
  tree->measure(renderer_);
  tree->arrange(Rect{0.0F, 0.0F, static_cast<float>(logical_width_),
                     static_cast<float>(logical_height_)});
  if (!scroll_states.empty()) {
    restore_scroll(tree.get(), "", scroll_states);
  }
  overlay_tree_ = std::move(tree);
}

void UiSystem::collect_focusables(Element *element) {
  if (element == nullptr || !element->style().visible) {
    return;
  }
  if (element->interactive()) {
    focus_order_.push_back(element);
  }
  for (const ElementPtr &child : element->children()) {
    collect_focusables(child.get());
  }
}

bool UiSystem::focus_path(Element *element, const Element *target,
                          std::vector<Element *> &path) const {
  if (element == nullptr || target == nullptr) {
    return false;
  }
  path.push_back(element);
  if (element == target) {
    return true;
  }
  for (const ElementPtr &child : element->children()) {
    if (focus_path(child.get(), target, path)) {
      return true;
    }
  }
  path.pop_back();
  return false;
}

void UiSystem::apply_focus() {
  for (Element *e : hover_chain_) {
    e->set_hovered(false);
  }
  hover_chain_.clear();
  if (focus_order_.empty()) {
    return;
  }
  Element *target = focus_order_[static_cast<std::size_t>(focus_)];
  std::vector<Element *> path;
  focus_path(tree_.get(), target, path);
  if (!path.empty()) {
    path.back()->set_hovered(true);
  }
  hover_chain_ = std::move(path);
  if (target != nullptr) {
    target->reveal();
  }
}

void UiSystem::move_focus(int direction) {
  if (focus_order_.empty()) {
    return;
  }
  focus_engaged_ = true;
  const int count = static_cast<int>(focus_order_.size());
  const int previous = focus_;
  focus_ = (focus_ + direction + count) % count;
  if (focus_ != previous && sounds_.scroll) {
    sounds_.scroll();
  }
  apply_focus();
}

void UiSystem::activate_focus() {
  if (focus_order_.empty()) {
    return;
  }
  focus_engaged_ = true;
  Element *target = focus_order_[static_cast<std::size_t>(focus_)];
  if (auto *input = dynamic_cast<TextInputElement *>(target)) {
    if (input->editing()) {
      end_text_edit(true);
      if (!input->on_submit().empty()) {
        dispatch(input->on_submit());
      }
    } else {
      begin_text_edit(target);
    }
    return;
  }
  if (dynamic_cast<SliderElement *>(target) != nullptr) {
    return;
  }
  const std::string handler = target->click_handler();
  play_sound_for(handler);
  dispatch(handler);
}

bool UiSystem::handle_back() {
  const auto screen = screens_.find(current_view_);
  if (screen != screens_.end() &&
      screen->second->on_escape(services_)) {
    dirty_ = true;
    return true;
  }
  if (sounds_.back) {
    sounds_.back();
  }
  navigate_back();
  return true;
}

TextInputElement *UiSystem::active_text_input() {
  if (active_text_ == nullptr) {
    return nullptr;
  }
  return dynamic_cast<TextInputElement *>(active_text_);
}

void UiSystem::begin_text_edit(Element *element) {
  if (auto *input = dynamic_cast<TextInputElement *>(element)) {
    input->begin_edit();
    active_text_ = element;
    text_result_ = input->text();
    text_edited_ = false;
#if defined(__ANDROID__)
    if (SDL_Window *window = SDL_GetRenderWindow(renderer_.handle())) {
      const Rect &bounds = input->bounds();
      int window_width = 0;
      int window_height = 0;
      SDL_GetWindowSize(window, &window_width, &window_height);
      const float scale_x = logical_width_ > 0
                                ? static_cast<float>(window_width) /
                                      static_cast<float>(logical_width_)
                                : 1.0F;
      const float scale_y = logical_height_ > 0
                                ? static_cast<float>(window_height) /
                                      static_cast<float>(logical_height_)
                                : 1.0F;
      const SDL_Rect rect{
          static_cast<int>(bounds.x * scale_x),
          static_cast<int>(bounds.y * scale_y),
          std::max(1, static_cast<int>(bounds.width * scale_x)),
          std::max(1, static_cast<int>(bounds.height * scale_y)),
      };
      SDL_SetTextInputArea(window, &rect, 0);
      SDL_StartTextInput(window);
    }
#endif
  }
}

void UiSystem::end_text_edit(bool commit) {
  TextInputElement *input = active_text_input();
  if (input == nullptr) {
    return;
  }
  if (commit) {
    text_result_ = input->text();
    text_edited_ = true;
  } else {
    text_edited_ = false;
  }
  input->end_edit(commit);
#if defined(__ANDROID__)
  if (SDL_Window *window = SDL_GetRenderWindow(renderer_.handle())) {
    SDL_StopTextInput(window);
  }
#endif
}

void UiSystem::release_text_edit(bool commit) {
  TextInputElement *input = active_text_input();
  if (input == nullptr) {
    return;
  }
  end_text_edit(commit);
  active_text_ = nullptr;
  if (commit && !input->on_submit().empty()) {
    dispatch(input->on_submit());
  }
}

void UiSystem::adjust_slider(SliderElement *slider, int delta) {
  active_slider_on_change_ = slider->on_change();
  slider->adjust(delta);
  commit_slider(slider);
  active_slider_on_change_.clear();
}

void UiSystem::commit_slider(SliderElement *slider) {
  const std::string handler = active_slider_on_change_.empty()
                                  ? slider->on_change()
                                  : active_slider_on_change_;
  if (handler.empty()) {
    return;
  }
  dispatch(handler + ":" + std::to_string(slider->value()));
}

void UiSystem::set_slider_from_pointer(SliderElement *slider, float x, bool commit) {
  if (active_slider_on_change_.empty()) {
    active_slider_on_change_ = slider->on_change();
    active_slider_start_value_ = slider->value();
    active_slider_last_value_ = slider->value();
  }
  const int before = slider->value();
  slider->click_at(x);
  active_slider_last_value_ = slider->value();
  const bool changed = slider->value() != before;
  if (changed) {
    StringMap attrs = slider->attributes();
    const std::string old_value = std::to_string(before);
    const std::string new_value = std::to_string(slider->value());
    auto label_it = attrs.find("label");
    if (label_it != attrs.end()) {
      std::size_t pos = std::string::npos;
      std::size_t search = 0;
      while (true) {
        const std::size_t found = label_it->second.find(old_value, search);
        if (found == std::string::npos) {
          break;
        }
        const std::size_t end = found + old_value.size();
        const bool start_ok =
            found == 0 ||
            (label_it->second[found - 1] < '0' || label_it->second[found - 1] > '9');
        const bool end_ok =
            end == label_it->second.size() ||
            label_it->second[end] == '%' || label_it->second[end] == ' ' ||
            (label_it->second[end] < '0' || label_it->second[end] > '9');
        if (start_ok && end_ok) {
          pos = found;
          break;
        }
        search = found + 1;
      }
      if (pos != std::string::npos) {
        label_it->second.replace(pos, old_value.size(), new_value);
      }
    }
    attrs["value"] = new_value;
    slider->set_attributes(std::move(attrs));
  }
  if (active_slider_on_change_.empty()) {
    return;
  }
  if (slider->live()) {
    if (changed) {
      dispatch(active_slider_on_change_ + ":" + std::to_string(slider->value()));
    }
  } else if (commit) {
    if (slider->value() != active_slider_start_value_) {
      dispatch(active_slider_on_change_ + ":" + std::to_string(slider->value()));
    }
  }
}

void UiSystem::update_panorama() {
  if (panorama_source_) {
    std::string source = panorama_source_();
    if (!source.empty()) {
      panorama_.set_source(std::move(source));
    }
  }
}

bool UiSystem::hover_path(Element *e, const Vec2 &p,
                          std::vector<Element *> &path) const {
  if (e == nullptr || !e->style().visible || !e->bounds().contains(p))
    return false;
  path.push_back(e);
  for (auto it = e->children().rbegin(); it != e->children().rend(); ++it)
    if (hover_path(it->get(), p, path))
      break;
  return true;
}

std::string UiSystem::dump_ui() const {
  std::ostringstream out;
  out << "view=" << (current_view_.empty() ? "<none>" : current_view_) << "\n";
  out << "dirty=" << (dirty_ ? "true" : "false") << "\n";
  out << "focus=" << focus_ << "\n";
  out << "focus_engaged=" << (focus_engaged_ ? "true" : "false") << "\n";
  if (!focus_scope_id_.empty()) {
    out << "focus_scope=" << focus_scope_id_ << "\n";
  }
  out << "tree:\n";
  dump_element(tree_.get(), out, 1);
  if (overlay_tree_ != nullptr) {
    out << "overlay:\n";
    dump_element(overlay_tree_.get(), out, 1);
  }
  return out.str();
}

void UiSystem::request_screenshot(
    std::shared_ptr<std::promise<std::string>> promise) {
  std::lock_guard<std::mutex> lock(screenshot_mutex_);
  screenshot_promise_ = std::move(promise);
}

bool UiSystem::emulate_input(const std::vector<std::string> &args, std::string &error) { //neo: note: `error` is hardcoded specifically for EDB
  if (args.empty()) {
    error = "usage: KEYPRESS <KEY|TEXT|MOUSE|MOUSEMOVE|SCROLL|PAD> ...";
    return false;
  }
  std::string kind = args[0];
  std::transform(kind.begin(), kind.end(), kind.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  if (kind == "KEY") {
    if (args.size() != 2) {
      error = "usage: KEYPRESS KEY <name>";
      return false;
    }
    const SDL_Keycode key = SDL_GetKeyFromName(args[1].c_str());
    const SDL_Scancode scancode = SDL_GetScancodeFromName(args[1].c_str());
    if (key == SDLK_UNKNOWN && scancode == SDL_SCANCODE_UNKNOWN) {
      error = "unknown key: " + args[1];
      return false;
    }
    SDL_Event down{};
    down.type = SDL_EVENT_KEY_DOWN;
    down.key.key = key;
    down.key.scancode = scancode;
    down.key.down = true;
    down.key.repeat = false;
    handle_event(down);
    SDL_Event up{};
    up.type = SDL_EVENT_KEY_UP;
    up.key.key = key;
    up.key.scancode = scancode;
    up.key.down = false;
    up.key.repeat = false;
    handle_event(up);
    return true;
  }
  if (kind == "TEXT") {
    if (args.size() != 2) {
      error = "usage: KEYPRESS TEXT <text>";
      return false;
    }
    SDL_Event event{};
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = args[1].c_str();
    handle_event(event);
    return true;
  }
  if (kind == "MOUSE") {
    if (args.size() != 3) {
      error = "usage: KEYPRESS MOUSE <x> <y>";
      return false;
    }
    const float x = std::strtof(args[1].c_str(), nullptr);
    const float y = std::strtof(args[2].c_str(), nullptr);
    update_hover({x, y});
    handle_press({x, y});
    return true;
  }
  if (kind == "MOUSEMOVE") {
    if (args.size() != 3) {
      error = "usage: KEYPRESS MOUSEMOVE <x> <y>";
      return false;
    }
    const float x = std::strtof(args[1].c_str(), nullptr);
    const float y = std::strtof(args[2].c_str(), nullptr);
    update_hover({x, y});
    return true;
  }
  if (kind == "SCROLL") {
    if (args.size() != 2 && args.size() != 4) {
      error = "usage: KEYPRESS SCROLL <dy> [x y]";
      return false;
    }
    const float dy = std::strtof(args[1].c_str(), nullptr);
    float x = static_cast<float>(logical_width_) * 0.5F;
    float y = static_cast<float>(logical_height_) * 0.5F;
    if (args.size() == 4) {
      x = std::strtof(args[2].c_str(), nullptr);
      y = std::strtof(args[3].c_str(), nullptr);
    }
    Element *target = overlay_tree_ ? overlay_tree_->scroll_hit_test({x, y})
                                    : nullptr;
    if (target == nullptr && tree_) {
      target = tree_->scroll_hit_test({x, y});
    }
    if (target != nullptr) {
      target->on_wheel(dy);
    }
    return true;
  }
  if (kind == "PAD") {
    if (args.size() != 2) {
      error = "usage: KEYPRESS PAD <button>";
      return false;
    }
    const SDL_GamepadButton button =
        SDL_GetGamepadButtonFromString(args[1].c_str());
    if (button == SDL_GAMEPAD_BUTTON_INVALID) {
      error = "unknown gamepad button: " + args[1];
      return false;
    }
    SDL_Event down{};
    down.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    down.gbutton.button = static_cast<Uint8>(button);
    down.gbutton.down = true;
    handle_event(down);
    SDL_Event up{};
    up.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    up.gbutton.button = static_cast<Uint8>(button);
    up.gbutton.down = false;
    handle_event(up);
    return true;
  }

  const SDL_Keycode key = SDL_GetKeyFromName(args[0].c_str());
  const SDL_Scancode scancode = SDL_GetScancodeFromName(args[0].c_str());
  if (key != SDLK_UNKNOWN || scancode != SDL_SCANCODE_UNKNOWN) {
    std::vector<std::string> key_args = {"KEY", args[0]};
    return emulate_input(key_args, error);
  }
  error = "unknown input: " + args[0];
  return false;
}

void UiSystem::set_logical_size(int width, int height) {
  if (width <= 0 || height <= 0) {
    return;
  }
  if (width == logical_width_ && height == logical_height_) {
    return;
  }
  logical_width_ = width;
  logical_height_ = height;
  set_style_scale(static_cast<float>(height) / 720.0F);
  document_.styles().clear_cache();
  renderer_.fonts().clear();
  dirty_ = true;
}

void UiSystem::render() {
  update_notifications();
  TextInputElement *typing = active_text_input();
  const bool editing_text = typing != nullptr && typing->editing();
  const bool dragging_slider =
      active_slider_ != nullptr && (slider_mouse_drag_ || slider_finger_ != 0);
  if (dirty_ && !editing_text && !dragging_slider) {
    rebuild();
  } else if (overlay_dirty_) {
    rebuild_overlay();
  }
  if (tree_ != nullptr) {
    tree_->tick(SDL_GetTicks());
    tree_->arrange(tree_->bounds());
  }
  renderer_.begin_frame();
  SDL_Renderer *r = renderer_.handle();
  SDL_SetRenderLogicalPresentation(r, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
  int w = 0, h = 0;
  SDL_GetRenderOutputSize(r, &w, &h);
  panorama_.render(renderer_, Rect{0.0F, 0.0F, float(w), float(h)});
  SDL_SetRenderLogicalPresentation(r, logical_width_, logical_height_,
                                   SDL_LOGICAL_PRESENTATION_LETTERBOX);
  if (tree_ != nullptr)
    tree_->render(renderer_);
  if (overlay_tree_ != nullptr)
    overlay_tree_->render(renderer_);
  std::shared_ptr<std::promise<std::string>> screenshot_promise;
  {
    std::lock_guard<std::mutex> lock(screenshot_mutex_);
    screenshot_promise = std::move(screenshot_promise_);
  }
  if (screenshot_promise) {
    std::string result;
    SDL_Surface *surface = SDL_RenderReadPixels(r, nullptr);
    if (surface == nullptr) {
      result = std::string("ERR capture failed: ") + SDL_GetError();
    } else {
      SDL_Surface *converted =
          SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
      SDL_DestroySurface(surface);
      if (converted == nullptr) {
        result = std::string("ERR convert failed: ") + SDL_GetError();
      } else {
        std::vector<std::uint8_t> png;
        const auto write_func = [](void *context, void *data, int size) {
          auto *out = static_cast<std::vector<std::uint8_t> *>(context);
          auto *bytes = static_cast<std::uint8_t *>(data);
          out->insert(out->end(), bytes, bytes + size);
        };
        const int ok = stbi_write_png_to_func(
            write_func, &png, converted->w, converted->h, 4, converted->pixels,
            converted->pitch);
        if (ok == 0 || png.empty()) {
          result = "ERR png encode failed";
        } else {
          result = base64_encode(png.data(), png.size());
        }
        SDL_DestroySurface(converted);
      }
    }
    screenshot_promise->set_value(std::move(result));
  }
  renderer_.end_frame();
}

Element *UiSystem::find_clickable(Element *element, const Vec2 &point) const {
  if (element == nullptr || !element->style().visible) {
    return nullptr;
  }
  auto &children = element->children();
  for (auto iterator = children.rbegin(); iterator != children.rend();
       ++iterator) {
    if (Element *found = find_clickable(iterator->get(), point)) {
      return found;
    }
  }
  if (element->interactive() && element->bounds().contains(point) &&
      !element->hidden_by_scroll()) {
    return element;
  }
  return nullptr;
}

Element *UiSystem::find_hoverable(Element *element, const Vec2 &point) const {
  if (element == nullptr || !element->style().visible) {
    return nullptr;
  }
  auto &children = element->children();
  for (auto iterator = children.rbegin(); iterator != children.rend();
       ++iterator) {
    if (Element *found = find_hoverable(iterator->get(), point)) {
      return found;
    }
  }
  if (element->bounds().contains(point)) {
    return element;
  }
  return nullptr;
}

void UiSystem::handle_press(const Vec2 &point) {
  if (mouse_observer_) {
    mouse_observer_(point.x, point.y);
  }
  if (press_observer_) {
    press_observer_(point.x, point.y);
  }
  TextInputElement *typing = active_text_input();
  if (typing != nullptr && typing->editing()) {
    release_text_edit(true);
  }
  if (const std::string *tooltip_action =
          renderer_.tooltip_action_at(point);
      tooltip_action != nullptr && !tooltip_action->empty()) {
    if (*tooltip_action == "@back") {
      if (sounds_.back) {
        sounds_.back();
      }
      handle_back();
    } else {
      play_sound_for(*tooltip_action);
      dispatch(*tooltip_action);
    }
    return;
  }
  if (Element *target = find_clickable(overlay_tree_.get(), point)) {
    const std::string handler = target->click_handler();
    dispatch(handler);
    return;
  }
  if (overlay_tree_ != nullptr &&
      find_blocking_element(overlay_tree_.get(), point) != nullptr) {
    return;
  }
  if (Element *target = find_clickable(tree_.get(), point)) {
    if (auto *input = dynamic_cast<TextInputElement *>(target)) {
      if (!input->editing()) {
        begin_text_edit(target);
      }
      return;
    }
    if (auto *slider = dynamic_cast<SliderElement *>(target)) {
      active_slider_ = slider;
      slider_mouse_drag_ = true;
      active_slider_on_change_.clear();
      active_slider_start_value_ = slider->value();
      set_slider_from_pointer(slider, point.x);
      return;
    }
    const std::string handler = target->click_handler();
    play_sound_for(handler);
    dispatch(handler);
  }
}
void UiSystem::update_hover(const Vec2 &point) {
  focus_engaged_ = false;
  std::vector<Element *> path;
  if (Element *blocking = find_blocking_element(overlay_tree_.get(), point)) {
    if (hover_path(blocking, point, path)) {
      path.insert(path.begin(), overlay_tree_.get());
    }
  }
  if (path.empty()) {
    hover_path(tree_.get(), point, path);
  }
  if (path != hover_chain_) {
    for (Element *e : hover_chain_) {
      e->set_hovered(false);
    }
    Element *hover_target = nullptr;
    for (auto iterator = path.rbegin(); iterator != path.rend();
         ++iterator) {
      if ((*iterator)->interactive()) {
        hover_target = *iterator;
        break;
      }
    }
    if (hover_target != nullptr) {
      hover_target->set_hovered(true);
    }
    hover_chain_ = std::move(path);
  }
}
void UiSystem::handle_event(const SDL_Event &event) {
  switch (event.type) {
  case SDL_EVENT_FINGER_DOWN: {
    if (touch_active_) {
      break;
    }
    SDL_Event converted = event;
    SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
    const Vec2 point{converted.tfinger.x, converted.tfinger.y};
    touch_active_ = true;
    scroll_finger_ = event.tfinger.fingerID;
    scroll_last_y_ = converted.tfinger.y;
    scroll_start_x_ = converted.tfinger.x;
    scroll_start_y_ = converted.tfinger.y;
    scroll_dragged_ = false;
    scroll_target_ = nullptr;
    if (mouse_observer_) {
      mouse_observer_(point.x, point.y);
    }
    update_hover(point);
    Element *press_target = nullptr;
    if (Element *target = find_clickable(overlay_tree_.get(), point)) {
      press_target = target;
    } else if (overlay_tree_ == nullptr ||
               find_blocking_element(overlay_tree_.get(), point) == nullptr) {
      press_target = find_clickable(tree_.get(), point);
    }
    if (auto *slider = dynamic_cast<SliderElement *>(press_target)) {
      active_slider_ = slider;
      slider_finger_ = event.tfinger.fingerID;
      active_slider_on_change_.clear();
      active_slider_start_value_ = slider->value();
      set_slider_from_pointer(slider, point.x);
      break;
    }
    if (overlay_tree_ != nullptr) {
      scroll_target_ = overlay_tree_->scroll_hit_test(point);
    }
    if (scroll_target_ == nullptr && tree_) {
      scroll_target_ = tree_->scroll_hit_test(point);
    }
    break;
  }
  case SDL_EVENT_FINGER_MOTION:
    if (active_slider_ != nullptr && touch_active_ &&
        event.tfinger.fingerID == slider_finger_) {
      SDL_Event converted = event;
      SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
      const Vec2 point{converted.tfinger.x, converted.tfinger.y};
      if (mouse_observer_) {
        mouse_observer_(point.x, point.y);
      }
      update_hover(point);
      set_slider_from_pointer(active_slider_, point.x);
      break;
    }
    if (touch_active_ && event.tfinger.fingerID == scroll_finger_) {
      SDL_Event converted = event;
      SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
      const Vec2 point{converted.tfinger.x, converted.tfinger.y};
      if (mouse_observer_) {
        mouse_observer_(point.x, point.y);
      }
      update_hover(point);
      const float dx = point.x - scroll_start_x_;
      const float dy = point.y - scroll_start_y_;
      if (!scroll_dragged_ && (dx * dx + dy * dy) > 64.0F) {
        scroll_dragged_ = true;
      }
      if (scroll_dragged_ && scroll_target_ != nullptr) {
        const float drag = scroll_last_y_ - point.y;
        if (std::fabs(drag) >= 24.0F) {
          scroll_target_->on_wheel(drag / 24.0F);
          scroll_last_y_ = point.y;
        }
      }
    }
    break;
  case SDL_EVENT_FINGER_UP:
  case SDL_EVENT_FINGER_CANCELED:
    if ((active_slider_ != nullptr || !active_slider_on_change_.empty()) &&
        touch_active_ && event.tfinger.fingerID == slider_finger_) {
      if (active_slider_ != nullptr) {
        SDL_Event converted = event;
        SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
        set_slider_from_pointer(active_slider_, converted.tfinger.x, true);
      }
      active_slider_ = nullptr;
      slider_finger_ = 0;
      active_slider_on_change_.clear();
      active_slider_start_value_ = 0;
      active_slider_last_value_ = 0;
      scroll_target_ = nullptr;
      scroll_finger_ = 0;
      scroll_dragged_ = false;
      touch_active_ = false;
      break;
    }
    if (touch_active_ && event.tfinger.fingerID == scroll_finger_) {
      if (!scroll_dragged_) {
        SDL_Event converted = event;
        SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
        const Vec2 point{converted.tfinger.x, converted.tfinger.y};
        handle_press(point);
      }
      scroll_target_ = nullptr;
      scroll_finger_ = 0;
      scroll_dragged_ = false;
      touch_active_ = false;
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    if (touch_active_ || event.button.which == SDL_TOUCH_MOUSEID) {
      break;
    }
    if (event.button.button == SDL_BUTTON_LEFT) {
      SDL_Event converted = event;
      SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
      if (slider_mouse_drag_) {
        if (active_slider_ != nullptr) {
          set_slider_from_pointer(active_slider_, converted.button.x, true);
        }
        active_slider_ = nullptr;
        slider_mouse_drag_ = false;
        active_slider_on_change_.clear();
        active_slider_start_value_ = 0;
        active_slider_last_value_ = 0;
        break;
      }
      handle_press({converted.button.x, converted.button.y});
    }
    break;
  case SDL_EVENT_MOUSE_MOTION:
    if (event.motion.which == SDL_TOUCH_MOUSEID) {
      break;
    }
    {
      SDL_Event converted = event;
      SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
      const Vec2 point{converted.motion.x, converted.motion.y};
      if (mouse_observer_) {
        mouse_observer_(point.x, point.y);
      }
      update_hover(point);
      if (slider_mouse_drag_ && active_slider_ != nullptr) {
        set_slider_from_pointer(active_slider_, point.x);
      }
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (event.button.button == SDL_BUTTON_LEFT && slider_mouse_drag_) {
      if (active_slider_ != nullptr) {
        SDL_Event converted = event;
        SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
        set_slider_from_pointer(active_slider_, converted.button.x, true);
      }
      active_slider_ = nullptr;
      slider_mouse_drag_ = false;
      active_slider_on_change_.clear();
      active_slider_start_value_ = 0;
      active_slider_last_value_ = 0;
      break;
    }
    if (touch_active_ || event.button.which == SDL_TOUCH_MOUSEID) {
      break;
    }
    break;
  case SDL_EVENT_MOUSE_WHEEL: {
    SDL_Event converted = event;
    SDL_ConvertEventToRenderCoordinates(renderer_.handle(), &converted);
    const Vec2 point{converted.wheel.mouse_x, converted.wheel.mouse_y};
    const float delta = -event.wheel.y;
    Element *target = overlay_tree_ ? overlay_tree_->scroll_hit_test(point)
                                    : nullptr;
    if (target == nullptr && tree_) {
      target = tree_->scroll_hit_test(point);
    }
    if (target) {
      target->on_wheel(delta);
    }
  } break;
  case SDL_EVENT_TEXT_INPUT:
    if (TextInputElement *typing = active_text_input();
        typing != nullptr && typing->editing()) {
      typing->insert(event.text.text);
      text_edited_ = true;
    }
    break;
  case SDL_EVENT_KEY_DOWN:
    gamepad_ = false;
    renderer_.set_input_device(false);
    {
      TextInputElement *typing = active_text_input();
      const bool editing = typing != nullptr && typing->editing();
      Element *focused = nullptr;
      if (focus_engaged_ && focus_ >= 0 &&
          focus_ < static_cast<int>(focus_order_.size())) {
        focused = focus_order_[static_cast<std::size_t>(focus_)];
      }
      const bool ctrl = (event.key.mod & SDL_KMOD_CTRL) != 0;
      const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
      switch (event.key.key) {
      case SDLK_A:
        if (editing && ctrl) {
          typing->select_all();
          text_edited_ = true;
          break;
        }
        break;
      case SDLK_C:
        if (editing && ctrl) {
          const std::string selected = typing->selected_text();
          if (!selected.empty()) {
            SDL_SetClipboardText(selected.c_str());
          }
          break;
        }
        break;
      case SDLK_X:
        if (editing && ctrl) {
          const std::string selected = typing->cut_selection();
          if (!selected.empty()) {
            SDL_SetClipboardText(selected.c_str());
            text_edited_ = true;
          }
          break;
        }
        break;
      case SDLK_V:
        if (editing && ctrl) {
          if (char *clip = SDL_GetClipboardText()) {
            typing->paste(clip);
            SDL_free(clip);
            text_edited_ = true;
          }
          break;
        }
        break;
      case SDLK_BACKSPACE:
        if (typing != nullptr) {
          typing->backspace();
          text_edited_ = true;
        }
        break;
      case SDLK_RETURN:
        if (editing && typing->multiline()) {
          typing->insert("\n");
          text_edited_ = true;
          break;
        }
        if (editing) {
          end_text_edit(true);
          if (!typing->on_submit().empty()) {
            dispatch(typing->on_submit());
          }
          break;
        }
        activate_focus();
        break;
      case SDLK_SPACE:
        if (editing) {
          break;
        }
        activate_focus();
        break;
      case SDLK_ESCAPE:
        if (editing) {
          end_text_edit(false);
          break;
        }
        handle_back();
        break;
      case SDLK_HOME:
        if (editing) {
          typing->move_cursor_home(shift);
          break;
        }
        break;
      case SDLK_END:
        if (editing) {
          typing->move_cursor_end(shift);
          break;
        }
        break;
      case SDLK_LEFT:
        if (editing) {
          typing->move_cursor_left(shift);
          break;
        }
        if (auto *slider = dynamic_cast<SliderElement *>(focused)) {
          adjust_slider(slider, -5);
          break;
        }
        move_focus(-1);
        break;
      case SDLK_RIGHT:
        if (editing) {
          typing->move_cursor_right(shift);
          break;
        }
        if (auto *slider = dynamic_cast<SliderElement *>(focused)) {
          adjust_slider(slider, 5);
          break;
        }
        move_focus(1);
        break;
      case SDLK_UP:
        if (editing) {
          typing->move_cursor_up(shift);
          break;
        }
        move_focus(-1);
        break;
      case SDLK_DOWN:
        if (editing) {
          typing->move_cursor_down(shift);
          break;
        }
        move_focus(1);
        break;
      default:
        break;
      }
    }
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    gamepad_ = true;
    renderer_.set_input_device(true);
    set_controller_type(
        controller_type(SDL_GetGamepadTypeForID(event.gbutton.which)));
    {
      TextInputElement *typing = active_text_input();
      const bool editing = typing != nullptr && typing->editing();
      Element *focused = nullptr;
      if (focus_engaged_ && focus_ >= 0 &&
          focus_ < static_cast<int>(focus_order_.size())) {
        focused = focus_order_[static_cast<std::size_t>(focus_)];
      }
      switch (event.gbutton.button) {
      case SDL_GAMEPAD_BUTTON_DPAD_UP:
        if (!editing) {
          move_focus(-1);
        }
        break;
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        if (!editing) {
          move_focus(1);
        }
        break;
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        if (editing) {
          break;
        }
        if (auto *slider = dynamic_cast<SliderElement *>(focused)) {
          adjust_slider(slider, -5);
          break;
        }
        move_focus(-1);
        break;
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        if (editing) {
          break;
        }
        if (auto *slider = dynamic_cast<SliderElement *>(focused)) {
          adjust_slider(slider, 5);
          break;
        }
        move_focus(1);
        break;
      case SDL_GAMEPAD_BUTTON_SOUTH:
        if (editing) {
          end_text_edit(true);
          if (!typing->on_submit().empty()) {
            dispatch(typing->on_submit());
          }
          break;
        }
        activate_focus();
        break;
      case SDL_GAMEPAD_BUTTON_EAST:
        if (editing) {
          end_text_edit(false);
          break;
        }
        handle_back();
        break;
      default:
        break;
      }
    }
    break;
  case SDL_EVENT_GAMEPAD_ADDED:
  case SDL_EVENT_GAMEPAD_REMOVED:
    detect_controller_type();
    break;
  default:
    break;
  }
}
} // namespace lazuli

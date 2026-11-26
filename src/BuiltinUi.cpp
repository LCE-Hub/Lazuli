#include "lazuli/Xml.hpp"
#include <string_view>
namespace lazuli {
namespace {
constexpr std::string_view kBuiltinUi = R"ui(<ui xmlns="emerald" version="1">
  <style>
    .lazuli-modal-backdrop {
      position: absolute;
      left: 0px;
      top: 0px;
      width: 1280px;
      height: 720px;
      background: rgba(0, 0, 0, 0.8);
      align: center;
      justify: center;
    }
    .lazuli-modal-frame {
      border-image: url(/images/options_background.png) 4 fill / 12px;
      border-width: 12px;
    }
    .lazuli-modal-title {
      color: #424242;
      font-size: 22px;
      text-shadow: #000000 0px 0px;
    }
    .lazuli-modal-subtitle {
      color: #424242;
      font-size: 16px;
      text-shadow: #000000 0px 0px;
    }
    .lazuli-modal-content {
      align: center;
      gap: 4px;
    }
    .lazuli-modal-actions {
      align: center;
      gap: 4px;
    }
    .lazuli-modal-button {
      height: 40px;
      font-size: 18px;
      color: #ffffff;
      border-image: url(/images/Button_Background.png) 13 13 13 13 fill / 13px;
      border-width: 12px;
    }
    .lazuli-modal-button:hover {
      border-image: url(/images/button_highlighted.png) 13 13 13 13 fill / 13px;
      color: #ffff55;
    }
    .lazuli-modal-button-danger {
      color: #ff5555;
    }
    .lazuli-modal-button-danger:hover {
      color: #ff8080;
    }
  </style>
  <template name="modal">
    <column class="lazuli-modal-backdrop" if="{{open}}" onclick="{{cancel}}">
      <column id="{{id}}" class="lazuli-modal-frame" width="{{width}}" padding="{{padding}}" gap="{{gap}}" align="center" onclick="lazuli.modal.block">
        <label class="lazuli-modal-title" text="{{title}}" if="{{title}}" />
        <label class="lazuli-modal-subtitle" text="{{message}}" if="{{message}}" />
        <label class="lazuli-modal-subtitle" text="{{detail}}" if="{{detail}}" />
        <label class="lazuli-modal-subtitle" text="{{detail2}}" if="{{detail2}}" />
        <column id="{{id}}-content" class="lazuli-modal-content" width="100%" />
        <column class="lazuli-modal-actions" if="{{confirm-first}}">
          <button id="{{confirm-id}}" class="lazuli-modal-button {{confirm-class}}" width="{{button-width}}" onclick="{{confirm}}" if="{{confirm-if}}">
            <label text="{{confirm-label}}" />
          </button>
          <button id="{{cancel-id}}" class="lazuli-modal-button" width="{{button-width}}" onclick="{{cancel}}" if="{{cancel-if}}">
            <label text="{{cancel-label}}" />
          </button>
        </column>
        <column class="lazuli-modal-actions" if="{{cancel-first}}">
          <button id="{{cancel-id}}" class="lazuli-modal-button" width="{{button-width}}" onclick="{{cancel}}" if="{{cancel-if}}">
            <label text="{{cancel-label}}" />
          </button>
          <button id="{{confirm-id}}" class="lazuli-modal-button {{confirm-class}}" width="{{button-width}}" onclick="{{confirm}}" if="{{confirm-if}}">
            <label text="{{confirm-label}}" />
          </button>
        </column>
      </column>
    </column>
  </template>
</ui>)ui";
}

void load_builtin_ui(UiDocument &document) {
  document.load_from_string(kBuiltinUi, {});
}
}

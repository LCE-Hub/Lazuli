#include "lazuli/Element.hpp"
#include "lazuli/Log.hpp"
#include "lazuli/RenderContext.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <utility>
namespace lazuli {
namespace {
std::size_t visible_children(const std::vector<ElementPtr> &children) {
  std::size_t count = 0;
  for (const ElementPtr &child : children) {
    if (child->style().visible && !child->style().absolute) {
      ++count;
    }
  }
  return count;
}

void arrange_absolute(const ElementPtr &child, const Rect &container) {
  const ComputedStyle &style = child->style();
  float width = style.width.value_or(child->measured().width);
  if (style.widthPercent.has_value()) {
    width = container.width * *style.widthPercent / 100.0F;
  }
  float height = style.height.value_or(child->measured().height);
  if (style.heightPercent.has_value()) {
    height = container.height * *style.heightPercent / 100.0F;
  }
  float x = container.x + style.left;
  if (style.right.has_value()) {
    x = container.x + container.width - *style.right - width;
  }
  float y = container.y + style.top;
  if (style.bottom.has_value()) {
    y = container.y + container.height - *style.bottom - height;
  }
  child->arrange(Rect{x, y, width, height});
}

bool fully_inside(const Rect &bounds, const Rect &view) {
  return bounds.y >= view.y - 0.5F &&
         bounds.y + bounds.height <= view.y + view.height + 0.5F;
}

bool outside_view(const Rect &bounds, const Rect &view) {
  return bounds.y + bounds.height <= view.y + 0.5F ||
         bounds.y >= view.y + view.height - 0.5F;
}

void render_visible_children(const Element *parent, RenderContext &context,
                             const TextStyle &parent_text, const Rect &view,
                             bool render_absolute = true) {
  const TextStyle child_text =
      resolve_text_style(parent->visual_style(), parent_text);
  for (const ElementPtr &child : parent->children()) {
    if (!child->style().visible) {
      continue;
    }
    const Rect &bounds = child->bounds();
    if (child->style().absolute) {
      if (render_absolute && fully_inside(bounds, view)) {
        child->render(context, child_text);
      }
      continue;
    }
    if (outside_view(bounds, view)) {
      continue;
    }
    if (fully_inside(bounds, view)) {
      child->render(context, child_text);
      continue;
    }
    render_visible_children(child.get(), context, child_text, view, false);
  }
}

void fill_gradient(RenderContext &context, const Rect &rect,
                   const Gradient &gradient) {
  if (gradient.stops.empty() || rect.width <= 0.0F || rect.height <= 0.0F) {
    return;
  }
  const bool vertical = gradient.direction == Gradient::Direction::ToBottom ||
                        gradient.direction == Gradient::Direction::ToTop;
  const bool reversed = gradient.direction == Gradient::Direction::ToTop ||
                        gradient.direction == Gradient::Direction::ToLeft;
  const float length = vertical ? rect.height : rect.width;
  const std::size_t bands = std::clamp(
      static_cast<std::size_t>(length / 4.0F), std::size_t{1}, std::size_t{96});
  const auto sample = [&](float t) {
    const Gradient::Stop *first = &gradient.stops.front();
    const Gradient::Stop *second = &gradient.stops.back();
    for (std::size_t i = 0; i + 1 < gradient.stops.size(); ++i) {
      if (t >= gradient.stops[i].offset &&
          t <= gradient.stops[i + 1].offset) {
        first = &gradient.stops[i];
        second = &gradient.stops[i + 1];
        break;
      }
      if (t < gradient.stops.front().offset) {
        first = &gradient.stops.front();
        second = &gradient.stops.front();
        break;
      }
      if (t > gradient.stops.back().offset) {
        first = &gradient.stops.back();
        second = &gradient.stops.back();
        break;
      }
    }
    const float span = second->offset - first->offset;
    const float local =
        span > 0.0F ? std::clamp((t - first->offset) / span, 0.0F, 1.0F) : 0.0F;
    Color color;
    color.r = static_cast<uint8_t>(first->color.r +
                                   (second->color.r - first->color.r) * local);
    color.g = static_cast<uint8_t>(first->color.g +
                                   (second->color.g - first->color.g) * local);
    color.b = static_cast<uint8_t>(first->color.b +
                                   (second->color.b - first->color.b) * local);
    color.a = static_cast<uint8_t>(first->color.a +
                                   (second->color.a - first->color.a) * local);
    return color;
  };
  for (std::size_t i = 0; i < bands; ++i) {
    const float start = static_cast<float>(i) / static_cast<float>(bands);
    const float end = static_cast<float>(i + 1) / static_cast<float>(bands);
    const float mid = (start + end) * 0.5F;
    const float t = reversed ? 1.0F - mid : mid;
    const float offset =
        vertical ? (reversed ? rect.y + rect.height * (1.0F - end)
                             : rect.y + rect.height * start)
                 : (reversed ? rect.x + rect.width * (1.0F - end)
                             : rect.x + rect.width * start);
    const float size = vertical ? rect.height * (end - start)
                                : rect.width * (end - start);
    const Rect band{vertical ? rect.x : offset, vertical ? offset : rect.y,
                    vertical ? rect.width : size,
                    vertical ? size : rect.height};
    context.fill_rect(band, sample(t));
  }
}

void draw_border(RenderContext &context, const Rect &rect, float width,
                 Color color) {
  if (width <= 0.0F) {
    return;
  }
  const Rect top{rect.x, rect.y, rect.width, width};
  const Rect bottom{rect.x, rect.y + rect.height - width, rect.width, width};
  const Rect left{rect.x, rect.y, width, rect.height};
  const Rect right{rect.x + rect.width - width, rect.y, width, rect.height};
  context.fill_rect(top, color);
  context.fill_rect(bottom, color);
  context.fill_rect(left, color);
  context.fill_rect(right, color);
}

void render_box(RenderContext &context, const Element &element) {
  const ComputedStyle &style = element.visual_style();
  const float alpha = style.opacity;
  if (style.borderImage.has_value()) {
    context.draw_nine_slice(style.borderImage->source, element.bounds(),
                            *style.borderImage, alpha);
    return;
  }
  if (style.background.has_value()) {
    Color bg = *style.background;
    bg.a = static_cast<uint8_t>(bg.a * alpha);
    context.fill_rect(element.bounds(), bg);
  }
  if (style.backgroundImage.has_value()) {
    context.draw_image(*style.backgroundImage, element.bounds(), alpha);
  }
  if (style.backgroundGradient.has_value()) {
    fill_gradient(context, element.bounds(), *style.backgroundGradient);
  }
  if (style.borderColor.has_value()) {
    Color border = *style.borderColor;
    border.a = static_cast<uint8_t>(border.a * alpha);
    draw_border(context, element.bounds(), style.borderWidth, border);
  }
}

ImageFit parse_fit(std::string_view value) {
  if (value == "contain" || value == "aspect" || value == "fit") {
    return ImageFit::Contain;
  }
  if (value == "cover") {
    return ImageFit::Cover;
  }
  return ImageFit::Stretch;
}

Rect fit_rect(Size content, const Rect &bounds, ImageFit fit) {
  if (fit == ImageFit::Stretch || content.width <= 0.0F ||
      content.height <= 0.0F) {
    return bounds;
  }
  const float scaleX = bounds.width / content.width;
  const float scaleY = bounds.height / content.height;
  const float scale = fit == ImageFit::Cover ? std::max(scaleX, scaleY)
                                             : std::min(scaleX, scaleY);
  const float width = content.width * scale;
  const float height = content.height * scale;
  return Rect{
      bounds.x + (bounds.width - width) * 0.5F,
      bounds.y + (bounds.height - height) * 0.5F,
      width,
      height,
  };
}

class ColumnElement : public Element {
public:
  std::string_view tag() const override { return "column"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    const TextStyle childText = resolve_text_style(style_, text);
    float contentWidth = 0.0F;
    float contentHeight = 0.0F;
    for (ElementPtr &child : children_) {
      child->measure(context, childText);
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      contentWidth = std::max(contentWidth, child->measured().width);
      contentHeight += child->measured().height;
      if (child->style().marginTop.has_value()) {
        contentHeight += *child->style().marginTop;
      }
      if (child->style().marginBottom.has_value()) {
        contentHeight += *child->style().marginBottom;
      }
    }
    const std::size_t count = visible_children(children_);
    if (count > 1) {
      contentHeight += style_.gap * static_cast<float>(count - 1);
    }
    measured_.width = clamped_width(contentWidth + hspace());
    measured_.height = clamped_height(contentHeight + vspace());
  }
  void arrange(const Rect &rect) override {
    bounds_ = rect;
    const float borderColor = style_.borderWidth;
    const float innerX = rect.x + pad_left() + borderColor;
    float cursorY = rect.y + pad_top() + borderColor;
    const float innerWidth = std::max(0.0F, rect.width - hspace());
    const float innerHeight = std::max(0.0F, rect.height - vspace());
    float extra_gap = 0.0F;
    if (style_.justify.has_value() && *style_.justify != Align::Start) {
      float stacked = 0.0F;
      std::size_t stacked_count = 0;
      for (ElementPtr &child : children_) {
        if (!child->style().visible || child->style().absolute) {
          continue;
        }
        stacked += child->resolve_h(innerHeight);
        if (child->style().marginTop.has_value()) {
          stacked += *child->style().marginTop;
        }
        if (child->style().marginBottom.has_value()) {
          stacked += *child->style().marginBottom;
        }
        ++stacked_count;
      }
      if (stacked_count > 1) {
        stacked += style_.gap * static_cast<float>(stacked_count - 1);
      }
      const float leftover = std::max(0.0F, innerHeight - stacked);
      if (*style_.justify == Align::SpaceBetween) {
        if (stacked_count > 1) {
          extra_gap = leftover / static_cast<float>(stacked_count - 1);
        }
      } else {
        cursorY +=
            *style_.justify == Align::Center ? leftover * 0.5F : leftover;
      }
    }
    const std::size_t count = visible_children(children_);
    std::size_t index = 0;
    for (ElementPtr &child : children_) {
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      const float childWidth =
          child->style().widthPercent ? child->resolve_w(innerWidth)
          : child->style().width      ? *child->style().width
          : child->style().align == Align::Stretch ? innerWidth
                                                    : child->measured().width;
      const float childHeight = child->resolve_h(innerHeight);
      float childX = innerX;
      if (child->style().align == Align::Center) {
        childX = innerX + (innerWidth - childWidth) * 0.5F;
      } else if (child->style().align == Align::End) {
        childX = innerX + innerWidth - childWidth;
      }
      if (child->style().marginLeft.has_value()) {
        childX += *child->style().marginLeft;
      }
      if (child->style().marginTop.has_value()) {
        cursorY += *child->style().marginTop;
      }
      child->arrange(Rect{childX, cursorY, childWidth, childHeight});
      cursorY += childHeight;
      if (child->style().marginBottom.has_value()) {
        cursorY += *child->style().marginBottom;
      }
      if (index + 1 < count) {
        cursorY += style_.gap + extra_gap;
      }
      ++index;
    }
    for (ElementPtr &child : children_) {
      if (child->style().visible && child->style().absolute) {
        arrange_absolute(child, rect);
      }
    }
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible) {
      return;
    }
    render_box(context, *this);
    const TextStyle childText = resolve_text_style(visual_style(), text);
    for (const ElementPtr &child : children_) {
      if (child->style().visible) {
        child->render(context, childText);
      }
    }
  }
};

class RowElement : public Element {
public:
  std::string_view tag() const override { return "row"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    const TextStyle childText = resolve_text_style(style_, text);
    float contentWidth = 0.0F;
    float contentHeight = 0.0F;
    for (ElementPtr &child : children_) {
      child->measure(context, childText);
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      if (child->style().flex <= 0.0F) {
        contentWidth += child->measured().width;
        if (child->style().marginLeft.has_value()) {
          contentWidth += *child->style().marginLeft;
        }
        if (child->style().marginRight.has_value()) {
          contentWidth += *child->style().marginRight;
        }
      }
      contentHeight = std::max(contentHeight, child->measured().height);
    }
    const std::size_t count = visible_children(children_);
    if (count > 1) {
      contentWidth += style_.gap * static_cast<float>(count - 1);
    }
    measured_.width = clamped_width(contentWidth + hspace());
    measured_.height = clamped_height(contentHeight + vspace());
  }
  void arrange(const Rect &rect) override {
    bounds_ = rect;
    const float borderColor = style_.borderWidth;
    const float innerY = rect.y + pad_top() + borderColor;
    float cursorX = rect.x + pad_left() + borderColor;
    const float innerWidth = std::max(0.0F, rect.width - hspace());
    const float innerHeight = std::max(0.0F, rect.height - vspace());
    const std::size_t count = visible_children(children_);
    float fixed = 0.0F, flexTotal = 0.0F;
    for (ElementPtr &c : children_) {
      if (!c->style().visible || c->style().absolute)
        continue;
      if (c->style().flex > 0.0F) {
        flexTotal += c->style().flex;
      } else {
        fixed += c->resolve_w(innerWidth);
        if (c->style().marginLeft.has_value()) {
          fixed += *c->style().marginLeft;
        }
        if (c->style().marginRight.has_value()) {
          fixed += *c->style().marginRight;
        }
      }
    }
    if (count > 1)
      fixed += style_.gap * float(count - 1);
    const float remaining = std::max(0.0F, innerWidth - fixed);
    float extra_gap = 0.0F;
    if (flexTotal <= 0.0F && style_.justify.has_value() &&
        *style_.justify != Align::Start) {
      const float leftover = std::max(0.0F, innerWidth - fixed);
      if (*style_.justify == Align::SpaceBetween) {
        if (count > 1) {
          extra_gap = leftover / static_cast<float>(count - 1);
        }
      } else {
        cursorX += *style_.justify == Align::Center ? leftover * 0.5F : leftover;
      }
    }
    std::size_t index = 0;
    for (ElementPtr &child : children_) {
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      const float childWidth = child->style().flex > 0.0F
                                   ? remaining * child->style().flex / flexTotal
                                   : child->resolve_w(innerWidth);
      const float childHeight =
          child->style().heightPercent ? child->resolve_h(innerHeight)
          : child->style().align == Align::Stretch ? innerHeight
                                                   : child->measured().height;
      float childY = innerY;
      if (child->style().align == Align::Center) {
        childY = innerY + (innerHeight - childHeight) * 0.5F;
      } else if (child->style().align == Align::End) {
        childY = innerY + innerHeight - childHeight;
      }
      if (child->style().marginLeft.has_value()) {
        cursorX += *child->style().marginLeft;
      }
      child->arrange(Rect{cursorX, childY, childWidth, childHeight});
      cursorX += childWidth;
      if (child->style().marginRight.has_value()) {
        cursorX += *child->style().marginRight;
      }
      if (index + 1 < count) {
        cursorX += style_.gap + extra_gap;
      }
      ++index;
    }
    for (ElementPtr &child : children_) {
      if (child->style().visible && child->style().absolute) {
        arrange_absolute(child, rect);
      }
    }
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible) {
      return;
    }
    render_box(context, *this);
    const TextStyle childText = resolve_text_style(visual_style(), text);
    for (const ElementPtr &child : children_) {
      if (child->style().visible) {
        child->render(context, childText);
      }
    }
  }
};

class ImageElement : public Element {
public:
  std::string_view tag() const override { return "image"; }
  void measure(const MeasureContext &, const TextStyle &) override {
    const std::string source = attribute("src");
    if (!source.empty() && !style_.backgroundImage.has_value()) {
      style_.backgroundImage = source;
    }
    measured_.width = style_.width.value_or(0.0F);
    measured_.height = style_.height.value_or(0.0F);
  }

  void render(RenderContext &context, const TextStyle &) const override {
    const ComputedStyle &visual = visual_style();
    if (!visual.visible || !visual.backgroundImage.has_value()) {
      return;
    }
    const ImageFit fit = parse_fit(attribute("fit"));
    const Rect target = fit_rect(context.image_size(*visual.backgroundImage),
                                 bounds_, fit);
    const bool clipped =
        fit != ImageFit::Stretch &&
        (target.x < bounds_.x || target.y < bounds_.y ||
         target.x + target.width > bounds_.x + bounds_.width ||
         target.y + target.height > bounds_.y + bounds_.height);
    if (clipped) {
      context.push_clip(bounds_);
    }
    if (visual.background.has_value()) {
      context.draw_image_tinted(*visual.backgroundImage, target,
                                *visual.background, visual.opacity);
    } else {
      context.draw_image(*visual.backgroundImage, target, visual.opacity);
    }
    if (clipped) {
      context.pop_clip();
    }
  }
};

class LabelElement : public Element {
public:
  std::string_view tag() const override { return "label"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    text_ = attribute("text");
    const TextStyle resolved = resolve_text_style(style_, text);
    if (style_.uppercase) {
      std::transform(text_.begin(), text_.end(), text_.begin(),
                     [](unsigned char c) {
                       return static_cast<char>(std::toupper(c));
                     });
    }
    ComputedStyle sizing = style_;
    sizing.fontFamily = resolved.fontFamily;
    sizing.fontSize = resolved.fontSize;
    sizing.letterSpacing = resolved.letterSpacing;
    sizing.bold = resolved.bold;
    const Size natural = context.text_size(text_, sizing);
    line_height_ =
        resolved.lineHeight > 0.0F ? resolved.lineHeight : natural.height;
    leading_ = std::max(0.0F, (line_height_ - natural.height) * 0.5F);
    text_align_ = resolved.textAlign;
    lines_.clear();
    if (style_.width.has_value() && style_.nowrap) {
      std::string line = text_;
      if (style_.ellipsis) {
        const std::string suffix = "...";
        while (!line.empty() &&
               context.text_size(line + suffix, sizing).width >
                   *style_.width) {
          line.pop_back();
        }
        if (line != text_) {
          line += suffix;
        }
      }
      lines_.emplace_back(line, context.text_size(line, sizing).width);
      measured_.width = *style_.width;
      measured_.height = line_height_;
    } else if (style_.width.has_value()) {
      wrap_lines(text_, *style_.width, context, sizing);
      if (style_.maxLines.has_value() && lines_.size() >
              static_cast<std::size_t>(*style_.maxLines)) {
        lines_.resize(static_cast<std::size_t>(*style_.maxLines));
        if (style_.ellipsis && !lines_.empty()) {
          auto &[last, last_width] = lines_.back();
          const std::string suffix = "...";
          while (!last.empty() &&
                 context.text_size(last + suffix, sizing).width >
                     *style_.width) {
            last.pop_back();
          }
          last += suffix;
          last_width = context.text_size(last, sizing).width;
        }
      }
      if (lines_.empty()) {
        lines_.emplace_back(std::string{}, 0.0F);
      }
      measured_.width = *style_.width;
      measured_.height = line_height_ * static_cast<float>(lines_.size());
    } else {
      std::size_t line_start = 0;
      float max_width = 0.0F;
      while (line_start <= text_.size()) {
        const std::size_t line_end = text_.find('\n', line_start);
        std::string line =
            line_end == std::string::npos
                ? text_.substr(line_start)
                : text_.substr(line_start, line_end - line_start);
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        const float line_width = context.text_size(line, sizing).width;
        max_width = std::max(max_width, line_width);
        lines_.emplace_back(line, line_width);
        if (line_end == std::string::npos) {
          break;
        }
        line_start = line_end + 1;
      }
      if (lines_.empty()) {
        lines_.emplace_back(std::string{}, 0.0F);
      }
      measured_.width = max_width;
      measured_.height = line_height_ * static_cast<float>(lines_.size());
    }
    if (style_.width.has_value()) {
      measured_.width = *style_.width;
    }
    if (style_.height.has_value()) {
      measured_.height = *style_.height;
    }
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible) {
      return;
    }
    const ComputedStyle visual = visual_style();
    const TextStyle resolved = resolve_text_style(visual, text);
    ComputedStyle effective = visual;
    effective.fontFamily = resolved.fontFamily;
    effective.fontSize = resolved.fontSize;
    effective.color = resolved.color;
    effective.textShadow = resolved.textShadow;
    effective.letterSpacing = resolved.letterSpacing;
    effective.bold = resolved.bold;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
      const auto &[line, line_width] = lines_[i];
      float x = bounds_.x;
      if (text_align_ == Align::Center) {
        x = bounds_.x + (bounds_.width - line_width) * 0.5F;
      } else if (text_align_ == Align::End) {
        x = bounds_.x + bounds_.width - line_width;
      }
      const float y =
          bounds_.y + line_height_ * static_cast<float>(i) + leading_;
      context.draw_text(line, Rect{x, y, line_width, line_height_}, effective);
    }
  }

private:
  void wrap_lines(const std::string &text, float max_width,
                  const MeasureContext &context, const ComputedStyle &sizing) {
    const auto push_line = [&](const std::string &line) {
      lines_.emplace_back(line, context.text_size(line, sizing).width);
    };
    const auto break_long_word = [&](const std::string &word) {
      std::string chunk;
      for (const char character : word) {
        const std::string candidate = chunk + character;
        if (!chunk.empty() &&
            context.text_size(candidate, sizing).width > max_width) {
          push_line(chunk);
          chunk.clear();
        }
        chunk.push_back(character);
      }
      return chunk;
    };

    std::size_t line_start = 0;
    while (line_start <= text.size()) {
      const std::size_t line_end = text.find('\n', line_start);
      const std::string raw_line =
          line_end == std::string::npos
              ? text.substr(line_start)
              : text.substr(line_start, line_end - line_start);
      std::string paragraph = raw_line;
      if (!paragraph.empty() && paragraph.back() == '\r') {
        paragraph.pop_back();
      }

      std::vector<std::string> words;
      std::size_t start = 0;
      while (start < paragraph.size()) {
        while (start < paragraph.size() &&
               std::isspace(static_cast<unsigned char>(paragraph[start])) &&
               paragraph[start] != '\n') {
          ++start;
        }
        if (start >= paragraph.size()) {
          break;
        }
        std::size_t end = start;
        while (end < paragraph.size() &&
               !std::isspace(static_cast<unsigned char>(paragraph[end]))) {
          ++end;
        }
        if (end > start) {
          words.emplace_back(paragraph.substr(start, end - start));
        }
        start = end;
      }

      if (words.empty()) {
        push_line(std::string{});
      } else {
        std::string current;
        for (const std::string &word : words) {
          if (context.text_size(word, sizing).width > max_width) {
            if (!current.empty()) {
              push_line(current);
              current.clear();
            }
            current = break_long_word(word);
            continue;
          }
          if (current.empty()) {
            current = word;
            continue;
          }
          const std::string candidate = current + ' ' + word;
          if (context.text_size(candidate, sizing).width <= max_width) {
            current = candidate;
          } else {
            push_line(current);
            current = word;
          }
        }
        if (!current.empty()) {
          push_line(current);
        }
      }

      if (line_end == std::string::npos) {
        break;
      }
      line_start = line_end + 1;
    }
  }

  std::string text_;
  std::vector<std::pair<std::string, float>> lines_;
  float line_height_ = 0.0F;
  float leading_ = 0.0F;
  Align text_align_ = Align::Start;
};

class SplashElement : public Element {
public:
  std::string_view tag() const override { return "splash"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    text_ = attribute("text");
    if (text_.empty()) {
      text_ = attribute("label");
    }
    const TextStyle resolved = resolve_text_style(style_, text);
    ComputedStyle sizing = style_;
    sizing.fontFamily = resolved.fontFamily;
    sizing.fontSize = resolved.fontSize;
    sizing.letterSpacing = resolved.letterSpacing;
    sizing.bold = resolved.bold;
    natural_ = context.text_size(text_, sizing);
    measured_.width = style_.width.value_or(0.0F);
    measured_.height = style_.height.value_or(natural_.height > 0.0F ? natural_.height : 20.0F);
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible || text_.empty()) {
      return;
    }
    const ComputedStyle visual = visual_style();
    const TextStyle resolved = resolve_text_style(visual, text);
    ComputedStyle effective = visual;
    effective.fontFamily = resolved.fontFamily;
    effective.fontSize = resolved.fontSize;
    effective.color = resolved.color;
    effective.textShadow = resolved.textShadow;
    effective.letterSpacing = resolved.letterSpacing;
    effective.bold = resolved.bold;
    float text_width = natural_.width;
    if (text_width <= 0.0F) {
      text_width = context.text_size(text_, effective).width;
    }
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
    const float t = static_cast<float>(now % 1000) / 1000.0F;
    const float ss = style_scale();
    float sss = 1.8f - std::abs(std::sin(t * 3.14159265f * 2.0f) * 0.1f);
    sss = sss * (100.0f * ss) / (text_width + 32.0F * ss);
    Rect anchor = bounds_;
    anchor.x = bounds_.x + bounds_.width * 0.72F;
    anchor.y = bounds_.y - (text_width > 980.0F * ss ? 34.0F * ss : 68.0F * ss);
    anchor.width = bounds_.width;
    anchor.height = bounds_.height * 2.0F;
    context.draw_text_rotated(text_, anchor, effective, -17.0F, sss);
  }

private:
  std::string text_;
  Size natural_{};
};

class ButtonElement : public Element {
public:
  std::string_view tag() const override { return "button"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    const TextStyle childText = resolve_text_style(style_, text);
    float contentWidth = 0.0F;
    float contentHeight = 0.0F;
    for (ElementPtr &child : children_) {
      child->measure(context, childText);
      contentWidth = std::max(contentWidth, child->measured().width);
      contentHeight = std::max(contentHeight, child->measured().height);
    }
    const float padX = style_.padding > 0.0F ? style_.padding : 12.0F;
    const float padY = style_.padding > 0.0F ? style_.padding : 8.0F;
    measured_.width = clamped_width(contentWidth + padX * 2.0F);
    measured_.height = clamped_height(contentHeight + padY * 2.0F);
  }

  void arrange(const Rect &rect) override {
    bounds_ = rect;
    for (ElementPtr &child : children_) {
      const float childWidth = child->measured().width;
      const float childHeight = child->measured().height;
      child->arrange(Rect{
          rect.x + (rect.width - childWidth) * 0.5F,
          rect.y + (rect.height - childHeight) * 0.5F,
          childWidth,
          childHeight,
      });
    }
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible) {
      return;
    }
    render_box(context, *this);
    const TextStyle childText = resolve_text_style(visual_style(), text);
    for (const ElementPtr &child : children_) {
      child->render(context, childText);
    }
  }
};

class ScrollElement : public Element {
public:
  std::string_view tag() const override { return "scroll"; }
  void measure(const MeasureContext &context, const TextStyle &text) override {
    const TextStyle childText = resolve_text_style(style_, text);
    content_height_ = 0.0F;
    float contentWidth = 0.0F;
    autoscroll_duration_ = 0.0F;
    autoscroll_from_ = 50.0F;
    autoscroll_to_ = -200.0F;
    hide_partial_ = attribute("hide-partial") == "true";
    if (const std::string &auto_scroll = attribute("autoscroll");
        !auto_scroll.empty()) {
      autoscroll_duration_ = std::atof(auto_scroll.c_str());
      if (!attribute("autoscroll-from").empty()) {
        autoscroll_from_ = std::atof(attribute("autoscroll-from").c_str());
      }
      if (!attribute("autoscroll-to").empty()) {
        autoscroll_to_ = std::atof(attribute("autoscroll-to").c_str());
      }
    }
    for (ElementPtr &child : children_) {
      child->measure(context, childText);
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      contentWidth = std::max(contentWidth, child->measured().width);
      content_height_ += child->measured().height;
      if (child->style().marginTop.has_value()) {
        content_height_ += *child->style().marginTop;
      }
      if (child->style().marginBottom.has_value()) {
        content_height_ += *child->style().marginBottom;
      }
    }
    const std::size_t count = visible_children(children_);
    if (count > 1) {
      content_height_ += style_.gap * static_cast<float>(count - 1);
    }
    const float content_height = content_height_ + vspace();
    const float cap =
        style_.height.value_or(style_.maxHeight.value_or(content_height));
    measured_.width = clamped_width(contentWidth + hspace());
    if (attribute("hcap")!="true") {measured_.height = std::min(content_height, cap);} else {measured_.height = cap;} //neo: apply height cap instead of minimum
  }

  void arrange(const Rect &rect) override {
    bounds_ = rect;
    const float borderColor = style_.borderWidth;
    const float view_height = rect.height - vspace();
    const float max_scroll = std::max(0.0F, content_height_ - view_height);
    if (autoscroll_duration_ <= 0.0F) {
      scroll_offset_ = std::clamp(scroll_offset_, 0.0F, max_scroll);
    }
    const float innerX = rect.x + pad_left() + borderColor;
    float cursorY = rect.y + pad_top() + borderColor - scroll_offset_;
    const float innerWidth = std::max(0.0F, rect.width - hspace());
    const std::size_t count = visible_children(children_);
    std::size_t index = 0;
    for (ElementPtr &child : children_) {
      if (!child->style().visible || child->style().absolute) {
        continue;
      }
      const float childWidth =
          child->style().widthPercent ? child->resolve_w(innerWidth)
          : child->style().align == Align::Stretch ? innerWidth
                                                   : child->measured().width;
      const float childHeight = child->resolve_h(view_height);
      if (child->style().marginTop.has_value()) {
        cursorY += *child->style().marginTop;
      }
      child->arrange(Rect{innerX, cursorY, childWidth, childHeight});
      cursorY += childHeight;
      if (child->style().marginBottom.has_value()) {
        cursorY += *child->style().marginBottom;
      }
      if (index + 1 < count) {
        cursorY += style_.gap;
      }
      ++index;
    }
    for (ElementPtr &child : children_) {
      if (child->style().visible && child->style().absolute) {
        arrange_absolute(child, rect);
      }
    }
  }

  void render(RenderContext &context, const TextStyle &text) const override {
    if (!style_.visible) {
      return;
    }
    render_box(context, *this);
    const float in_l = pad_left() + style_.borderWidth;
    const float in_t = pad_top() + style_.borderWidth;
    const float in_r = pad_right() + style_.borderWidth;
    const float in_b = pad_bottom() + style_.borderWidth;
    const Rect view{bounds_.x + in_l, bounds_.y + in_t,
                    bounds_.width - in_l - in_r, bounds_.height - in_t - in_b};
    context.push_clip(view);
    const TextStyle childText = resolve_text_style(visual_style(), text);
    if (hide_partial_) {
      render_visible_children(this, context, childText, view);
    } else {
      for (const ElementPtr &child : children_) {
        if (child->style().visible) {
          child->render(context, childText);
        }
      }
    }
    context.pop_clip();
  }

  void on_wheel(float delta_y) override {
    if (autoscroll_duration_ > 0.0F) {
      return;
    }
    const float view_height = bounds_.height - vspace();
    const float max_scroll = std::max(0.0F, content_height_ - view_height);
    const float step = item_step();
    const float speed = step > 1.0F ? step : kScrollSpeed;
    raw_offset_ = std::clamp(raw_offset_ + delta_y * speed, 0.0F, max_scroll);
    scroll_offset_ = step > 1.0F ? std::nearbyint(raw_offset_ / step) * step : raw_offset_;
    scroll_offset_ = std::clamp(scroll_offset_, 0.0F, max_scroll);
    arrange(bounds_);
  }

  float item_step() const {
    const Element *parent = this;
    const Element *node = nullptr;
    for (const ElementPtr &child : children_) {
      if (child->style().visible && !child->style().absolute) {
        node = child.get();
        break;
      }
    }
    while (node != nullptr) {
      std::size_t visible_siblings = 0;
      const Element *first_sibling = nullptr;
      for (const ElementPtr &sibling : parent->children()) {
        if (sibling->style().visible && !sibling->style().absolute) {
          ++visible_siblings;
          if (first_sibling == nullptr) {
            first_sibling = sibling.get();
          }
        }
      }
      if (visible_siblings > 1) {
        float height = first_sibling->bounds().height;
        if (height <= 0.0F) {
          height = first_sibling->measured().height;
        }
        return height > 0.0F ? height + parent->style().gap : 0.0F;
      }
      const Element *next = nullptr;
      for (const ElementPtr &child : node->children()) {
        if (child->style().visible && !child->style().absolute) {
          next = child.get();
          break;
        }
      }
      parent = node;
      node = next;
    }
    return 0.0F;
  }

  std::pair<float, float> scroll_state() const override {
    return {scroll_offset_, raw_offset_};
  }

  void set_scroll_state(float offset, float raw) override {
    scroll_offset_ = offset;
    raw_offset_ = raw;
    arrange(bounds_);
  }

  bool hides_partial_items() const override { return hide_partial_; }
  Rect scroll_viewport() const override {
    const float in_l = pad_left() + style_.borderWidth;
    const float in_t = pad_top() + style_.borderWidth;
    const float in_r = pad_right() + style_.borderWidth;
    const float in_b = pad_bottom() + style_.borderWidth;
    return Rect{bounds_.x + in_l, bounds_.y + in_t, bounds_.width - in_l - in_r,
                bounds_.height - in_t - in_b};
  }

  Element *scroll_hit_test(const Vec2 &point) override {
    if (!style_.visible || !bounds_.contains(point)) {
      return nullptr;
    }
    for (auto iterator = children_.rbegin(); iterator != children_.rend();
         ++iterator) {
      if (Element *found = (*iterator)->scroll_hit_test(point)) {
        return found;
      }
    }
    return autoscroll_duration_ > 0.0F ? nullptr : this;
  }

  bool scroll_to(const Rect &target) override {
    if (autoscroll_duration_ > 0.0F) {
      return false;
    }
    const float view_top = bounds_.y + pad_top() + style_.borderWidth;
    const float view_bottom =
        bounds_.y + bounds_.height - pad_bottom() - style_.borderWidth;
    const float view_height = bounds_.height - vspace();
    const float max_scroll = std::max(0.0F, content_height_ - view_height);
    float delta = 0.0F;
    if (target.y < view_top - 1.0F) {
      delta = target.y - view_top;
    } else if (target.y + target.height > view_bottom + 1.0F) {
      delta = target.y + target.height - view_bottom;
    }
    if (delta != 0.0F) {
      scroll_offset_ = std::clamp(scroll_offset_ + delta, 0.0F, max_scroll);
      raw_offset_ = scroll_offset_;
      arrange(bounds_);
    }
    return true;
  }

  void seed_clock(uint64_t ticks) override {
    start_ticks_ = ticks;
    Element::seed_clock(ticks);
  }

  bool tick(uint64_t now_ticks) override {
    bool active = Element::tick(now_ticks);
    if (autoscroll_duration_ <= 0.0F) {
      return active;
    }
    const float view_height = bounds_.height - vspace();
    const uint64_t duration_ms =
        static_cast<uint64_t>(autoscroll_duration_ * 1000.0F);
    const uint64_t elapsed =
        now_ticks >= start_ticks_ ? now_ticks - start_ticks_ : 0U;
    const float progress =
        duration_ms > 0U ? std::min(1.0F, static_cast<float>(elapsed) /
                                              static_cast<float>(duration_ms))
                         : 1.0F;
    const float fraction_percent =
        autoscroll_from_ + (autoscroll_to_ - autoscroll_from_) * progress;
    const float fraction = fraction_percent * 0.01F;
    scroll_offset_ =
        (content_height_ - view_height) * 0.5F - fraction * content_height_;
    return elapsed < duration_ms;
  }

private:
  static constexpr float kScrollSpeed = 24.0F;
  float scroll_offset_ = 0.0F;
  float raw_offset_ = 0.0F;
  float content_height_ = 0.0F;
  float autoscroll_duration_ = 0.0F;
  float autoscroll_from_ = 50.0F;
  float autoscroll_to_ = -200.0F;
  bool hide_partial_ = false;
  uint64_t start_ticks_ = 0U;
};
} // namespace
namespace {
size_t utf8_prev(const std::string &s, size_t pos) {
  if (pos == 0) {
    return 0;
  }
  size_t i = pos - 1;
  while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0U) == 0x80U) {
    --i;
  }
  return i;
}

size_t utf8_next(const std::string &s, size_t pos) {
  if (pos >= s.size()) {
    return s.size();
  }
  size_t i = pos + 1;
  while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0U) == 0x80U) {
    ++i;
  }
  return i;
}

size_t clamp_to_char_boundary(const std::string &s, size_t pos) {
  if (pos > s.size()) {
    pos = s.size();
  }
  while (pos > 0 && pos < s.size() &&
         (static_cast<unsigned char>(s[pos]) & 0xC0U) == 0x80U) {
    --pos;
  }
  return pos;
}

std::string sanitize_text(std::string_view text, bool multiline) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      if (multiline) {
        out.push_back(c);
      }
      continue;
    }
    if (static_cast<unsigned char>(c) < 0x20U) {
      continue;
    }
    out.push_back(c);
  }
  return out;
}

template <typename Measure>
std::vector<TextInputElement::LineSpan>
build_lines(const std::string &text, const ComputedStyle &style, float max_width,
            const Measure &measure) {
  std::vector<TextInputElement::LineSpan> lines;
  const size_t len = text.size();
  size_t line_start = 0;
  auto push_span = [&](size_t start, size_t end) {
    lines.push_back({start, end});
  };

  size_t i = 0;
  while (i <= len) {
    if (i == len || text[i] == '\n') {
      size_t seg_start = line_start;
      size_t seg_end = i;
      if (max_width <= 0.0F) {
        push_span(seg_start, seg_end);
      } else if (seg_start == seg_end) {
        push_span(seg_start, seg_end);
      } else {
        size_t pos = seg_start;
        while (pos < seg_end) {
          size_t next = utf8_next(text, pos);
          size_t fit = next;
          size_t last_space = std::string::npos;
          while (next <= seg_end) {
            std::string chunk = text.substr(pos, next - pos);
            Size sz = measure(chunk, style);
            if (sz.width > max_width && fit > pos) {
              break;
            }
            if (next < seg_end && text[next - 1] == ' ') {
              last_space = next;
            }
            fit = next;
            if (next == seg_end) {
              break;
            }
            next = utf8_next(text, next);
          }
          size_t break_at = fit;
          if (fit < seg_end && last_space != std::string::npos && last_space > pos) {
            break_at = last_space;
          }
          if (break_at <= pos) {
            break_at = std::min(seg_end, utf8_next(text, pos));
          }
          push_span(pos, break_at);
          pos = break_at;
        }
      }
      if (i == len) {
        break;
      }
      line_start = i + 1;
      i = line_start;
      if (i == len) {
        push_span(line_start, line_start);
        break;
      }
      continue;
    }
    ++i;
  }
  if (lines.empty()) {
    lines.push_back({0, 0});
  }
  return lines;
}

size_t line_index_for_cursor(const std::vector<TextInputElement::LineSpan> &lines, size_t cursor) {
  if (lines.empty()) {
    return 0;
  }
  for (size_t i = 0; i < lines.size(); ++i) {
    const auto &l = lines[i];
    if (cursor < l.start) {
      return i == 0 ? 0 : i - 1;
    }
    if (cursor <= l.end) {
      if (cursor == l.end && i + 1 < lines.size() && lines[i + 1].start == l.end) {
        continue;
      }
      return i;
    }
  }
  return lines.size() - 1;
}

size_t column_for_cursor(const std::string &text, const TextInputElement::LineSpan &line, size_t cursor) {
  size_t col = 0;
  size_t pos = line.start;
  while (pos < cursor && pos < line.end) {
    pos = utf8_next(text, pos);
    ++col;
  }
  return col;
}

size_t cursor_for_column(const std::string &text, const TextInputElement::LineSpan &line, size_t col) {
  size_t pos = line.start;
  size_t c = 0;
  while (pos < line.end && c < col) {
    pos = utf8_next(text, pos);
    ++c;
  }
  return pos;
}
} // namespace

TextInputElement::TextInputElement() { set_interactive(true); }
SliderElement::SliderElement() { set_interactive(true); }
void TextInputElement::clamp_cursor() {
  cursor_ = clamp_to_char_boundary(buffer_, cursor_);
  anchor_ = clamp_to_char_boundary(buffer_, anchor_);
  if (cursor_ > buffer_.size()) {
    cursor_ = buffer_.size();
  }
  if (anchor_ > buffer_.size()) {
    anchor_ = buffer_.size();
  }
}

size_t TextInputElement::selection_start() const {
  return std::min(cursor_, anchor_);
}

size_t TextInputElement::selection_end() const {
  return std::max(cursor_, anchor_);
}

bool TextInputElement::has_selection() const {
  return cursor_ != anchor_;
}

void TextInputElement::erase_selection() {
  if (!has_selection()) {
    return;
  }
  const size_t start = selection_start();
  const size_t end = selection_end();
  buffer_.erase(start, end - start);
  cursor_ = start;
  anchor_ = start;
}

void TextInputElement::end_edit(bool commit) {
  if (!editing_) {
    return;
  }
  if (commit) {
    StringMap attrs = attributes();
    attrs["value"] = buffer_;
    set_attributes(std::move(attrs));
  }
  editing_ = false;
  buffer_.clear();
  cursor_ = 0;
  anchor_ = 0;
  lines_.clear();
}

std::string TextInputElement::text() const {
  return editing_ ? buffer_ : attribute("value");
}

bool TextInputElement::multiline() const {
  return attribute("multiline") == "true";
}

void TextInputElement::insert(std::string_view inserted) {
  if (!editing_) {
    return;
  }
  const std::string cleaned = sanitize_text(inserted, multiline());
  if (cleaned.empty()) {
    return;
  }
  erase_selection();
  buffer_.insert(cursor_, cleaned);
  cursor_ += cleaned.size();
  anchor_ = cursor_;
}

void TextInputElement::backspace() {
  if (!editing_) {
    return;
  }
  if (has_selection()) {
    erase_selection();
    return;
  }
  if (cursor_ == 0 || buffer_.empty()) {
    return;
  }
  const size_t prev = utf8_prev(buffer_, cursor_);
  buffer_.erase(prev, cursor_ - prev);
  cursor_ = prev;
  anchor_ = cursor_;
}

void TextInputElement::paste(std::string_view text_value) {
  insert(text_value);
}

std::string TextInputElement::selected_text() const {
  if (!has_selection()) {
    return "";
  }
  return buffer_.substr(selection_start(), selection_end() - selection_start());
}

std::string TextInputElement::cut_selection() {
  std::string out = selected_text();
  if (!out.empty()) {
    erase_selection();
  }
  return out;
}

void TextInputElement::select_all() {
  anchor_ = 0;
  cursor_ = buffer_.size();
}

void TextInputElement::move_cursor_left(bool select) {
  if (!select && has_selection()) {
    cursor_ = selection_start();
    anchor_ = cursor_;
    return;
  }
  if (cursor_ > 0) {
    cursor_ = utf8_prev(buffer_, cursor_);
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

void TextInputElement::move_cursor_right(bool select) {
  if (!select && has_selection()) {
    cursor_ = selection_end();
    anchor_ = cursor_;
    return;
  }
  if (cursor_ < buffer_.size()) {
    cursor_ = utf8_next(buffer_, cursor_);
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

void TextInputElement::move_cursor_home(bool select) {
  if (lines_.empty()) {
    cursor_ = 0;
  } else {
    const size_t idx = line_index_for_cursor(lines_, cursor_);
    cursor_ = lines_[idx].start;
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

void TextInputElement::move_cursor_end(bool select) {
  if (lines_.empty()) {
    cursor_ = buffer_.size();
  } else {
    const size_t idx = line_index_for_cursor(lines_, cursor_);
    cursor_ = lines_[idx].end;
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

void TextInputElement::move_cursor_up(bool select) {
  if (lines_.empty()) {
    return;
  }
  const size_t idx = line_index_for_cursor(lines_, cursor_);
  if (idx == 0) {
    cursor_ = 0;
  } else {
    const size_t col = column_for_cursor(buffer_, lines_[idx], cursor_);
    cursor_ = cursor_for_column(buffer_, lines_[idx - 1], col);
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

void TextInputElement::move_cursor_down(bool select) {
  if (lines_.empty()) {
    return;
  }
  const size_t idx = line_index_for_cursor(lines_, cursor_);
  if (idx + 1 >= lines_.size()) {
    cursor_ = buffer_.size();
  } else {
    const size_t col = column_for_cursor(buffer_, lines_[idx], cursor_);
    cursor_ = cursor_for_column(buffer_, lines_[idx + 1], col);
  }
  if (!select) {
    anchor_ = cursor_;
  }
}

bool TextInputElement::begin_edit() {
  buffer_ = attribute("value");
  cursor_ = buffer_.size();
  anchor_ = cursor_;
  editing_ = true;
  return true;
}

void TextInputElement::measure(const MeasureContext &context,
                               const TextStyle &inherited) {
  const TextStyle resolved = resolve_text_style(style_, inherited);
  std::string label = attribute("label");
  if (!label.empty()) {
    ComputedStyle sizing = style_;
    sizing.fontFamily = resolved.fontFamily;
    sizing.fontSize = resolved.fontSize;
    Size label_size = context.text_size(label, sizing);
    label_width_ = label_size.width;
    label_height_ = label_size.height;
  } else {
    label_width_ = 0.0F;
    label_height_ = 0.0F;
  }
  box_height_ = multiline() ? 110.0F * style_scale() : 40.0F * style_scale();
  const float content_width =
      std::max(style_.width.value_or(label_width_), label_width_);
  const float content_height =
      label_height_ + (label.empty() ? 0.0F : 4.0F) + box_height_;
  measured_.width = clamped_width(content_width);
  measured_.height = clamped_height(content_height);
}

void TextInputElement::arrange(const Rect &rect) { bounds_ = rect; }
void TextInputElement::render(RenderContext &context,
                              const TextStyle &inherited) const {
  if (!style_.visible) {
    return;
  }
  const TextStyle resolved = resolve_text_style(visual_style(), inherited);
  ComputedStyle label_style = visual_style();
  label_style.fontFamily = resolved.fontFamily;
  label_style.fontSize = resolved.fontSize;
  label_style.color = Color{0, 0, 0, 255};
  label_style.textShadow.enabled = false;
  ComputedStyle text_style = label_style;
  text_style.color = Color{255, 255, 255, 255};

  const float label_gap = label_height_ > 0.0F ? 4.0F * style_scale() : 0.0F;
  const Rect box{bounds_.x, bounds_.y + label_height_ + label_gap,
                 bounds_.width, box_height_};
  context.draw_image("/images/Button_Background2.png", box, style_.opacity);

  std::string label = attribute("label");
  if (!label.empty()) {
    context.draw_text(label,
                      Rect{bounds_.x, bounds_.y, label_width_, label_height_},
                      label_style);
  }

  const std::string &display = editing_ ? buffer_ : attribute("value");
  if (display.empty() && !editing_) {
    return;
  }

  const float padding_x = 8.0F * style_scale();
  const float max_text_width = std::max(0.0F, box.width - padding_x * 2.0F);
  line_height_ = static_cast<float>(resolved.fontSize) + 4.0F * style_scale();
  const float wrap_width = multiline() ? max_text_width : 0.0F;
  lines_ = build_lines(display, text_style, wrap_width,
                       [&](const std::string &t, const ComputedStyle &s) {
                         return context.text_size(t, s);
                       });

  float line_y = box.y + (box.height - std::min(line_height_, box.height)) * 0.5F;
  if (multiline()) {
    line_y = box.y + 4.0F * style_scale();
  }

  context.push_clip(box);
  for (size_t i = 0; i < lines_.size(); ++i) {
    const auto &span = lines_[i];
    const std::string line =
        display.substr(span.start, span.end > span.start ? span.end - span.start : 0);
    Rect line_rect{box.x + padding_x, line_y, max_text_width, line_height_};
    if (attribute("center") == "true" && !line.empty()) {
      const Size line_size = context.text_size(line, text_style);
      line_rect.x += std::max(0.0F, (line_rect.width - line_size.width) * 0.5F);
    }
    context.draw_text(line, line_rect, text_style);
    if (editing_) {
      const size_t cursor = std::min(cursor_, display.size());
      const bool cursor_on_line =
          (cursor >= span.start && cursor < span.end) ||
          (cursor == span.end &&
           (i + 1 == lines_.size() || lines_[i + 1].start != span.end));
      if (cursor_on_line) {
        const std::string before = display.substr(span.start, cursor - span.start);
        const float caret_x = line_rect.x + (before.empty() ? 0.0F : context.text_size(before, text_style).width);
        const float caret_w = std::max(6.0F, static_cast<float>(resolved.fontSize) * 0.55F);
        const float caret_h = std::max(2.0F, static_cast<float>(resolved.fontSize) * 0.12F);
        const float caret_y = line_y + (line_height_ + static_cast<float>(resolved.fontSize)) * 0.5F - caret_h;
        context.fill_rect(Rect{caret_x, caret_y, caret_w, caret_h}, Color{255, 255, 255, 230});
      }
    }

    line_y += line_height_;
    if (line_y > box.y + box.height) {
      break;
    }
  }

  context.pop_clip();
}
void SliderElement::measure(const MeasureContext &context,
                            const TextStyle &inherited) {
  const TextStyle resolved = resolve_text_style(style_, inherited);
  std::string label = attribute("label");
  if (!label.empty()) {
    ComputedStyle sizing = style_;
    sizing.fontFamily = resolved.fontFamily;
    sizing.fontSize = resolved.fontSize;
    Size label_size = context.text_size(label, sizing);
    label_width_ = label_size.width;
    label_height_ = label_size.height;
  } else {
    label_width_ = 0.0F;
    label_height_ = 0.0F;
  }
  min_ = std::atoi(attribute("min").empty() ? "0" : attribute("min").c_str());
  max_ = std::atoi(attribute("max").empty() ? "100" : attribute("max").c_str());
  if (max_ < min_) {
    std::swap(min_, max_);
  }
  value_ = std::clamp(std::atoi(attribute("value").c_str()), min_, max_);
  measured_.width = clamped_width(style_.width.value_or(600.0F));
  measured_.height = clamped_height(style_.height.value_or(40.0F));
}
void SliderElement::arrange(const Rect &rect) { bounds_ = rect; }
void SliderElement::adjust(int delta) {
  if (max_ < min_) {
    std::swap(min_, max_);
  }
  value_ = std::clamp(value_ + delta, min_, max_);
}
void SliderElement::click_at(float x) {
  if (max_ < min_) {
    std::swap(min_, max_);
  }
  const float width = std::max(1.0F, bounds_.width);
  const int range = std::max(1, max_ - min_);
  value_ = std::clamp(
      min_ + static_cast<int>(((x - bounds_.x) / width) * static_cast<float>(range) + 0.5F),
      min_, max_);
}
void SliderElement::render(RenderContext &context,
                           const TextStyle &inherited) const {
  if (!style_.visible) {
    return;
  }
  render_box(context, *this);
  const float handle_width = 20.0F * style_scale();
  const int range = std::max(1, max_ - min_);
  const float fraction =
      static_cast<float>(value_ - min_) / static_cast<float>(range) *
      (bounds_.width - handle_width);
  context.draw_image(
      "/images/Slider_Handle.png",
      Rect{bounds_.x + fraction, bounds_.y, handle_width, bounds_.height},
      style_.opacity);
  const TextStyle resolved = resolve_text_style(visual_style(), inherited);
  ComputedStyle label_style = visual_style();
  label_style.fontFamily = resolved.fontFamily;
  label_style.fontSize = resolved.fontSize;
  label_style.color = resolved.color;
  label_style.textShadow = resolved.textShadow;
  if (label_width_ > 0.0F) {
    context.draw_text(attribute("label"),
                      Rect{bounds_.x + (bounds_.width - label_width_) * 0.5F,
                           bounds_.y + (bounds_.height - label_height_) * 0.5F,
                           label_width_, label_height_},
                      label_style);
  }
}
Element::Element() = default;
Element::~Element() = default;
Element *Element::add_child(ElementPtr child) {
  child->parent_ = this;
  children_.push_back(std::move(child));
  return children_.back().get();
}

const std::string &Element::attribute(std::string_view name) const {
  static const std::string empty;
  const auto found = attributes_.find(std::string(name));
  return found == attributes_.end() ? empty : found->second;
}

float Element::clamped_width(float available) const {
  if (style_.widthPercent)
    return 0.0F;
  return style_.width.value_or(available);
}
float Element::clamped_height(float available) const {
  if (style_.heightPercent)
    return 0.0F;
  return style_.height.value_or(available);
}
float Element::resolve_w(float parentInner) const {
  return style_.widthPercent ? parentInner * *style_.widthPercent / 100.0F
                             : measured_.width;
}
float Element::resolve_h(float parentInner) const {
  return style_.heightPercent ? parentInner * *style_.heightPercent / 100.0F
                              : measured_.height;
}

void Element::measure(const MeasureContext &, const TextStyle &) {}
void Element::arrange(const Rect &rect) { bounds_ = rect; }
void Element::render(RenderContext &, const TextStyle &) const {}
void Element::on_wheel(float) {}
bool Element::scroll_to(const Rect &) { return false; }
bool Element::tick(uint64_t now_ticks) {
  bool active = false;
  for (const ElementPtr &child : children_) {
    active = child->tick(now_ticks) || active;
  }
  return active;
}
void Element::seed_clock(uint64_t ticks) {
  for (const ElementPtr &child : children_) {
    child->seed_clock(ticks);
  }
}
void Element::reveal() {
  for (Element *ancestor = parent_; ancestor != nullptr;
       ancestor = ancestor->parent_) {
    if (ancestor->scroll_to(bounds_)) {
      break;
    }
  }
}

namespace {
bool part_matches(const DescendantHover::Part &part, const Element &element) {
  if (part.hover && !element.is_hovered()) {
    return false;
  }
  const std::string &selector = part.selector;
  if (selector.empty()) {
    return false;
  }
  if (selector[0] == '#') {
    return element.id() == selector.substr(1);
  }
  std::vector<std::string> tokens;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= selector.size(); ++i) {
    if (i == selector.size() || selector[i] == '.') {
      tokens.push_back(std::string(selector.substr(start, i - start)));
      start = i + 1;
    }
  }
  std::size_t index = 0;
  if (!tokens.empty() && !tokens[0].empty()) {
    if (std::string_view(element.tag()) != tokens[0]) {
      return false;
    }
    index = 1;
  }
  for (std::size_t i = index; i < tokens.size(); ++i) {
    bool found = false;
    for (const std::string &cls : element.classes()) {
      if (cls == tokens[i]) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
  }
  return true;
}
} // namespace

const ComputedStyle *Element::descendant_style() const {
  for (const DescendantHover &rule : descendant_hovers_) {
    if (rule.subject_hover && !hovered_) {
      continue;
    }
    const Element *node = parent_;
    std::size_t index = rule.ancestors.size();
    while (index > 0 && node != nullptr) {
      if (part_matches(rule.ancestors[index - 1], *node)) {
        --index;
      }
      node = node->parent_;
    }
    if (index == 0) {
      descendant_style_ = ComputedStyle::merge(style_, rule.style);
      return &descendant_style_;
    }
  }
  return nullptr;
}

Element *Element::hit_test(const Vec2 &point) {
  if (!style_.visible) {
    return nullptr;
  }
  for (auto iterator = children_.rbegin(); iterator != children_.rend();
       ++iterator) {
    if (Element *found = (*iterator)->hit_test(point)) {
      return found;
    }
  }
  return bounds_.contains(point) ? this : nullptr;
}

Element *Element::scroll_hit_test(const Vec2 &point) {
  if (!style_.visible) {
    return nullptr;
  }
  for (auto iterator = children_.rbegin(); iterator != children_.rend();
       ++iterator) {
    if (Element *found = (*iterator)->scroll_hit_test(point)) {
      return found;
    }
  }
  return nullptr;
}

bool Element::hidden_by_scroll() const {
  for (const Element *ancestor = parent_; ancestor != nullptr;
       ancestor = ancestor->parent_) {
    if (!ancestor->hides_partial_items()) {
      continue;
    }
    const Rect view = ancestor->scroll_viewport();
    for (const Element *current = this; current != ancestor;
         current = current->parent_) {
      const Rect &bounds = current->bounds();
      if (outside_view(bounds, view)) {
        return true;
      }
      if (!fully_inside(bounds, view) && current == this) {
        return true;
      }
    }
    return false;
  }
  return false;
}

Element *Element::find_by_id(const std::string &id) {
  if (id_ == id) {
    return this;
  }
  for (ElementPtr &child : children_) {
    if (Element *found = child->find_by_id(id)) {
      return found;
    }
  }
  return nullptr;
}

ElementRegistry &ElementRegistry::instance() {
  static ElementRegistry registry;
  return registry;
}

void ElementRegistry::register_element(std::string tag,
                                       ElementFactory factory) {
  factories_[std::move(tag)] = std::move(factory);
}

ElementPtr ElementRegistry::create(std::string_view tag) const {
  const auto found = factories_.find(std::string(tag));
  if (found == factories_.end()) {
    return nullptr;
  }
  return found->second();
}

bool ElementRegistry::has(std::string_view tag) const {
  return factories_.contains(std::string(tag));
}

void register_builtin_elements() {
  ElementRegistry &registry = ElementRegistry::instance();
  if (registry.has("column")) {
    return;
  }
  registry.register_element("column",
                            [] { return std::make_unique<ColumnElement>(); });
  registry.register_element("row",
                            [] { return std::make_unique<RowElement>(); });
  registry.register_element("image",
                            [] { return std::make_unique<ImageElement>(); });
  registry.register_element("label",
                            [] { return std::make_unique<LabelElement>(); });
  registry.register_element("button",
                            [] { return std::make_unique<ButtonElement>(); });
  registry.register_element("scroll",
                            [] { return std::make_unique<ScrollElement>(); });
  registry.register_element(
      "textinput", [] { return std::make_unique<TextInputElement>(); });
  registry.register_element("slider",
                            [] { return std::make_unique<SliderElement>(); });
  registry.register_element("splash",
                            [] { return std::make_unique<SplashElement>(); });
}

} // namespace lazuli

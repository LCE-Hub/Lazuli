#pragma once
#include "lazuli/Types.hpp"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lazuli {
struct BorderImage {
  std::string source;
  float sliceTop = 0.0F;
  float sliceRight = 0.0F;
  float sliceBottom = 0.0F;
  float sliceLeft = 0.0F;
  float widthTop = 0.0F;
  float widthRight = 0.0F;
  float widthBottom = 0.0F;
  float widthLeft = 0.0F;
  bool fill = true;
};

struct TextShadow {
  bool enabled = false;
  Color color = Color{63, 63, 63, 255};
  float offsetX = 1.0F;
  float offsetY = 1.0F;
};

struct Gradient {
  enum class Direction { ToBottom, ToTop, ToRight, ToLeft };
  struct Stop {
    float offset = 0.0F;
    Color color = kBlack;
  };
  Direction direction = Direction::ToBottom;
  std::vector<Stop> stops;
};

struct TextStyle {
  std::string fontFamily;
  int fontSize = 16;
  Color color = kWhite;
  TextShadow textShadow;
  float letterSpacing = 0.0F;
  float lineHeight = 0.0F;
  bool bold = false;
  Align textAlign = Align::Start;
};

struct ComputedStyle {
  std::optional<float> width;
  std::optional<float> height;
  std::optional<float> maxHeight;
  std::optional<float> widthPercent;
  std::optional<float> heightPercent;
  std::optional<float> maxHeightPercent;
  float padding = 0.0F;
  std::optional<float> paddingPercent;
  std::optional<float> paddingLeft;
  std::optional<float> paddingRight;
  std::optional<float> paddingTop;
  std::optional<float> paddingBottom;
  std::optional<float> paddingLeftPercent;
  std::optional<float> paddingRightPercent;
  std::optional<float> paddingTopPercent;
  std::optional<float> paddingBottomPercent;
  float gap = 0.0F;
  std::optional<float> gapPercent;
  float margin = 0.0F;
  std::optional<float> marginPercent;
  std::optional<float> marginTop;
  std::optional<float> marginBottom;
  std::optional<float> marginLeft;
  std::optional<float> marginRight;
  std::optional<float> marginTopPercent;
  std::optional<float> marginBottomPercent;
  std::optional<float> marginLeftPercent;
  std::optional<float> marginRightPercent;
  float borderWidth = 0.0F;
  std::optional<float> borderWidthPercent;
  float flex = 0.0F;
  std::optional<Color> background;
  std::optional<std::string> backgroundImage;
  std::optional<BorderImage> borderImage;
  std::optional<Gradient> backgroundGradient;
  std::optional<Color> borderColor;
  std::optional<int> maxLines;
  bool nowrap = false;
  bool ellipsis = false;
  bool uppercase = false;
  std::string fontFamily;
  int fontSize = 16;
  std::optional<float> fontSizePercent;
  Color color = kWhite;
  bool hasColor = false;
  bool hasFontSize = false;
  TextShadow textShadow;
  std::optional<float> letterSpacing;
  std::optional<float> lineHeight;
  bool bold = false;
  std::optional<Align> textAlign;
  float opacity = 1.0F;
  Align align = Align::Stretch;
  std::optional<Align> justify;
  bool visible = true;
  bool hovered = false;
  bool absolute = false;
  float left = 0.0F;
  float top = 0.0F;
  std::optional<float> right;
  std::optional<float> bottom; //neo: im an optional float :3
  std::optional<float> leftPercent;
  std::optional<float> topPercent;
  std::optional<float> rightPercent;
  std::optional<float> bottomPercent;
  static ComputedStyle merge(const ComputedStyle &base,
                             const ComputedStyle &overlay);
};

TextStyle resolve_text_style(const ComputedStyle &style,
                             const TextStyle &inherited);

struct StyleRule {
  std::string selector;
  std::vector<std::string> declarations;
};

struct DescendantHover {
  struct Part {
    std::string selector;
    bool hover = false;
  };
  std::vector<Part> ancestors;
  bool subject_hover = false;
  ComputedStyle style;
};

struct StyleSheet {
  std::vector<StyleRule> rules;
  ComputedStyle applyTo(const ComputedStyle &base, const std::string &tag,
                        const std::string &id,
                        const std::vector<std::string> &classes,
                        bool hovered = false) const;
  const ComputedStyle &compute(const std::string &tag, const std::string &id,
                               const std::vector<std::string> &classes,
                               bool hovered = false) const;
  std::vector<DescendantHover>
  matching_descendants(const std::string &tag, const std::string &id,
                       const std::vector<std::string> &classes) const;
  const std::vector<DescendantHover> &
  matching_descendants_cached(const std::string &tag, const std::string &id,
                              const std::vector<std::string> &classes) const;
  void clear_cache() const {
    computed_cache_.clear();
    descendant_cache_.clear();
    cached_rule_count_ = 0;
  }

private:
  mutable std::map<std::string, ComputedStyle> computed_cache_;
  mutable std::map<std::string, std::vector<DescendantHover>> descendant_cache_;
  mutable std::size_t cached_rule_count_ = 0;
};

bool parse_color(std::string_view text, Color &out);
std::vector<float> parse_sides(const std::string &value);
void apply_style_property(ComputedStyle &style, std::string_view name,
                          std::string_view value);
ComputedStyle parse_inline_style(std::string_view css);
std::vector<StyleRule> parse_style_block(std::string_view css);
void set_style_scale(float scale);
float style_scale();
} // namespace lazuli

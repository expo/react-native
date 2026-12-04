/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "NativeStyleValues.h"

#include <glog/logging.h>
#include <react/renderer/css/CSSColor.h>
#include <react/renderer/css/CSSValueParser.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace facebook::react::nativestyle {

namespace {

constexpr unsigned kMaxDepth = 32;

std::string_view trim(std::string_view value) {
  constexpr std::string_view spaces = " \t\r\n\f";
  auto start = value.find_first_not_of(spaces);
  if (start == std::string_view::npos) {
    return {};
  }
  return value.substr(start, value.find_last_not_of(spaces) - start + 1);
}

bool startsWithIgnoringCase(std::string_view text, std::string_view prefix) {
  if (text.size() < prefix.size()) {
    return false;
  }
  for (size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) {
      return false;
    }
  }
  return true;
}

// The span of the call `name(...)` at or after `from`, parentheses balanced
struct Call {
  size_t start;
  size_t open;
  size_t close;
};

std::optional<Call>
findCall(std::string_view text, std::string_view name, size_t from) {
  while (true) {
    auto start = text.find(name, from);
    if (start == std::string_view::npos) {
      return std::nullopt;
    }
    auto open = start + name.size();
    bool boundary = start == 0 ||
        !(std::isalnum(static_cast<unsigned char>(text[start - 1])) ||
          text[start - 1] == '-');
    if (!boundary || open >= text.size() || text[open] != '(') {
      from = start + 1;
      continue;
    }
    int depth = 0;
    for (size_t i = open; i < text.size(); ++i) {
      if (text[i] == '(') {
        ++depth;
      } else if (text[i] == ')') {
        if (--depth == 0) {
          return Call{start, open, i};
        }
      }
    }
    return std::nullopt;
  }
}

// Splits at top-level commas
std::vector<std::string_view> splitArguments(std::string_view text) {
  std::vector<std::string_view> parts;
  int depth = 0;
  size_t start = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '(') {
      ++depth;
    } else if (text[i] == ')') {
      --depth;
    } else if (text[i] == ',' && depth == 0) {
      parts.push_back(trim(text.substr(start, i - start)));
      start = i + 1;
    }
  }
  parts.push_back(trim(text.substr(start)));
  return parts;
}

std::optional<std::string> substituteRecursive(
    std::string_view expression,
    const ValueContext& context,
    unsigned depth);

// Replaces each `var(--name[, fallback])`
std::optional<std::string> substituteVars(
    std::string_view expression,
    const ValueContext& context,
    unsigned depth) {
  std::string result;
  size_t cursor = 0;
  while (true) {
    auto call = findCall(expression, "var", cursor);
    if (!call) {
      result.append(expression.substr(cursor));
      return result;
    }
    result.append(expression.substr(cursor, call->start - cursor));
    auto inside =
        expression.substr(call->open + 1, call->close - call->open - 1);
    auto comma = std::string_view::npos;
    int nesting = 0;
    for (size_t i = 0; i < inside.size(); ++i) {
      if (inside[i] == '(') {
        ++nesting;
      } else if (inside[i] == ')') {
        --nesting;
      } else if (inside[i] == ',' && nesting == 0) {
        comma = i;
        break;
      }
    }
    auto name = trim(inside.substr(0, comma));
    std::optional<std::string> value;
    if (context.lookup) {
      value = context.lookup(name);
    }
    if (!value && comma != std::string_view::npos) {
      value = substituteRecursive(inside.substr(comma + 1), context, depth + 1);
    }
    if (!value) {
      return std::nullopt;
    }
    result.append(trim(*value));
    cursor = call->close + 1;
  }
}

// Replaces each `light-dark(light, dark)` with the branch for the scheme
std::string substituteLightDark(std::string_view expression, bool dark) {
  std::string result{expression};
  while (auto call = findCall(result, "light-dark", 0)) {
    auto args = splitArguments(
        std::string_view{result}.substr(
            call->open + 1, call->close - call->open - 1));
    std::string picked{
        args.size() == 2 ? (dark ? args[1] : args[0]) : std::string_view{}};
    result.replace(call->start, call->close + 1 - call->start, picked);
  }
  return result;
}

std::optional<std::string> substituteRecursive(
    std::string_view expression,
    const ValueContext& context,
    unsigned depth) {
  if (depth > kMaxDepth) {
    return std::nullopt;
  }
  auto withVars = substituteVars(expression, context, depth);
  if (!withVars) {
    return std::nullopt;
  }
  if (withVars->find("light-dark(") == std::string::npos) {
    return withVars;
  }
  return substituteLightDark(*withVars, context.dark);
}

// --- Colors ---------------------------------------------------------------

struct Rgba {
  double r;
  double g;
  double b;
  double a;
};

using Triple = std::array<double, 3>;

double srgbToLinear(double c) {
  double magnitude = std::abs(c);
  double linear = magnitude <= 0.04045
      ? magnitude / 12.92
      : std::pow((magnitude + 0.055) / 1.055, 2.4);
  return c < 0 ? -linear : linear;
}

double linearToSrgb(double c) {
  double magnitude = std::abs(c);
  double gamma = magnitude <= 0.0031308
      ? magnitude * 12.92
      : 1.055 * std::pow(magnitude, 1 / 2.4) - 0.055;
  return c < 0 ? -gamma : gamma;
}

Triple multiply(const std::array<Triple, 3>& m, const Triple& v) {
  return {
      m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
      m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
      m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

// css-color-4 §18 sample code matrices
constexpr std::array<Triple, 3> kLinearSrgbToXyz65{{
    {0.41239079926595934, 0.357584339383878, 0.1804807884018343},
    {0.21263900587151027, 0.715168678767756, 0.07219231536073371},
    {0.01933081871559182, 0.11919477979462598, 0.9505321522496607},
}};
constexpr std::array<Triple, 3> kXyz65ToLinearSrgb{{
    {3.2409699419045226, -1.537383177570094, -0.4986107602930034},
    {-0.9692436362808796, 1.8759675015077202, 0.04155505740717559},
    {0.05563007969699366, -0.20397695888897652, 1.0569715142428786},
}};
constexpr std::array<Triple, 3> kXyz50ToXyz65{{
    {0.955473421488075, -0.02309845494876471, 0.06325924320057072},
    {-0.0283697093338637, 1.0099953980813041, 0.021041441191917323},
    {0.012314014864481998, -0.020507649298898964, 1.330365926242124},
}};
constexpr std::array<Triple, 3> kXyz65ToXyz50{{
    {1.0479297925449969, 0.022946870601609652, -0.05019226628920524},
    {0.02962780877005599, 0.9904344267538799, -0.017073799063418826},
    {-0.009243040646204504, 0.015055191490298152, 0.7518742814281371},
}};
constexpr std::array<Triple, 3> kOklabToLms{{
    {1, 0.3963377773761749, 0.2158037573099136},
    {1, -0.1055613458156586, -0.0638541728258133},
    {1, -0.0894841775298119, -1.2914855480194092},
}};
constexpr std::array<Triple, 3> kLmsToXyz65{{
    {1.2268798758459243, -0.5578149944602171, 0.2813910456659647},
    {-0.0405757452148008, 1.112286803280317, -0.0717110580655164},
    {-0.0763729366746601, -0.4214933324022432, 1.5869240198367816},
}};
constexpr std::array<Triple, 3> kXyz65ToLms{{
    {0.819022437996703, 0.3619062600528904, -0.1288737815209879},
    {0.0329836539323885, 0.9292868615863434, 0.0361446663506424},
    {0.0481771893596242, 0.2642395317527308, 0.6335478284694309},
}};
constexpr std::array<Triple, 3> kLmsToOklab{{
    {0.210454268309314, 0.7936177747023054, -0.0040720430116193},
    {1.9779985324311684, -2.4285922420485799, 0.450593709617411},
    {0.0259040424655478, 0.7827717124575296, -0.8086757549230774},
}};
constexpr Triple kD50{0.3457 / 0.3585, 1, (1 - 0.3457 - 0.3585) / 0.3585};

Triple toLinear(const Triple& rgb) {
  return {srgbToLinear(rgb[0]), srgbToLinear(rgb[1]), srgbToLinear(rgb[2])};
}

Triple toGamma(const Triple& rgb) {
  return {linearToSrgb(rgb[0]), linearToSrgb(rgb[1]), linearToSrgb(rgb[2])};
}

Triple labToXyz50(const Triple& lab) {
  constexpr double k = 24389.0 / 27;
  constexpr double e = 216.0 / 24389;
  double f1 = (lab[0] + 16) / 116;
  double f0 = lab[1] / 500 + f1;
  double f2 = f1 - lab[2] / 200;
  double x = std::pow(f0, 3) > e ? std::pow(f0, 3) : (116 * f0 - 16) / k;
  double y = lab[0] > k * e ? std::pow((lab[0] + 16) / 116, 3) : lab[0] / k;
  double z = std::pow(f2, 3) > e ? std::pow(f2, 3) : (116 * f2 - 16) / k;
  return {x * kD50[0], y * kD50[1], z * kD50[2]};
}

Triple xyz50ToLab(const Triple& xyz) {
  constexpr double k = 24389.0 / 27;
  constexpr double e = 216.0 / 24389;
  Triple f;
  for (size_t i = 0; i < 3; ++i) {
    double scaled = xyz[i] / kD50[i];
    f[i] = scaled > e ? std::cbrt(scaled) : (k * scaled + 16) / 116;
  }
  return {116 * f[1] - 16, 500 * (f[0] - f[1]), 200 * (f[1] - f[2])};
}

Triple oklabToSrgb(const Triple& lab) {
  auto lms = multiply(kOklabToLms, lab);
  for (auto& value : lms) {
    value = value * value * value;
  }
  return toGamma(multiply(kXyz65ToLinearSrgb, multiply(kLmsToXyz65, lms)));
}

Triple srgbToOklab(const Triple& rgb) {
  auto lms = multiply(kXyz65ToLms, multiply(kLinearSrgbToXyz65, toLinear(rgb)));
  for (auto& value : lms) {
    value = std::cbrt(value);
  }
  return multiply(kLmsToOklab, lms);
}

Triple polarToRect(const Triple& polar) {
  double radians = polar[2] * M_PI / 180;
  return {polar[0], polar[1] * std::cos(radians), polar[1] * std::sin(radians)};
}

Triple rectToPolar(const Triple& rect) {
  double chroma = std::sqrt(rect[1] * rect[1] + rect[2] * rect[2]);
  double hue = std::atan2(rect[2], rect[1]) * 180 / M_PI;
  if (hue < 0) {
    hue += 360;
  }
  return {rect[0], chroma, chroma < 1e-6 ? NAN : hue};
}

Triple rgbToHsl(const Triple& rgb) {
  double max = std::max({rgb[0], rgb[1], rgb[2]});
  double min = std::min({rgb[0], rgb[1], rgb[2]});
  double l = (max + min) / 2;
  double d = max - min;
  if (d == 0) {
    return {NAN, 0, l};
  }
  double s = (l == 0 || l == 1) ? 0 : (max - l) / std::min(l, 1 - l);
  double h;
  if (max == rgb[0]) {
    h = (rgb[1] - rgb[2]) / d + (rgb[1] < rgb[2] ? 6 : 0);
  } else if (max == rgb[1]) {
    h = (rgb[2] - rgb[0]) / d + 2;
  } else {
    h = (rgb[0] - rgb[1]) / d + 4;
  }
  return {h * 60, s, l};
}

Triple hslToRgb(const Triple& hsl) {
  double hue = std::isnan(hsl[0])
      ? 0
      : std::fmod(std::fmod(hsl[0], 360) + 360, 360) / 360;
  double s = hsl[1];
  double l = hsl[2];
  double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
  double p = 2 * l - q;
  auto channel = [&](double t) {
    if (t < 0) {
      t += 1;
    }
    if (t > 1) {
      t -= 1;
    }
    if (t < 1.0 / 6) {
      return p + (q - p) * 6 * t;
    }
    if (t < 0.5) {
      return q;
    }
    if (t < 2.0 / 3) {
      return p + (q - p) * (2.0 / 3 - t) * 6;
    }
    return p;
  };
  return {channel(hue + 1.0 / 3), channel(hue), channel(hue - 1.0 / 3)};
}

double clamp01(double value) {
  return std::clamp(value, 0.0, 1.0);
}

std::optional<Rgba> parseColor(std::string_view text);

std::optional<Rgba> parseWideColor(
    std::string_view name,
    std::string_view body) {
  auto slash = body.find('/');
  auto channelsText = trim(body.substr(0, slash));
  double alpha = 1;
  if (slash != std::string_view::npos) {
    auto alphaText = std::string{trim(body.substr(slash + 1))};
    alpha = std::strtod(alphaText.c_str(), nullptr);
    if (!alphaText.empty() && alphaText.back() == '%') {
      alpha /= 100;
    }
  }
  std::vector<std::string> parts;
  size_t start = 0;
  for (size_t i = 0; i <= channelsText.size(); ++i) {
    if (i == channelsText.size() || channelsText[i] == ' ') {
      if (i > start) {
        parts.emplace_back(channelsText.substr(start, i - start));
      }
      start = i + 1;
    }
  }
  if (parts.size() != 3) {
    return std::nullopt;
  }
  auto channel = [](const std::string& part, double percentScale) {
    if (part == "none") {
      return 0.0;
    }
    char* end = nullptr;
    double number = std::strtod(part.c_str(), &end);
    std::string_view unit{end};
    if (unit == "%") {
      return number / 100 * percentScale;
    }
    if (unit == "turn") {
      return number * 360;
    }
    if (unit == "rad") {
      return number * 180 / M_PI;
    }
    return number;
  };
  Triple rgb;
  if (name == "lab") {
    rgb = toGamma(multiply(
        kXyz65ToLinearSrgb,
        multiply(
            kXyz50ToXyz65,
            labToXyz50(
                {channel(parts[0], 100),
                 channel(parts[1], 125),
                 channel(parts[2], 125)}))));
  } else if (name == "lch") {
    rgb = toGamma(multiply(
        kXyz65ToLinearSrgb,
        multiply(
            kXyz50ToXyz65,
            labToXyz50(polarToRect(
                {channel(parts[0], 100),
                 channel(parts[1], 150),
                 channel(parts[2], 1)})))));
  } else if (name == "oklab") {
    rgb = oklabToSrgb(
        {channel(parts[0], 1), channel(parts[1], 0.4), channel(parts[2], 0.4)});
  } else if (name == "oklch") {
    rgb = oklabToSrgb(polarToRect(
        {channel(parts[0], 1), channel(parts[1], 0.4), channel(parts[2], 1)}));
  } else {
    return std::nullopt;
  }
  return Rgba{
      clamp01(rgb[0]), clamp01(rgb[1]), clamp01(rgb[2]), clamp01(alpha)};
}

// `color-mix()` (css-color-5 §2): premultiplied, with percentages that sum
// below 100% turning the shortfall into transparency
std::optional<Rgba> colorMix(std::string_view body) {
  auto args = splitArguments(body);
  if (args.size() != 3 || !startsWithIgnoringCase(args[0], "in ")) {
    return std::nullopt;
  }
  auto method = trim(args[0].substr(3));
  auto space = method.substr(0, method.find(' '));
  auto hueMethod = std::string_view{"shorter"};
  if (auto spaceEnd = method.find(' '); spaceEnd != std::string_view::npos) {
    auto rest = trim(method.substr(spaceEnd));
    hueMethod = rest.substr(0, rest.find(' '));
  }
  struct Argument {
    Rgba color;
    std::optional<double> percentage;
  };
  auto parseArgument = [](std::string_view text) -> std::optional<Argument> {
    auto value = trim(text);
    std::optional<double> percentage;
    if (!value.empty() && value.back() == '%') {
      auto space = value.rfind(' ');
      if (space != std::string_view::npos) {
        percentage =
            std::strtod(std::string{value.substr(space + 1)}.c_str(), nullptr);
        value = trim(value.substr(0, space));
      }
    }
    auto color = parseColor(value);
    if (!color) {
      return std::nullopt;
    }
    return Argument{*color, percentage};
  };
  auto first = parseArgument(args[1]);
  auto second = parseArgument(args[2]);
  if (!first || !second) {
    return std::nullopt;
  }
  double p1 = first->percentage.value_or(-1);
  double p2 = second->percentage.value_or(-1);
  if (p1 < 0 && p2 < 0) {
    p1 = p2 = 50;
  } else if (p1 < 0) {
    p1 = 100 - p2;
  } else if (p2 < 0) {
    p2 = 100 - p1;
  }
  double sum = p1 + p2;
  if (sum <= 0) {
    return std::nullopt;
  }
  double alphaMultiplier = sum < 100 ? sum / 100 : 1;
  double weight = p2 / sum;

  int hueIndex = -1;
  std::function<Triple(const Triple&)> to;
  std::function<Triple(const Triple&)> from;
  if (space == "srgb") {
    to = [](const Triple& rgb) { return rgb; };
    from = to;
  } else if (space == "srgb-linear") {
    to = toLinear;
    from = toGamma;
  } else if (space == "xyz" || space == "xyz-d65") {
    to = [](const Triple& rgb) {
      return multiply(kLinearSrgbToXyz65, toLinear(rgb));
    };
    from = [](const Triple& xyz) {
      return toGamma(multiply(kXyz65ToLinearSrgb, xyz));
    };
  } else if (space == "xyz-d50") {
    to = [](const Triple& rgb) {
      return multiply(
          kXyz65ToXyz50, multiply(kLinearSrgbToXyz65, toLinear(rgb)));
    };
    from = [](const Triple& xyz) {
      return toGamma(
          multiply(kXyz65ToLinearSrgb, multiply(kXyz50ToXyz65, xyz)));
    };
  } else if (space == "lab" || space == "lch") {
    bool polar = space == "lch";
    to = [polar](const Triple& rgb) {
      auto lab = xyz50ToLab(
          multiply(kXyz65ToXyz50, multiply(kLinearSrgbToXyz65, toLinear(rgb))));
      return polar ? rectToPolar(lab) : lab;
    };
    from = [polar](const Triple& value) {
      return toGamma(multiply(
          kXyz65ToLinearSrgb,
          multiply(
              kXyz50ToXyz65, labToXyz50(polar ? polarToRect(value) : value))));
    };
    hueIndex = polar ? 2 : -1;
  } else if (space == "oklab" || space == "oklch") {
    bool polar = space == "oklch";
    to = [polar](const Triple& rgb) {
      auto lab = srgbToOklab(rgb);
      return polar ? rectToPolar(lab) : lab;
    };
    from = [polar](const Triple& value) {
      return oklabToSrgb(polar ? polarToRect(value) : value);
    };
    hueIndex = polar ? 2 : -1;
  } else if (space == "hsl") {
    to = rgbToHsl;
    from = hslToRgb;
    hueIndex = 0;
  } else if (space == "hwb") {
    to = [](const Triple& rgb) {
      double white = std::min({rgb[0], rgb[1], rgb[2]});
      double black = 1 - std::max({rgb[0], rgb[1], rgb[2]});
      return Triple{rgbToHsl(rgb)[0], white, black};
    };
    from = [](const Triple& hwb) {
      if (hwb[1] + hwb[2] >= 1) {
        double gray = hwb[1] / (hwb[1] + hwb[2]);
        return Triple{gray, gray, gray};
      }
      auto rgb = hslToRgb({hwb[0], 1, 0.5});
      for (auto& c : rgb) {
        c = c * (1 - hwb[1] - hwb[2]) + hwb[1];
      }
      return rgb;
    };
    hueIndex = 0;
  } else {
    return std::nullopt;
  }

  auto a = to({first->color.r, first->color.g, first->color.b});
  auto b = to({second->color.r, second->color.g, second->color.b});
  if (hueIndex >= 0) {
    if (std::isnan(a[hueIndex])) {
      a[hueIndex] = std::isnan(b[hueIndex]) ? 0 : b[hueIndex];
    }
    if (std::isnan(b[hueIndex])) {
      b[hueIndex] = a[hueIndex];
    }
    double delta = b[hueIndex] - a[hueIndex];
    if (hueMethod == "shorter") {
      if (delta > 180) {
        a[hueIndex] += 360;
      } else if (delta < -180) {
        b[hueIndex] += 360;
      }
    } else if (hueMethod == "longer") {
      if (delta > 0 && delta < 180) {
        a[hueIndex] += 360;
      } else if (delta > -180 && delta <= 0) {
        b[hueIndex] += 360;
      }
    } else if (hueMethod == "increasing") {
      if (delta < 0) {
        b[hueIndex] += 360;
      }
    } else if (hueMethod == "decreasing") {
      if (delta > 0) {
        a[hueIndex] += 360;
      }
    }
  }
  double alpha = first->color.a * (1 - weight) + second->color.a * weight;
  Triple mixed;
  for (int i = 0; i < 3; ++i) {
    if (i == hueIndex) {
      mixed[i] = a[i] * (1 - weight) + b[i] * weight;
    } else {
      double premultiplied = a[i] * first->color.a * (1 - weight) +
          b[i] * second->color.a * weight;
      mixed[i] = alpha == 0 ? 0 : premultiplied / alpha;
    }
  }
  auto rgb = from(mixed);
  return Rgba{
      clamp01(rgb[0]),
      clamp01(rgb[1]),
      clamp01(rgb[2]),
      clamp01(alpha * alphaMultiplier)};
}

std::optional<Rgba> parseColor(std::string_view text) {
  auto value = trim(text);
  if (value.empty()) {
    return std::nullopt;
  }
  auto paren = value.find('(');
  if (paren != std::string_view::npos && value.back() == ')') {
    std::string name;
    for (char ch : value.substr(0, paren)) {
      name.push_back(
          static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    auto body = value.substr(paren + 1, value.size() - paren - 2);
    if (name == "color-mix") {
      return colorMix(body);
    }
    if (name == "lab" || name == "lch" || name == "oklab" || name == "oklch") {
      return parseWideColor(name, body);
    }
  }
  auto parsed = parseCSSProperty<CSSColor>(std::string{value});
  if (const auto* color = std::get_if<CSSColor>(&parsed)) {
    return Rgba{
        color->r / 255.0, color->g / 255.0, color->b / 255.0, color->a / 255.0};
  }
  return std::nullopt;
}

int32_t packColor(const Rgba& color) {
  auto channel = [](double value) {
    return static_cast<uint32_t>(std::lround(clamp01(value) * 255));
  };
  uint32_t argb = (channel(color.a) << 24) | (channel(color.r) << 16) |
      (channel(color.g) << 8) | channel(color.b);
  return std::bit_cast<int32_t>(argb);
}

std::string serializeColor(const Rgba& color) {
  auto channel = [](double value) {
    return std::to_string(std::lround(clamp01(value) * 255));
  };
  return "rgba(" + channel(color.r) + ", " + channel(color.g) + ", " +
      channel(color.b) + ", " + std::to_string(clamp01(color.a)) + ")";
}

// Folds the color functions React Native's parsers do not read inside a
// longer value (a shadow, a gradient)
std::string foldColorFunctions(std::string_view value) {
  std::string result{value};
  for (auto name : {"color-mix", "oklch", "oklab", "lch", "lab"}) {
    size_t cursor = 0;
    while (auto call = findCall(result, name, cursor)) {
      auto color = parseColor(
          std::string_view{result}.substr(
              call->start, call->close + 1 - call->start));
      if (!color) {
        cursor = call->close + 1;
        continue;
      }
      auto replacement = serializeColor(*color);
      result.replace(call->start, call->close + 1 - call->start, replacement);
      cursor = call->start + replacement.size();
    }
  }
  return result;
}

// --- Lengths and math -------------------------------------------------------

struct Term {
  double value;
  enum Kind { Number, Pixels, Percent, Deferred } kind;
};

struct MathParser {
  std::string_view source;
  size_t position{0};
  const ValueContext& context;
  struct Substitution {
    size_t start;
    size_t length;
    double pixels;
  };
  std::vector<Substitution> substitutions{};

  std::string lengthExpression() const {
    std::string result;
    size_t start = 0;
    for (const auto& substitution : substitutions) {
      result += source.substr(start, substitution.start - start);
      result += std::to_string(substitution.pixels) + "px";
      start = substitution.start + substitution.length;
    }
    result += source.substr(start);
    return result;
  }

  void skipSpace() {
    while (position < source.size() &&
           std::isspace(static_cast<unsigned char>(source[position]))) {
      ++position;
    }
  }

  std::optional<Term> sum() {
    auto left = product();
    while (left) {
      skipSpace();
      if (position >= source.size() ||
          (source[position] != '+' && source[position] != '-')) {
        break;
      }
      char op = source[position++];
      auto right = product();
      if (!right ||
          (right->kind == Term::Number) != (left->kind == Term::Number)) {
        return std::nullopt;
      }
      if (left->kind != right->kind) {
        left->kind = Term::Deferred;
      }
      left->value += op == '+' ? right->value : -right->value;
    }
    return left;
  }

  std::optional<Term> product() {
    auto left = term();
    while (left) {
      skipSpace();
      if (position >= source.size() ||
          (source[position] != '*' && source[position] != '/')) {
        break;
      }
      char op = source[position++];
      auto right = term();
      if (!right) {
        return std::nullopt;
      }
      if (op == '*') {
        if (left->kind != Term::Number && right->kind != Term::Number) {
          return std::nullopt;
        }
        left =
            Term{left->value * right->value, std::max(left->kind, right->kind)};
      } else {
        if (right->kind != Term::Number || right->value == 0) {
          return std::nullopt;
        }
        left->value /= right->value;
      }
    }
    return left;
  }

  std::optional<Term> term() {
    skipSpace();
    auto rest = source.substr(position);
    for (std::string_view fn : {"calc(", "min(", "max(", "clamp(", "("}) {
      if (startsWithIgnoringCase(rest, fn)) {
        position += fn.size();
        std::vector<Term> args;
        while (true) {
          auto arg = sum();
          if (!arg) {
            return std::nullopt;
          }
          args.push_back(*arg);
          skipSpace();
          if (position >= source.size()) {
            return std::nullopt;
          }
          char next = source[position++];
          if (next == ')') {
            break;
          }
          if (next != ',') {
            return std::nullopt;
          }
        }
        const bool mathFunction =
            fn == "min(" || fn == "max(" || fn == "clamp(";
        if ((!mathFunction && args.size() != 1) ||
            (fn == "clamp(" && args.size() != 3)) {
          return std::nullopt;
        }
        auto kind = args.front().kind;
        for (const auto& arg : args) {
          if ((arg.kind == Term::Number) != (kind == Term::Number)) {
            return std::nullopt;
          }
          if (arg.kind != kind) {
            kind = Term::Deferred;
          }
        }
        if (kind == Term::Deferred) {
          return Term{0, kind};
        }
        if (fn == "min(") {
          return *std::min_element(
              args.begin(), args.end(), [](auto& x, auto& y) {
                return x.value < y.value;
              });
        }
        if (fn == "max(") {
          return *std::max_element(
              args.begin(), args.end(), [](auto& x, auto& y) {
                return x.value < y.value;
              });
        }
        if (fn == "clamp(") {
          return Term{
              std::max(args[0].value, std::min(args[1].value, args[2].value)),
              kind};
        }
        return args.size() == 1 ? std::optional<Term>{args[0]} : std::nullopt;
      }
    }
    std::string number{rest};
    char* end = nullptr;
    double value = std::strtod(number.c_str(), &end);
    if (end == number.c_str()) {
      return std::nullopt;
    }
    size_t consumed = end - number.c_str();
    size_t unitLength = 0;
    while (consumed + unitLength < number.size() &&
           (std::isalpha(
                static_cast<unsigned char>(number[consumed + unitLength])) ||
            number[consumed + unitLength] == '%')) {
      ++unitLength;
    }
    auto unit = std::string_view{number}.substr(consumed, unitLength);
    auto length = lengthOf(value, unit);
    if (length && length->kind == Term::Pixels && unit != "px") {
      substitutions.push_back({position, consumed + unitLength, length->value});
    }
    position += consumed + unitLength;
    return length;
  }

  std::optional<Term> lengthOf(double value, std::string_view unit) const {
    if (unit.empty()) {
      return Term{value, Term::Number};
    }
    if (unit == "%") {
      return Term{value, Term::Percent};
    }
    if (unit == "px") {
      return Term{value, Term::Pixels};
    }
    if (unit == "rem") {
      return Term{value * 16, Term::Pixels};
    }
    if (unit == "em") {
      return Term{value * context.fontSize, Term::Pixels};
    }
    auto viewport = [&](char axis) {
      return axis == 'w' ? context.viewportWidth : context.viewportHeight;
    };
    if (unit.size() >= 2 && unit.size() <= 4) {
      auto base = unit.size() == 3 &&
              (unit[0] == 's' || unit[0] == 'l' || unit[0] == 'd')
          ? unit.substr(1)
          : unit;
      if (base == "vw" || base == "vh") {
        return Term{value * viewport(base[1]) / 100, Term::Pixels};
      }
      if (unit == "vmin") {
        return Term{
            value * std::min(context.viewportWidth, context.viewportHeight) /
                100,
            Term::Pixels};
      }
      if (unit == "vmax") {
        return Term{
            value * std::max(context.viewportWidth, context.viewportHeight) /
                100,
            Term::Pixels};
      }
    }
    if (unit.starts_with("cq")) {
      auto size = [&](bool blockAxis) {
        return context.containerSize ? context.containerSize(blockAxis)
                                     : viewport(blockAxis ? 'h' : 'w');
      };
      if (unit == "cqw" || unit == "cqi") {
        return Term{value * size(false) / 100, Term::Pixels};
      }
      if (unit == "cqh" || unit == "cqb") {
        return Term{value * size(true) / 100, Term::Pixels};
      }
      if (unit == "cqmin" || unit == "cqmax") {
        const auto width = size(false);
        const auto height = size(true);
        const auto dimension =
            unit == "cqmin" ? std::min(width, height) : std::max(width, height);
        return Term{value * dimension / 100, Term::Pixels};
      }
    }
    if (unit == "pt") {
      return Term{value * 4 / 3, Term::Pixels};
    }
    return std::nullopt;
  }
};

const std::unordered_set<std::string_view>& lengthProperties() {
  static const std::unordered_set<std::string_view> properties{
      "width",
      "height",
      "minWidth",
      "minHeight",
      "maxWidth",
      "maxHeight",
      "top",
      "right",
      "bottom",
      "left",
      "start",
      "end",
      "inset",
      "insetBlock",
      "insetInline",
      "insetInlineStart",
      "insetInlineEnd",
      "insetBlockStart",
      "insetBlockEnd",
      "margin",
      "marginTop",
      "marginRight",
      "marginBottom",
      "marginLeft",
      "marginBlock",
      "marginInline",
      "marginInlineStart",
      "marginInlineEnd",
      "marginBlockStart",
      "marginBlockEnd",
      "marginStart",
      "marginEnd",
      "marginHorizontal",
      "marginVertical",
      "padding",
      "paddingTop",
      "paddingRight",
      "paddingBottom",
      "paddingLeft",
      "paddingBlock",
      "paddingInline",
      "paddingInlineStart",
      "paddingInlineEnd",
      "paddingBlockStart",
      "paddingBlockEnd",
      "paddingStart",
      "paddingEnd",
      "paddingHorizontal",
      "paddingVertical",
      "gap",
      "rowGap",
      "columnGap",
      "flexBasis",
      "borderWidth",
      "borderTopWidth",
      "borderRightWidth",
      "borderBottomWidth",
      "borderLeftWidth",
      "borderStartWidth",
      "borderEndWidth",
      "borderBlockWidth",
      "borderInlineWidth",
      "borderInlineStartWidth",
      "borderInlineEndWidth",
      "borderBlockStartWidth",
      "borderBlockEndWidth",
      "borderRadius",
      "borderTopLeftRadius",
      "borderTopRightRadius",
      "borderBottomLeftRadius",
      "borderBottomRightRadius",
      "borderTopStartRadius",
      "borderTopEndRadius",
      "borderBottomStartRadius",
      "borderBottomEndRadius",
      "borderStartStartRadius",
      "borderStartEndRadius",
      "borderEndStartRadius",
      "borderEndEndRadius",
      "fontSize",
      "letterSpacing",
      "lineHeight",
      "outlineWidth",
      "outlineOffset"};
  return properties;
}

const std::unordered_set<std::string_view>& numberProperties() {
  static const std::unordered_set<std::string_view> properties{
      "opacity",
      "flex",
      "flexGrow",
      "flexShrink",
      "zIndex",
      "aspectRatio",
      "shadowOpacity",
      "shadowRadius",
      "elevation"};
  return properties;
}

bool isColorProperty(std::string_view property) {
  return property == "color" || property.ends_with("Color");
}

} // namespace

std::optional<std::string> substitute(
    std::string_view expression,
    const ValueContext& context) {
  return substituteRecursive(expression, context, 0);
}

std::optional<std::string> substituteVariables(
    std::string_view expression,
    const ValueContext& context) {
  return substituteVars(expression, context, 0);
}

bool needsResolution(std::string_view expression) {
  if (expression.find("var(") != std::string_view::npos ||
      expression.find("light-dark(") != std::string_view::npos ||
      expression == "currentcolor") {
    return true;
  }
  for (size_t i = 1; i + 1 < expression.size(); ++i) {
    if (std::isdigit(static_cast<unsigned char>(expression[i - 1])) &&
        ((expression[i] == 'e' && expression[i + 1] == 'm') ||
         (expression[i] == 'v' &&
          (expression[i + 1] == 'w' || expression[i + 1] == 'h' ||
           expression[i + 1] == 'm')) ||
         (expression[i] == 'c' && expression[i + 1] == 'q') ||
         ((expression[i] == 's' || expression[i] == 'l' ||
           expression[i] == 'd') &&
          expression[i + 1] == 'v'))) {
      return true;
    }
  }
  return false;
}

// Logs, once per value, a value a reference gave a property that takes one
static void warnOnce(std::string_view property, std::string_view value) {
  static std::mutex mutex;
  static std::unordered_set<std::string> warned;
  std::string key = std::string{property} + ": " + std::string{value};
  std::scoped_lock lock{mutex};
  if (warned.insert(key).second) {
    LOG(WARNING) << "StyleX: " << key
                 << " has several values, where React Native takes one; "
                    "use the longhand properties for each value";
  }
}

// A length keyword's value for `property`, as compile.js lowers it: null
// resets the prop
static std::optional<folly::dynamic> lengthKeyword(
    std::string_view property,
    std::string_view value) {
  if (value == "min-content") {
    return folly::dynamic{"fit-content"};
  }
  if (value == "normal") {
    if (property == "lineHeight" || property == "letterSpacing") {
      return folly::dynamic{nullptr};
    }
    if (property == "gap" || property.ends_with("Gap")) {
      return folly::dynamic{0};
    }
  }
  if (value == "none" && property.starts_with("max")) {
    return folly::dynamic{nullptr};
  }
  if (property == "fontSize") {
    static const std::unordered_map<std::string_view, double> sizes{
        {"xx-small", 9},
        {"x-small", 10},
        {"small", 13},
        {"medium", 16},
        {"large", 18},
        {"x-large", 24},
        {"xx-large", 32},
        {"xxx-large", 48}};
    if (auto found = sizes.find(value); found != sizes.end()) {
      return folly::dynamic{found->second};
    }
  }
  if (property.starts_with("border") && property.ends_with("Width")) {
    static const std::unordered_map<std::string_view, double> widths{
        {"thin", 1}, {"medium", 3}, {"thick", 5}};
    if (auto found = widths.find(value); found != widths.end()) {
      return folly::dynamic{found->second};
    }
  }
  return std::nullopt;
}

folly::dynamic convert(
    std::string_view property,
    std::string_view rawValue,
    const ValueContext& context) {
  auto value = trim(rawValue);
  if (value.empty()) {
    return nullptr;
  }
  if (isColorProperty(property)) {
    auto color = parseColor(value);
    if (!color) {
      return nullptr;
    }
    return packColor(*color);
  }
  if (lengthProperties().contains(property)) {
    if (value == "auto" || value == "max-content" || value == "fit-content" ||
        value == "stretch") {
      return std::string{value};
    }
    // The keywords the compiler lowers for a literal, so a reference to one
    // resolves as the literal would
    if (auto keyword = lengthKeyword(property, value)) {
      return *keyword;
    }
    MathParser parser{.source = value, .context = context};
    auto term = parser.sum();
    parser.skipSpace();
    if (!term || parser.position != value.size()) {
      // A shorthand that a reference gave several values: React Native takes
      // one, and the compiler expands literals only
      if (term && value.find(' ') != std::string_view::npos) {
        warnOnce(property, value);
      }
      return nullptr;
    }
    if (term->kind == Term::Deferred) {
      return property == "fontSize" || property == "lineHeight" ||
              property == "letterSpacing" || property.starts_with("outline") ||
              property.ends_with("Radius")
          ? folly::dynamic{nullptr}
          : folly::dynamic{parser.lengthExpression()};
    }
    // A unitless or percentage line height multiplies the font size
    if (property == "lineHeight" &&
        (term->kind == Term::Number || term->kind == Term::Percent)) {
      return term->value * (term->kind == Term::Percent ? 0.01 : 1) *
          context.fontSize;
    }
    if (term->kind == Term::Percent) {
      return std::to_string(term->value) + "%";
    }
    return term->value;
  }
  if (numberProperties().contains(property)) {
    MathParser parser{.source = value, .context = context};
    auto term = parser.sum();
    parser.skipSpace();
    // A number with more after it is not one: `flex: 1 0 auto` is invalid
    // here, not 1
    if (!term || parser.position != value.size()) {
      return nullptr;
    }
    if (term->kind == Term::Deferred) {
      return nullptr;
    }
    return term->kind == Term::Percent ? term->value / 100 : term->value;
  }
  return foldColorFunctions(value);
}

} // namespace facebook::react::nativestyle

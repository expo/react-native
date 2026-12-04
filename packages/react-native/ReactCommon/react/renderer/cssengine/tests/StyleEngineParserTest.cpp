/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <react/renderer/cssengine/StyleSheet.h>

namespace facebook::react::cssengine {

TEST(StyleEngineParserTest, recordsLayersAndSiblingSelectors) {
  auto sheet = parseStyleSheet(R"css(
    @layer base, overrides;
    @layer base {
      section > .item + .item { background-color: red; }
    }
    @layer overrides {
      .item[data-selected] { width: 30px; }
    }
  )css");

  ASSERT_EQ(sheet->rules.size(), 2);
  EXPECT_EQ(sheet->layerOrder, (std::vector<std::string>{"base", "overrides"}));
  EXPECT_EQ(sheet->rules[0].layer, "base");
  EXPECT_EQ(sheet->rules[1].layer, "overrides");
  EXPECT_TRUE(sheet->readsSiblings);
}

TEST(StyleEngineParserTest, recoversAfterAnUnknownAtRule) {
  auto sheet = parseStyleSheet(R"css(
    @unknown { .ignored { width: 100px; } }
    .item { height: 20px; }
  )css");

  ASSERT_EQ(sheet->rules.size(), 1);
  ASSERT_EQ(sheet->rules[0].declarations.size(), 1);
  EXPECT_EQ(sheet->rules[0].declarations[0].property, "height");
}

} // namespace facebook::react::cssengine

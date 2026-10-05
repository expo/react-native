/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#import <React/RCTConversions.h>
#import <React/RCTViewComponentView.h>
#import <XCTest/XCTest.h>
#import <react/renderer/components/root/RootComponentDescriptor.h>
#import <react/renderer/components/text/TextNodeShadowNode.h>
#import <react/renderer/components/view/ViewComponentDescriptor.h>
#import <react/renderer/components/view/ViewProps.h>
#import <react/renderer/components/view/ViewShadowNode.h>
#import <react/renderer/components/view/ViewState.h>
#import <react/renderer/element/ComponentBuilder.h>
#import <react/renderer/element/Element.h>
#import <react/renderer/element/testUtils.h>
#import <react/renderer/graphics/Color.h>

using namespace facebook::react;

static Props::Shared makeViewProps(bool removeClippedSubviews)
{
  auto props = std::make_shared<ViewProps>();
  props->removeClippedSubviews = removeClippedSubviews;
  return props;
}

@interface RCTViewComponentViewTests : XCTestCase
@end

@implementation RCTViewComponentViewTests

#pragma mark - removeClippedSubviews toggle

- (void)testToggleRemoveClippedSubviewsOffRemountsClippedChildren
{
  RCTViewComponentView *parent = [RCTViewComponentView new];
  UIView *child1 = [UIView new];
  child1.frame = CGRectMake(0, 0, 50, 50);
  UIView *child2 = [UIView new];
  child2.frame = CGRectMake(0, 200, 50, 50);
  UIView *child3 = [UIView new];
  child3.frame = CGRectMake(0, 400, 50, 50);

  // Mount children normally
  [parent mountChildComponentView:(id)child1 index:0];
  [parent mountChildComponentView:(id)child2 index:1];
  [parent mountChildComponentView:(id)child3 index:2];

  XCTAssertEqual(parent.subviews.count, 3u);

  // Toggle removeClippedSubviews ON via props
  auto propsOn = makeViewProps(true);
  [parent updateProps:propsOn oldProps:ViewShadowNode::defaultSharedProps()];

  // Simulate clipping: remove child2 and child3 from superview (as updateClippedSubviewsWithClipRect would)
  [child2 removeFromSuperview];
  [child3 removeFromSuperview];
  XCTAssertEqual(parent.subviews.count, 1u);
  XCTAssertNil(child2.superview);
  XCTAssertNil(child3.superview);

  // Toggle removeClippedSubviews OFF via props
  auto propsOff = makeViewProps(false);
  [parent updateProps:propsOff oldProps:propsOn];

  // All children should be re-mounted
  XCTAssertEqual(parent.subviews.count, 3u);
  XCTAssertEqual(child1.superview, parent);
  XCTAssertEqual(child2.superview, parent);
  XCTAssertEqual(child3.superview, parent);
}

- (void)testToggleRemoveClippedSubviewsOffPreservesOrder
{
  RCTViewComponentView *parent = [RCTViewComponentView new];
  UIView *child1 = [UIView new];
  child1.frame = CGRectMake(0, 0, 50, 50);
  UIView *child2 = [UIView new];
  child2.frame = CGRectMake(0, 100, 50, 50);
  UIView *child3 = [UIView new];
  child3.frame = CGRectMake(0, 200, 50, 50);

  [parent mountChildComponentView:(id)child1 index:0];
  [parent mountChildComponentView:(id)child2 index:1];
  [parent mountChildComponentView:(id)child3 index:2];

  // Toggle ON and clip child1 (first child)
  auto propsOn = makeViewProps(true);
  [parent updateProps:propsOn oldProps:ViewShadowNode::defaultSharedProps()];
  [child1 removeFromSuperview];
  XCTAssertEqual(parent.subviews.count, 2u);

  // Toggle OFF — all children re-mounted in correct order
  auto propsOff = makeViewProps(false);
  [parent updateProps:propsOff oldProps:propsOn];

  XCTAssertEqual(parent.subviews.count, 3u);
  XCTAssertEqual(parent.subviews[0], child1);
  XCTAssertEqual(parent.subviews[1], child2);
  XCTAssertEqual(parent.subviews[2], child3);
}

- (void)testToggleRemoveClippedSubviewsOffClearsReactSubviews
{
  RCTViewComponentView *parent = [RCTViewComponentView new];
  UIView *child1 = [UIView new];
  child1.frame = CGRectMake(0, 0, 50, 50);

  [parent mountChildComponentView:(id)child1 index:0];

  // Toggle ON
  auto propsOn = makeViewProps(true);
  [parent updateProps:propsOn oldProps:ViewShadowNode::defaultSharedProps()];

  // Toggle OFF
  auto propsOff = makeViewProps(false);
  [parent updateProps:propsOff oldProps:propsOn];

  // _reactSubviews should be cleared
  NSMutableArray *reactSubviews = [parent valueForKey:@"_reactSubviews"];
  XCTAssertEqual(reactSubviews.count, 0u);
}

- (void)testUnmountAfterToggleOffCleansUpReactSubviews
{
  RCTViewComponentView *parent = [RCTViewComponentView new];
  UIView *child1 = [UIView new];
  child1.frame = CGRectMake(0, 0, 50, 50);
  UIView *child2 = [UIView new];
  child2.frame = CGRectMake(0, 100, 50, 50);

  // Toggle ON first, then mount children
  auto propsOn = makeViewProps(true);
  [parent updateProps:propsOn oldProps:ViewShadowNode::defaultSharedProps()];
  [parent mountChildComponentView:(id)child1 index:0];
  [parent mountChildComponentView:(id)child2 index:1];

  // Toggle OFF — re-mounts children
  auto propsOff = makeViewProps(false);
  [parent updateProps:propsOff oldProps:propsOn];

  XCTAssertEqual(parent.subviews.count, 2u);

  // Unmount child2 — should succeed without assert failures
  [parent unmountChildComponentView:(id)child2 index:1];
  XCTAssertEqual(parent.subviews.count, 1u);
  XCTAssertNil(child2.superview);
}

- (void)testRemoveClippedSubviewsIsKeptOnRecycledView
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  [view updateProps:makeViewProps(true) oldProps:ViewShadowNode::defaultSharedProps()];
  [view prepareForRecycle];

  // Reused for another view with removeClippedSubviews. Like the mounting layer
  // does for an Insert, pass no old props: the view diffs against its own.
  [view updateProps:makeViewProps(true) oldProps:nullptr];

  UIView *child = [UIView new];
  child.frame = CGRectMake(0, 400, 50, 50);
  [view mountChildComponentView:(id)child index:0];

  // Clipping is on, so the child is tracked and left for the clipping pass to attach.
  XCTAssertNil(child.superview);
  NSMutableArray *reactSubviews = [view valueForKey:@"_reactSubviews"];
  XCTAssertEqual(reactSubviews.count, 1u);
}

#pragma mark - hitTest against non-invertible transforms (#50797)

- (void)testHitTestReturnsNilForZeroScaleYView
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);
  view.layer.transform = CATransform3DMakeScale(1, 0, 1);

  XCTAssertNil([view hitTest:CGPointMake(50, 50) withEvent:nil]);
}

- (void)testHitTestReturnsNilForZeroScaleXView
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);
  view.layer.transform = CATransform3DMakeScale(0, 1, 1);

  XCTAssertNil([view hitTest:CGPointMake(50, 50) withEvent:nil]);
}

- (void)testHitTestReturnsSelfForIdentityTransform
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);

  XCTAssertEqual([view hitTest:CGPointMake(50, 50) withEvent:nil], view);
}

- (void)testHitTestAfterScaleTransitionedToZeroReturnsNil
{
  // #50797 variant: a view scaled to 0.9 first and then to 0.0 should stop receiving hits.
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);

  view.layer.transform = CATransform3DMakeScale(1, 0.9, 1);
  XCTAssertEqual([view hitTest:CGPointMake(50, 50) withEvent:nil], view);

  view.layer.transform = CATransform3DMakeScale(1, 0, 1);
  XCTAssertNil([view hitTest:CGPointMake(50, 50) withEvent:nil]);
}

#pragma mark - non-finite transforms

static RCTViewComponentView *makeViewWithTransform(const Transform &transform)
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  auto props = std::make_shared<ViewProps>();
  props->transform = transform;
  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];
  return view;
}

- (void)testFiniteTransformIsApplied
{
  RCTViewComponentView *view = makeViewWithTransform(Transform::Translate(5, 10, 0));

  XCTAssertEqual(view.layer.transform.m41, 5.0);
  XCTAssertEqual(view.layer.transform.m42, 10.0);
}

- (void)testTransformWithNaNIsNotApplied
{
  RCTViewComponentView *view = makeViewWithTransform(Transform::Translate(NAN, 10, 0));

  XCTAssertTrue(CATransform3DIsIdentity(view.layer.transform));
}

- (void)testTransformWithInfinityIsNotApplied
{
  RCTViewComponentView *view = makeViewWithTransform(Transform::Scale(INFINITY, 1, 1));

  XCTAssertTrue(CATransform3DIsIdentity(view.layer.transform));
}

#pragma mark - Full Keyboard Access focusability

static RCTViewComponentView *makeViewWithRole(bool accessible, const std::string &accessibilityRole)
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  auto props = std::make_shared<ViewProps>();
  props->accessible = accessible;
  props->accessibilityRole = accessibilityRole;
  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];
  return view;
}

- (void)testInteractiveRolesWithoutUIKitTraitsAreKeyboardFocusable
{
  // These roles intentionally map to no interactive UIKit trait, because
  // VoiceOver conveys them through accessibilityValue. They must still be
  // reachable under Full Keyboard Access.
  for (const std::string &role : {"checkbox", "radio", "combobox", "dropdownlist", "menuitem", "spinbutton", "tab"}) {
    RCTViewComponentView *view = makeViewWithRole(true, role);
    XCTAssertTrue(view.canBecomeFocused, @"role '%s' should be keyboard focusable", role.c_str());
  }
}

- (void)testTraitBackedInteractiveRolesRemainKeyboardFocusable
{
  for (const std::string &role :
       {"button", "togglebutton", "link", "search", "keyboardkey", "adjustable", "imagebutton", "switch"}) {
    RCTViewComponentView *view = makeViewWithRole(true, role);
    XCTAssertTrue(view.canBecomeFocused, @"role '%s' should be keyboard focusable", role.c_str());
  }
}

- (void)testNonInteractiveRolesAreNotKeyboardFocusable
{
  for (const std::string &role : {"none", "text", "header", "image", "progressbar", "timer"}) {
    RCTViewComponentView *view = makeViewWithRole(true, role);
    XCTAssertFalse(view.canBecomeFocused, @"role '%s' should not be keyboard focusable", role.c_str());
  }
}

- (void)testNonAccessibleViewIsNotKeyboardFocusable
{
  // An interactive role on a view opted out of accessibility must stay
  // unreachable, otherwise the focus ring lands on an invisible element.
  RCTViewComponentView *view = makeViewWithRole(false, "button");
  XCTAssertFalse(view.canBecomeFocused);
}

- (void)testViewWithoutRoleIsNotKeyboardFocusable
{
  RCTViewComponentView *view = makeViewWithRole(true, "");
  XCTAssertFalse(view.canBecomeFocused);
}

#pragma mark - accessibilityValue for expanded state

static RCTViewComponentView *makeViewWithExpandedState(std::optional<bool> expanded)
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  auto props = std::make_shared<ViewProps>();
  props->accessible = true;
  props->accessibilityRole = "button";
  AccessibilityState accessibilityState;
  accessibilityState.expanded = expanded;
  props->accessibilityState = accessibilityState;
  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];
  return view;
}

- (void)testAccessibilityValueAnnouncesExpanded
{
  RCTViewComponentView *view = makeViewWithExpandedState(true);
  XCTAssertEqualObjects(view.accessibilityValue, @"expanded");
}

- (void)testAccessibilityValueAnnouncesCollapsed
{
  RCTViewComponentView *view = makeViewWithExpandedState(false);
  XCTAssertEqualObjects(view.accessibilityValue, @"collapsed");
}

- (void)testAccessibilityValueIsNilWithoutExpandedState
{
  RCTViewComponentView *view = makeViewWithExpandedState(std::nullopt);
  XCTAssertNil(view.accessibilityValue);
}

#pragma mark - accessibilityValue for a range

static RCTViewComponentView *makeViewWithValueRange(int min, int max, int now)
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  auto props = std::make_shared<ViewProps>();
  props->accessible = true;
  AccessibilityValue accessibilityValue;
  accessibilityValue.min = min;
  accessibilityValue.max = max;
  accessibilityValue.now = now;
  props->accessibilityValue = accessibilityValue;
  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];
  return view;
}

static NSString *percentString(double fraction)
{
  return [NSNumberFormatter localizedStringFromNumber:@(fraction) numberStyle:NSNumberFormatterPercentStyle];
}

- (void)testAccessibilityValueIsThePositionInTheRange
{
  XCTAssertEqualObjects(makeViewWithValueRange(0, 10, 5).accessibilityValue, percentString(0.5));
  XCTAssertEqualObjects(makeViewWithValueRange(10, 20, 15).accessibilityValue, percentString(0.5));
  XCTAssertEqualObjects(makeViewWithValueRange(10, 20, 10).accessibilityValue, percentString(0));
  XCTAssertEqualObjects(makeViewWithValueRange(-10, 10, 10).accessibilityValue, percentString(1));
}

- (void)testAccessibilityValueIsNilForAnEmptyRange
{
  XCTAssertNil(makeViewWithValueRange(5, 5, 5).accessibilityValue);
  XCTAssertNil(makeViewWithValueRange(20, 10, 15).accessibilityValue);
}

- (void)testAccessibilityValueIsNilOutsideTheRange
{
  XCTAssertNil(makeViewWithValueRange(0, 10, 15).accessibilityValue);
  XCTAssertNil(makeViewWithValueRange(10, 20, 5).accessibilityValue);
}

#pragma mark - outline style on square corners (#57841)

static RCTViewComponentView *makeViewWithOutlineStyle(OutlineStyle outlineStyle)
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);

  auto props = std::make_shared<ViewProps>();
  props->outlineWidth = 8;
  props->outlineColor = colorFromRGBA(255, 165, 0, 255);
  props->outlineStyle = outlineStyle;

  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];
  [view finalizeUpdates:RNComponentViewUpdateMaskProps];

  return view;
}

- (void)testSquareSolidOutlineUsesCoreAnimationBorder
{
  // Solid outlines keep the cheaper Core Animation path.
  RCTViewComponentView *view = makeViewWithOutlineStyle(OutlineStyle::Solid);
  CALayer *outlineLayer = [view valueForKey:@"_outlineLayer"];

  XCTAssertNotNil(outlineLayer);
  XCTAssertEqualWithAccuracy(outlineLayer.borderWidth, 8.0, 0.001);
  XCTAssertNil(outlineLayer.contents);
}

- (void)testSquareDottedAndDashedOutlinesAreDrawnWithCoreGraphics
{
  // A view without border radii used to take the Core Animation path, which can
  // only render solid contours, so `outlineStyle` was silently dropped.
  for (OutlineStyle outlineStyle : {OutlineStyle::Dotted, OutlineStyle::Dashed}) {
    RCTViewComponentView *view = makeViewWithOutlineStyle(outlineStyle);
    CALayer *outlineLayer = [view valueForKey:@"_outlineLayer"];

    XCTAssertNotNil(outlineLayer);
    XCTAssertEqualWithAccuracy(outlineLayer.borderWidth, 0.0, 0.001);
    XCTAssertNotNil(outlineLayer.contents);
  }
}

#pragma mark - box shadow paint order

- (void)testInsetBoxShadowIsBelowChildrenWithoutBorderLayer
{
  RCTViewComponentView *view = [RCTViewComponentView new];
  view.frame = CGRectMake(0, 0, 100, 100);

  // A view without borders draws with Core Animation and has no border layer.
  auto props = std::make_shared<ViewProps>();
  props->boxShadow = {BoxShadow{.spreadDistance = 8, .color = colorFromRGBA(0, 0, 0, 255), .inset = true}};
  [view updateProps:props oldProps:ViewShadowNode::defaultSharedProps()];

  UIView *child = [UIView new];
  [view addSubview:child];
  [view finalizeUpdates:RNComponentViewUpdateMaskProps];

  NSArray<CALayer *> *shadowLayers = [view valueForKey:@"_boxShadowLayers"];
  XCTAssertEqual(shadowLayers.count, 1u);
  XCTAssertNil([view valueForKey:@"_borderLayer"]);
  XCTAssertLessThan(shadowLayers.firstObject.zPosition, child.layer.zPosition);
}

#pragma mark - text children run geometry (paint & hit-test single source of truth)

// `containerFrame` is the one geometry both painting (-drawRect:) and hit-testing
// (-touchEventEmitterAtContainerPoint:) consume, read here via KVC (CGRect boxed
// into NSValue).
- (CGRect)implicitRunContainerFrameForView:(RCTViewComponentView *)view
{
  NSArray *runViews = [view valueForKey:@"_textRunViews"];
  XCTAssertEqual(runViews.count, 1u, @"expected exactly one anonymous text run");
  return [[runViews.firstObject valueForKey:@"containerFrame"] CGRectValue];
}

// Regression guard for the tapped-text-reposition bug: the anonymous run's
// paint/hit geometry must be a pure function of the run's own layout frame, never
// the owning view's content inset applied at update time.
//
// The original bug: -drawRect: drew at `run.frame - contentInset` (from layout
// metrics) while hit-testing used `run.frame` directly. On mount, `updateState:`
// runs before `updateLayoutMetrics:`, so the inset was still zero and paint looked
// correct; on the first relayout after a state change the inset became the padding
// and the drawn text jumped to the top-left. This drives the two updates in BOTH
// orders and asserts the geometry is identical and equals the run frame — i.e.
// relayout is idempotent and paint and touch share one coordinate space.
- (void)testAnonymousTextRunGeometryIsStableRegardlessOfUpdateOrder
{
  std::shared_ptr<RootShadowNode> rootShadowNode;
  std::shared_ptr<ViewShadowNode> viewShadowNode;

  auto element = Element<RootShadowNode>()
                     .reference(rootShadowNode)
                     .tag(1)
                     .props([] {
                       auto sharedProps = std::make_shared<RootProps>();
                       sharedProps->layoutConstraints = LayoutConstraints{
                           .minimumSize = {.width = 0, .height = 0}, .maximumSize = {.width = 500, .height = 500}};
                       sharedProps->yogaStyle.setDimension(yoga::Dimension::Width, yoga::StyleSizeLength::points(200));
                       sharedProps->yogaStyle.setDimension(yoga::Dimension::Height, yoga::StyleSizeLength::points(200));
                       return sharedProps;
                     })
                     .children({
                         Element<ViewShadowNode>()
                             .reference(viewShadowNode)
                             .props([] {
                               auto sharedProps = std::make_shared<ViewProps>();
                               auto &yogaStyle = sharedProps->yogaStyle;
                               // A padding inset is what the bug shifted the run by.
                               yogaStyle.setPadding(yoga::Edge::All, yoga::StyleLength::points(6));
                               yogaStyle.setDimension(yoga::Dimension::Width, yoga::StyleSizeLength::points(150));
                               yogaStyle.setDimension(yoga::Dimension::Height, yoga::StyleSizeLength::points(40));
                               return sharedProps;
                             })
                             .children({
                                 // A bare string child → an anonymous text-children run.
                                 Element<TextNodeShadowNode>().props([] {
                                   auto sharedProps = std::make_shared<TextNodeProps>("hello");
                                   return sharedProps;
                                 }),
                             }),
                     });

  ComponentBuilder builder = simpleComponentBuilder();
  builder.build(element);
  rootShadowNode->layoutIfNeeded();

  auto state = std::static_pointer_cast<const ViewShadowNode::ConcreteState>(viewShadowNode->getState());
  auto layoutMetrics = viewShadowNode->getLayoutMetrics();

  // Text children must be active: exactly one anonymous run, laid out inside the
  // padding (origin at the 6pt inset, not the border box).
  XCTAssertEqual(state->getData().textRuns.size(), 1u);
  CGRect runFrame = RCTCGRectFromRect(state->getData().textRuns[0].frame);
  XCTAssertEqualWithAccuracy(runFrame.origin.x, 6.0, 0.01);
  XCTAssertEqualWithAccuracy(runFrame.origin.y, 6.0, 0.01);

  // Order A: state, then layout metrics.
  RCTViewComponentView *viewA = [RCTViewComponentView new];
  [viewA updateProps:viewShadowNode->getProps() oldProps:nullptr];
  [viewA updateState:state oldState:nil];
  [viewA updateLayoutMetrics:layoutMetrics oldLayoutMetrics:LayoutMetrics{}];

  // Order B: layout metrics, then state — the ordering a relayout produces, which
  // is what exposed the bug.
  RCTViewComponentView *viewB = [RCTViewComponentView new];
  [viewB updateProps:viewShadowNode->getProps() oldProps:nullptr];
  [viewB updateLayoutMetrics:layoutMetrics oldLayoutMetrics:LayoutMetrics{}];
  [viewB updateState:state oldState:nil];

  CGRect frameA = [self implicitRunContainerFrameForView:viewA];
  CGRect frameB = [self implicitRunContainerFrameForView:viewB];

  XCTAssertTrue(
      CGRectEqualToRect(frameA, runFrame), @"paint geometry must equal the run frame regardless of update order");
  XCTAssertTrue(
      CGRectEqualToRect(frameB, runFrame), @"paint geometry must not depend on when layout metrics are applied");
  XCTAssertTrue(CGRectEqualToRect(frameA, frameB), @"update order must not change the run geometry");

  // The run is not an extra semantic stop: the owning view presents its leaves.
  // Bare text produces exactly one static-text leaf with the authored content.
  NSArray *runViews = [viewA valueForKey:@"_textRunViews"];
  XCTAssertEqual([runViews.firstObject accessibilityElements].count, 0u);
  NSArray<UIAccessibilityElement *> *elements = [viewA accessibilityElements];
  XCTAssertEqual(elements.count, 1u);
  XCTAssertEqualObjects(elements.firstObject.accessibilityLabel, @"hello");
  XCTAssertTrue(elements.firstObject.accessibilityTraits & UIAccessibilityTraitStaticText);
  XCTAssertEqual(elements.firstObject.accessibilityContainer, viewA);
  XCTAssertEqualObjects([runViews.firstObject accessibilityLabel], @"hello");
}

@end

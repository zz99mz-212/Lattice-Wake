#include <cstdlib>
#include <iostream>

#include "sim/integration/d4_vertical_slice.hpp"

namespace {

using latticewake::sim::integration::D4Environment;
using latticewake::sim::integration::D4Rejection;
using latticewake::sim::integration::D4State;

int failures = 0;

void expect(bool condition, const char *message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

void test_exact_return_vow_round_trip() {
  D4Environment environment(1);
  D4State state(1, environment);
  expect(environment.ready && state.ready,
         "the bounded D4 fixture admits both registered seams");
  expect(environment.seam.inverse_id == environment.return_vow.id &&
             environment.return_vow.inverse_id == environment.seam.id,
         "the Return Vow is mutually registered as the forward seam inverse");

  expect(latticewake::sim::integration::apply_ordinary_move(environment, state,
                                                             1) ==
             D4Rejection::None,
         "the sparse x1 edge reaches the forward seam source");
  const auto forward =
      latticewake::sim::integration::preview_transition(environment, state, 1);
  expect(forward.ready && forward.seam_id == environment.seam.id &&
             forward.destination_axes[3] != state.transit[0].position.axes[3],
         "the forward seam materially changes x4");
  expect(latticewake::sim::integration::commit_transition(environment, state,
                                                           forward, 1) ==
             D4Rejection::None &&
             latticewake::sim::integration::settle_transitions(environment, state,
                                                                 2) ==
                 D4Rejection::None,
         "the forward transit settles through the canonical seam path");

  const auto returning =
      latticewake::sim::integration::preview_transition(environment, state, 3);
  expect(returning.ready &&
             returning.seam_id == environment.return_vow.id &&
             latticewake::sim::integration::cancel_transition(environment, state,
                                                               returning),
         "the destination exposes an inert-preview Return Vow path");
  expect(latticewake::sim::integration::commit_transition(environment, state,
                                                           returning, 3) ==
             D4Rejection::None &&
             latticewake::sim::integration::settle_transitions(environment, state,
                                                                 4) ==
                 D4Rejection::None &&
             latticewake::sim::integration::has_completed_return_vow(environment,
                                                                        state),
         "the inverse transit settles and records bounded return evidence");
  expect(state.transit[0].position == environment.seam.source_surface,
         "the exact inverse restores the lawful forward source coordinate");
}

void test_x4_ablation_disables_the_seam() {
  D4Environment environment(1);
  D4State state(1, environment);
  expect(latticewake::sim::integration::apply_ordinary_move(environment, state,
                                                             1) ==
             D4Rejection::None,
         "the ablation fixture reaches the seam source before removing x4");
  environment.schema.dimension = 3;
  expect(!latticewake::sim::integration::preview_transition(environment, state, 1)
              .ready,
         "removing x4 invalidates the x1-x4 seam rather than relabeling it");
}

} // namespace

int main() {
  test_exact_return_vow_round_trip();
  test_x4_ablation_disables_the_seam();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

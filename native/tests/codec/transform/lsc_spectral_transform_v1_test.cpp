#include "codec/transform/lsc_spectral_transform_v1.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

namespace {

[[noreturn]] void check_failed(const char *expression, const char *file,
                               int line) {
  std::cerr << file << ':' << line << ": CHECK failed: " << expression << '\n';
  std::abort();
}

#define CHECK(expression)                                                      \
  do {                                                                         \
    if (!(expression)) {                                                       \
      check_failed(#expression, __FILE__, __LINE__);                           \
    }                                                                          \
  } while (false)

using latticewake::codec::mobius::ExecutionControlV1;
using latticewake::codec::mobius::OrientationV1;
using latticewake::codec::mobius::PhasePolicyV1;
using latticewake::codec::mobius::TopologyV1;
using latticewake::codec::mobius::TraversalAddressV1;
using latticewake::codec::mobius::TraversalShapeV1;
using latticewake::codec::transform::ComponentLayoutV1;
using latticewake::codec::transform::ErrorV1;
using latticewake::codec::transform::LimitsV1;
using latticewake::codec::transform::PlanV1;
using latticewake::codec::transform::QuantizationModeV1;
using latticewake::codec::transform::ReceiptV1;
using latticewake::codec::transform::decode_lossless_v1;
using latticewake::codec::transform::encode_lossless_v1;

void paired_row_law_matches_public_mobius_authority() {
  for (std::uint32_t height = 2; height <= 9; ++height) {
    for (std::uint32_t width = 1; width <= 7; ++width) {
      for (std::uint8_t channels = 1; channels <= 5; ++channels) {
        const TraversalShapeV1 shape{
            .topology = TopologyV1::Mobius,
            .width = width,
            .height = height,
            .channels = channels,
        };
        const std::uint64_t count =
            static_cast<std::uint64_t>(width) * height * channels;
        for (std::uint64_t index = 0; index < count; ++index) {
          TraversalAddressV1 address{};
          CHECK(latticewake::codec::mobius::traversal_address(
                    shape, index, address) ==
                latticewake::codec::mobius::ErrorV1::None);
          const std::uint64_t pixel = index / channels;
          const std::uint32_t order =
              static_cast<std::uint32_t>(pixel / width);
          const std::uint32_t pair = order / 2U;
          const std::uint32_t expected_row =
              (order & 1U) == 0U ? pair : height - 1U - pair;
          const auto expected_orientation =
              (order & 1U) == 0U ? OrientationV1::Normal
                                  : OrientationV1::Reflected;
          CHECK(address.v == expected_row);
          CHECK(address.orientation == expected_orientation);
          std::uint64_t restored = count;
          CHECK(latticewake::codec::mobius::traversal_index(
                    shape, address, restored) ==
                latticewake::codec::mobius::ErrorV1::None);
          CHECK(restored == index);
        }
      }
    }
  }
}

[[nodiscard]] std::size_t sample_count(const PlanV1 &plan) {
  return static_cast<std::size_t>(plan.width) * plan.height * plan.channels;
}

[[nodiscard]] std::vector<std::int32_t> make_signal(const PlanV1 &plan) {
  std::vector<std::int32_t> result(sample_count(plan));
  std::uint32_t state = UINT32_C(0x9e3779b9);
  for (std::size_t index = 0; index < result.size(); ++index) {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    const auto bounded = static_cast<std::int32_t>(state & UINT32_C(0xffff));
    result[index] = bounded - 32'768;
  }
  return result;
}

void exact_planar_and_mobius_round_trips() {
  for (const auto topology : {TopologyV1::Planar, TopologyV1::Mobius}) {
    PlanV1 plan{
        .topology = topology,
        .width = 7,
        .height = 5,
        .channels = 3,
        .signed_precision_bits = 17,
        .component_layout = ComponentLayoutV1::ScalarChannels,
        .phase_policy = PhasePolicyV1::PreserveComplex,
        .quantization_mode = QuantizationModeV1::LosslessExact,
        .quantization_step = 1,
        .declared_maximum_absolute_error = 0,
        .restart_interval_pixels = 11,
    };
    const auto original = make_signal(plan);
    std::vector<std::int32_t> encoded(original.size(), 91);
    std::vector<std::int32_t> decoded(original.size(), 92);
    std::vector<std::int32_t> scratch(original.size(), 93);
    ReceiptV1 encode_receipt{.sample_count = 71};
    ReceiptV1 decode_receipt{.sample_count = 72};

    CHECK(encode_lossless_v1(plan, {}, original, encoded, scratch, {},
                              encode_receipt) == ErrorV1::None);
    std::fill(scratch.begin(), scratch.end(), 94);
    CHECK(decode_lossless_v1(plan, {}, encoded, decoded, scratch, {},
                              decode_receipt) == ErrorV1::None);
    CHECK(decoded == original);
    CHECK(encode_receipt.coefficient_hash ==
           decode_receipt.coefficient_hash);
    CHECK(encode_receipt.sample_count == original.size());
    CHECK(encode_receipt.caller_scratch_bytes ==
           original.size() * sizeof(std::int32_t));
    CHECK(encode_receipt.work_units ==
           original.size() * 7U +
               static_cast<std::size_t>(plan.width) * plan.height);
    CHECK(encode_receipt.restart_count == 4);
    CHECK(encode_receipt.cancellation_polls ==
           static_cast<std::size_t>(plan.width) * plan.height + 1U);
  }
}

void spectral64_complex_phase_round_trip_and_orientation_effect() {
  PlanV1 plan{
      .topology = TopologyV1::Mobius,
      .width = 3,
      .height = 4,
      .channels = 64,
      .signed_precision_bits = 17,
      .component_layout = ComponentLayoutV1::ComplexInterleaved,
      .phase_policy = PhasePolicyV1::ConjugateOnTwist,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 3,
  };
  const auto original = make_signal(plan);
  std::vector<std::int32_t> conjugated(original.size());
  std::vector<std::int32_t> preserved(original.size());
  std::vector<std::int32_t> planar(original.size());
  std::vector<std::int32_t> decoded(original.size());
  std::vector<std::int32_t> scratch(original.size());
  ReceiptV1 conjugated_receipt{};
  ReceiptV1 preserved_receipt{};
  ReceiptV1 decoded_receipt{};

  CHECK(encode_lossless_v1(plan, {}, original, conjugated, scratch, {},
                            conjugated_receipt) == ErrorV1::None);
  std::fill(scratch.begin(), scratch.end(), 0);
  CHECK(decode_lossless_v1(plan, {}, conjugated, decoded, scratch, {},
                            decoded_receipt) == ErrorV1::None);
  CHECK(decoded == original);
  CHECK(conjugated_receipt.phase_policy == PhasePolicyV1::ConjugateOnTwist);

  plan.phase_policy = PhasePolicyV1::PreserveComplex;
  std::fill(scratch.begin(), scratch.end(), 0);
  CHECK(encode_lossless_v1(plan, {}, original, preserved, scratch, {},
                            preserved_receipt) == ErrorV1::None);
  CHECK(preserved != conjugated);
  CHECK(preserved_receipt.coefficient_hash !=
         conjugated_receipt.coefficient_hash);

  plan.topology = TopologyV1::Planar;
  std::fill(scratch.begin(), scratch.end(), 0);
  CHECK(encode_lossless_v1(plan, {}, original, planar, scratch, {},
                            preserved_receipt) == ErrorV1::None);
  CHECK(planar != preserved);
}

void precision_extremes_and_restart_locality_are_exact() {
  PlanV1 plan{
      .topology = TopologyV1::Mobius,
      .width = 4,
      .height = 2,
      .channels = 2,
      .signed_precision_bits = 29,
      .component_layout = ComponentLayoutV1::ComplexInterleaved,
      .phase_policy = PhasePolicyV1::ConjugateOnTwist,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 1,
  };
  constexpr std::int32_t maximum = (INT32_C(1) << 28U) - 1;
  std::vector<std::int32_t> original(sample_count(plan));
  for (std::size_t index = 0; index < original.size(); ++index) {
    original[index] = (index & 1U) == 0U ? maximum : -maximum;
  }
  std::vector<std::int32_t> encoded(original.size());
  std::vector<std::int32_t> decoded(original.size());
  std::vector<std::int32_t> scratch(original.size());
  ReceiptV1 receipt{};
  CHECK(encode_lossless_v1(plan, {}, original, encoded, scratch, {}, receipt) ==
         ErrorV1::None);
  CHECK(receipt.restart_count == 8);
  CHECK(decode_lossless_v1(plan, {}, encoded, decoded, scratch, {}, receipt) ==
         ErrorV1::None);
  CHECK(decoded == original);

  // Changing one coefficient in a one-pixel restart interval can affect only
  // its pixel; later pixels start from zero again.
  encoded[1] += 1;
  CHECK(decode_lossless_v1(plan, {}, encoded, decoded, scratch, {}, receipt) ==
         ErrorV1::None);
  CHECK(decoded[0] == original[0]);
  CHECK(decoded[1] == original[1] + 1);
  for (std::size_t index = plan.channels; index < decoded.size(); ++index) {
    CHECK(decoded[index] == original[index]);
  }
}

void exhaustive_small_complex_domain_is_reversible() {
  constexpr PlanV1 plan{
      .topology = TopologyV1::Mobius,
      .width = 2,
      .height = 2,
      .channels = 2,
      .signed_precision_bits = 2,
      .component_layout = ComponentLayoutV1::ComplexInterleaved,
      .phase_policy = PhasePolicyV1::ConjugateOnTwist,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 3,
  };
  std::array<std::int32_t, 8> original{};
  std::array<std::int32_t, 8> encoded{};
  std::array<std::int32_t, 8> decoded{};
  std::array<std::int32_t, 8> scratch{};
  ReceiptV1 encode_receipt{};
  ReceiptV1 decode_receipt{};
  constexpr std::uint32_t combinations = 6'561; // 3^8
  for (std::uint32_t tuple = 0; tuple < combinations; ++tuple) {
    std::uint32_t digits = tuple;
    for (auto &sample : original) {
      sample = static_cast<std::int32_t>(digits % 3U) - 1;
      digits /= 3U;
    }
    CHECK(encode_lossless_v1(plan, {}, original, encoded, scratch, {},
                              encode_receipt) == ErrorV1::None);
    CHECK(decode_lossless_v1(plan, {}, encoded, decoded, scratch, {},
                              decode_receipt) == ErrorV1::None);
    CHECK(decoded == original);
    CHECK(encode_receipt.coefficient_hash ==
           decode_receipt.coefficient_hash);
  }
}

void quantization_phase_and_resource_contracts_fail_closed() {
  PlanV1 plan{
      .topology = TopologyV1::Mobius,
      .width = 2,
      .height = 2,
      .channels = 2,
      .signed_precision_bits = 16,
      .component_layout = ComponentLayoutV1::ComplexInterleaved,
      .phase_policy = PhasePolicyV1::ConjugateOnTwist,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 2,
  };
  const auto original = make_signal(plan);
  std::vector<std::int32_t> output(original.size(), 701);
  std::vector<std::int32_t> scratch(original.size(), 702);
  const auto output_sentinel = output;
  ReceiptV1 receipt{.sample_count = 703, .coefficient_hash = 704};
  const ReceiptV1 receipt_sentinel = receipt;

  plan.quantization_mode = QuantizationModeV1::NearLosslessBounded;
  plan.quantization_step = 3;
  plan.declared_maximum_absolute_error = 1;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::UnsupportedQuantization);
  CHECK(output == output_sentinel);
  CHECK(receipt.sample_count == receipt_sentinel.sample_count);
  CHECK(receipt.coefficient_hash == receipt_sentinel.coefficient_hash);

  plan.quantization_mode = QuantizationModeV1::LosslessExact;
  plan.quantization_step = 1;
  plan.declared_maximum_absolute_error = 0;
  plan.phase_policy = PhasePolicyV1::DeclaredRotation;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::InvalidPhasePolicy);
  plan.phase_policy = PhasePolicyV1::ConjugateOnTwist;
  plan.channels = 3;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::InvalidComponentLayout);
  plan.channels = 2;

  plan.signed_precision_bits = 30;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::InvalidPrecision);
  plan.signed_precision_bits = 16;
  plan.restart_interval_pixels = 0;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::InvalidRestartInterval);
  plan.restart_interval_pixels = 2;
  plan.topology = static_cast<TopologyV1>(255);
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::UnsupportedTopology);
  plan.topology = TopologyV1::Mobius;

  LimitsV1 limits{};
  limits.maximum_samples = original.size() - 1U;
  CHECK(encode_lossless_v1(plan, limits, original, output, scratch, {},
                            receipt) == ErrorV1::LimitExceeded);
  limits = {};
  limits.maximum_scratch_bytes = original.size() * sizeof(std::int32_t) - 1U;
  CHECK(encode_lossless_v1(plan, limits, original, output, scratch, {},
                            receipt) == ErrorV1::LimitExceeded);
  limits = {};
  limits.maximum_work_units = 1;
  CHECK(encode_lossless_v1(plan, limits, original, output, scratch, {},
                            receipt) == ErrorV1::LimitExceeded);
  CHECK(output == output_sentinel);
}

void hostile_samples_coefficients_aliases_and_cancellation_are_atomic() {
  PlanV1 plan{
      .topology = TopologyV1::Mobius,
      .width = 3,
      .height = 2,
      .channels = 2,
      .signed_precision_bits = 16,
      .component_layout = ComponentLayoutV1::ComplexInterleaved,
      .phase_policy = PhasePolicyV1::ConjugateOnTwist,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 3,
  };
  auto original = make_signal(plan);
  std::vector<std::int32_t> output(original.size(), 801);
  std::vector<std::int32_t> scratch(original.size(), 802);
  const auto output_sentinel = output;
  ReceiptV1 receipt{.sample_count = 803, .coefficient_hash = 804};

  original[0] = 32'768;
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, {}, receipt) ==
         ErrorV1::InvalidSample);
  CHECK(output == output_sentinel);
  CHECK(receipt.sample_count == 803);
  original[0] = 0;

  CHECK(encode_lossless_v1(plan, {}, original, output, output, {}, receipt) ==
         ErrorV1::AliasedBuffer);
  CHECK(output == output_sentinel);
  CHECK(encode_lossless_v1(plan, {}, original,
                            std::span<std::int32_t>(output).first(3), scratch,
                            {}, receipt) == ErrorV1::InvalidBuffer);

  std::atomic_bool cancelled{true};
  ExecutionControlV1 control{.cancelled = &cancelled};
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, control,
                            receipt) == ErrorV1::Cancelled);
  CHECK(output == output_sentinel);
  CHECK(receipt.coefficient_hash == 804);

  control = ExecutionControlV1{
      .cancelled = nullptr,
      .has_deadline = true,
      .deadline = std::chrono::steady_clock::now() -
                  std::chrono::milliseconds(1),
  };
  CHECK(encode_lossless_v1(plan, {}, original, output, scratch, control,
                            receipt) == ErrorV1::DeadlineExceeded);
  CHECK(output == output_sentinel);

  // A reset prediction plus the largest residual must fail before publication.
  std::vector<std::int32_t> hostile(original.size(), 0);
  hostile[0] = std::numeric_limits<std::int32_t>::max();
  CHECK(decode_lossless_v1(plan, {}, hostile, output, scratch, {}, receipt) ==
         ErrorV1::InvalidCoefficient);
  CHECK(output == output_sentinel);
  CHECK(receipt.sample_count == 803);
}

void in_flight_cancellation_leaves_publication_unchanged() {
  constexpr PlanV1 plan{
      .topology = TopologyV1::Planar,
      .width = 4'096,
      .height = 2'048,
      .channels = 1,
      .signed_precision_bits = 16,
      .component_layout = ComponentLayoutV1::ScalarChannels,
      .phase_policy = PhasePolicyV1::PreserveComplex,
      .quantization_mode = QuantizationModeV1::LosslessExact,
      .quantization_step = 1,
      .declared_maximum_absolute_error = 0,
      .restart_interval_pixels = 256,
  };
  std::vector<std::int32_t> original(sample_count(plan), 0);
  std::vector<std::int32_t> output(original.size(), 911);
  std::vector<std::int32_t> scratch(original.size(), 912);
  const auto output_sentinel = output;
  ReceiptV1 receipt{.sample_count = 913, .coefficient_hash = 914};
  std::atomic_bool cancelled{false};
  ErrorV1 result = ErrorV1::None;
  std::thread worker([&] {
    result = encode_lossless_v1(plan, {}, original, output, scratch,
                                ExecutionControlV1{.cancelled = &cancelled},
                                receipt);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(2));
  cancelled.store(true, std::memory_order_relaxed);
  worker.join();
  CHECK(result == ErrorV1::Cancelled);
  CHECK(output == output_sentinel);
  CHECK(receipt.sample_count == 913);
  CHECK(receipt.coefficient_hash == 914);
  CHECK(std::find(scratch.begin(), scratch.end(), 912) != scratch.end());
  CHECK(std::find(scratch.begin(), scratch.end(), 0) != scratch.end());
}

} // namespace

int main() {
  paired_row_law_matches_public_mobius_authority();
  exact_planar_and_mobius_round_trips();
  spectral64_complex_phase_round_trip_and_orientation_effect();
  precision_extremes_and_restart_locality_are_exact();
  exhaustive_small_complex_domain_is_reversible();
  quantization_phase_and_resource_contracts_fail_closed();
  hostile_samples_coefficients_aliases_and_cancellation_are_atomic();
  in_flight_cancellation_leaves_publication_unchanged();
  std::cout << "lsc_spectral_transform_v1_test: ok\n";
  return 0;
}

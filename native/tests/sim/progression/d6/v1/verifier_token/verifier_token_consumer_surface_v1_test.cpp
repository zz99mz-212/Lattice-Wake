// This translation unit intentionally includes only the production consumer
// header. It is the external-negative for an ordinary native consumer.
#include "sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.hpp"

template <typename T>
concept HasPublicMintV1 = requires { &T::register_from_composition_v1; };

template <typename T>
concept HasCallerControlledTickV1 = requires(T value) { value.current_tick; };

template <typename T>
concept IsCompleteV1 = requires { sizeof(T); };

namespace token = latticewake::sim::progression::d6::v1::verifier_token;

static_assert(!HasPublicMintV1<token::VerifierTokenRegistryV1>);
static_assert(!HasCallerControlledTickV1<token::VerifierTokenObservationV1>);
static_assert(!IsCompleteV1<token::VerifierTokenRegistrationV1>);

int main() { return 0; }

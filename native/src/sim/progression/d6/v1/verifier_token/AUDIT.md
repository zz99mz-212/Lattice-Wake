# D6 verifier-token registry v1 audit

## Scope and evidence level

This audit covers only the proposal-stage registry, composition header, and
hostile tests in this directory. It is focused-correctness evidence, not proof
of a live D6 ABI, persistence/replay integration, device journey, or
cryptographic authentication.

## Checked properties

| Property | Evidence |
| --- | --- |
| Consumer surface has no public mint route or caller tick | Consumer-only negative compile; public-header concepts |
| Registration is confined to the private composition-owner seam | Header access review; hostile test uses its explicitly named test-only friend |
| Tick comes from trusted native provider, not observation | Observation has no tick member; trusted-tick tests |
| Provider failure/backward sample fail closed | Trusted-tick failure/monotonicity test |
| Expiry cannot be resurrected by later rollback | Expired generation retires, then rollback/verify/release negatives |
| Every identity and nested-attestation field is bound | 33-row table-driven one-field mutation test, each bytewise output-atomic before provider dispatch |
| Invalid observation / authority id/head/digest/version / rejected receipt fail closed | Hostile invalid-observation and callback-fault tests |
| Handle generation, capacity, output atomicity | Invalid-handle, reuse, capacity, failed-registration, and bytewise receipt tests |
| Callback/provider lifetime and reentry | Blocking provider/verifier concurrent `Busy`/release tests and provider/verifier callback-fence tests |
| Composition lifecycle | Noncopyable private root permits one active token, rejects a second, and explicitly retires once |
| No per-token heap allocation | Fixed aligned slot storage plus strict/ASan/UBSan run |

## Exact local commands

```text
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I native/src -I native/include -c native/src/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.cpp -o /tmp/verifier_token.o
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I native/src -I native/include -c native/tests/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1_test.cpp -o /tmp/verifier_token_test.o
g++ -std=c++20 -pthread /tmp/verifier_token.o /tmp/verifier_token_test.o -L /tmp/latticewake-current-d6 -larena_simulation -Wl,-rpath,/tmp/latticewake-current-d6 -o /tmp/verifier_token_test && /tmp/verifier_token_test
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -I native/src -I native/include -c native/src/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.cpp -o /tmp/verifier_token_asan.o
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -I native/src -I native/include -c native/tests/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1_test.cpp -o /tmp/verifier_token_test_asan.o
g++ -std=c++20 -fsanitize=address,undefined -pthread /tmp/verifier_token_asan.o /tmp/verifier_token_test_asan.o -L /tmp/latticewake-current-d6 -larena_simulation -Wl,-rpath,/tmp/latticewake-current-d6 -o /tmp/verifier_token_test_asan && ASAN_OPTIONS=detect_leaks=1 /tmp/verifier_token_test_asan
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I native/src -I native/include -c native/src/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.cpp -o /tmp/verifier_token_clang.o
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I native/src -I native/include -c native/tests/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1_test.cpp -o /tmp/verifier_token_test_clang.o
clang++ -std=c++20 -pthread /tmp/verifier_token_clang.o /tmp/verifier_token_test_clang.o -L /tmp/latticewake-current-d6 -larena_simulation -Wl,-rpath,/tmp/latticewake-current-d6 -o /tmp/verifier_token_test_clang && /tmp/verifier_token_test_clang
```

All listed runs passed locally. The linked library is the current temporary
native build; this unit remains deliberately unregistered in repository CMake.

## Rollback

Remove this isolated directory and its matching tests. It has no registered
production target, public ABI, managed consumer, save/replay wire consumer, or
runtime feature to unwind.

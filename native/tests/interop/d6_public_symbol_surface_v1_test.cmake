if(NOT DEFINED LIB OR NOT EXISTS "${LIB}")
  message(FATAL_ERROR "D6 public symbol test requires an existing shared library")
endif()
if(NOT DEFINED NM OR NM STREQUAL "")
  message(FATAL_ERROR "D6 public symbol test requires CMAKE_NM")
endif()
if(NOT DEFINED READELF OR READELF STREQUAL "")
  message(FATAL_ERROR "D6 public symbol test requires CMAKE_READELF")
endif()

execute_process(
  COMMAND "${NM}" -D --defined-only -C "${LIB}"
  RESULT_VARIABLE nm_result
  OUTPUT_VARIABLE symbols
  ERROR_VARIABLE nm_error)
if(NOT nm_result EQUAL 0)
  message(FATAL_ERROR "nm failed: ${nm_error}")
endif()

execute_process(
  COMMAND "${READELF}" --dyn-syms --wide "${LIB}"
  RESULT_VARIABLE readelf_result
  OUTPUT_VARIABLE elf_symbols
  ERROR_VARIABLE readelf_error)
if(NOT readelf_result EQUAL 0)
  message(FATAL_ERROR "readelf failed: ${readelf_error}")
endif()

# The shared ABI exposes precisely these six D6 campaign operations and six
# independently versioned D6 AtomicStore operations.  Any additional C name
# containing `d6` would expand the public compatibility contract.
set(expected
  arena_d6_atomic_store_get_capabilities_v1
  arena_d6_atomic_store_open_v1
  arena_d6_atomic_store_destroy_v1
  arena_d6_atomic_store_persist_v1
  arena_d6_atomic_store_recover_v1
  arena_d6_atomic_store_copy_current_v1
  arena_simulation_get_d6_capabilities_v1
  arena_simulation_cut_over_to_d6_v1
  arena_simulation_copy_d6_semantic_v1
  arena_simulation_submit_d6_intent_v1
  arena_simulation_export_d6_wire_v1
  arena_simulation_import_d6_wire_v1)
foreach(symbol IN LISTS expected)
  if(NOT symbols MATCHES "[ \t]${symbol}([\r\n]|$)")
    message(FATAL_ERROR "missing intended public D6 symbol: ${symbol}")
  endif()
  if(NOT elf_symbols MATCHES "[ \t]${symbol}([ @\r\n]|$)")
    message(FATAL_ERROR "readelf did not find intended public D6 symbol: ${symbol}")
  endif()
endforeach()

set(d6_public_pattern
  "arena_(d6_atomic_store_[A-Za-z0-9_]*|simulation_[A-Za-z0-9_]*d6[A-Za-z0-9_]*)")
string(REGEX MATCHALL "${d6_public_pattern}" public_d6 "${symbols}")
list(REMOVE_DUPLICATES public_d6)
list(SORT public_d6)
list(SORT expected)
if(NOT public_d6 STREQUAL expected)
  message(FATAL_ERROR "unexpected public D6 C symbol set: ${public_d6}")
endif()

string(REGEX MATCHALL "${d6_public_pattern}" elf_public_d6 "${elf_symbols}")
list(REMOVE_DUPLICATES elf_public_d6)
list(SORT elf_public_d6)
if(NOT elf_public_d6 STREQUAL expected)
  message(FATAL_ERROR "readelf found unexpected public D6 C symbol set: ${elf_public_d6}")
endif()

set(forbidden
  "D6CampaignState::submit"
  "D6CampaignState::cut_over"
  "D6CampaignState::import_persistence_image"
  "HighDimensionSessionAuthority::submit"
  "HighDimensionSessionAuthority::activate"
  "Simulation::submit_d6_intent"
  "Simulation::cut_over_to_d6"
  "Simulation::import_d6_campaign_state"
  "product_trust::cut_over_to_d6_product_trust_v1"
  "product_trust::import_d6_product_trust_v1"
  "VerifierTokenRegistryV1"
  "D6AtomicStoreV1::D6AtomicStoreV1"
  "D6WireArtifactVerifierV1::D6WireArtifactVerifierV1")
foreach(symbol IN LISTS forbidden)
  string(FIND "${symbols}" "${symbol}" found)
  if(NOT found EQUAL -1)
    message(FATAL_ERROR "raw D6 authority symbol escaped the shared boundary: ${symbol}")
  endif()
  string(FIND "${elf_symbols}" "${symbol}" elf_found)
  if(NOT elf_found EQUAL -1)
    message(FATAL_ERROR "readelf found raw D6 authority symbol: ${symbol}")
  endif()
endforeach()

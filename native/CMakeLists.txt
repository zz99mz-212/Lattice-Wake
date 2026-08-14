cmake_minimum_required(VERSION 3.25)

project(latticewake_native LANGUAGES C CXX)

option(LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS
  "Build and register tests that require a real Vulkan device" OFF)

include(CTest)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

function(latticewake_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive-)
  else()
    target_compile_options(${target} PRIVATE
      $<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic;-Werror>
      $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wsign-conversion;-Werror>)
  endif()
endfunction()

add_library(latticewake_mixed_resident_contract STATIC
  src/sim/state/mixed_resident/d4_resident_binding_v2.cpp
  src/sim/state/mixed_resident/mixed_resident_state_v1.cpp
  src/sim/tick/mixed_resident/mixed_resident_tick_v1.cpp)
target_include_directories(latticewake_mixed_resident_contract PUBLIC src)
latticewake_warnings(latticewake_mixed_resident_contract)

add_library(latticewake_sim STATIC
  src/sim/actors/actor.cpp
  src/sim/actors/canonical_encoding.cpp
  src/sim/checkpoint/canonical_state.cpp
  src/sim/combat/combat.cpp
  src/sim/combat/canonical_encoding.cpp
  src/sim/hash/canonical_hash.cpp
  src/sim/integration/d4_vertical_slice.cpp
  src/sim/progression/d4_completion_attestation.cpp
  src/sim/progression/d4_to_d5_cutover.cpp
  src/sim/progression/d5_continuity.cpp
  src/sim/progression/d5_consequence_state.cpp
  src/sim/progression/d5_deception_state.cpp
  src/sim/progression/d5_session_authority.cpp
  src/sim/progression/d6/v1/d6_campaign_state_v1.cpp
  src/sim/progression/d6/v1/d6_progression_adapter_v1.cpp
  src/sim/progression/d5_completion_provenance_v1.cpp
  src/sim/progression/high_dimensions/high_dimension_session_authority.cpp
  src/sim/random/prng.cpp
  src/sim/tick/simulation.cpp)
target_include_directories(latticewake_sim PUBLIC src)
target_link_libraries(latticewake_sim PUBLIC latticewake_mixed_resident_contract)
latticewake_warnings(latticewake_sim)

add_library(latticewake_embodiment STATIC
  src/sim/actors/embodiment/embodiment_v1.cpp
  src/actors/generation/embodiment/embodiment_generator_v1.cpp
  src/actors/generation/embodiment/embodiment_generator_v2.cpp)
target_include_directories(latticewake_embodiment PUBLIC src)
latticewake_warnings(latticewake_embodiment)

add_library(latticewake_enemy_roster STATIC
  src/sim/encounter/generation/enemy_roster_v1.cpp)
target_include_directories(latticewake_enemy_roster PUBLIC src)
target_link_libraries(latticewake_enemy_roster PUBLIC latticewake_embodiment)
latticewake_warnings(latticewake_enemy_roster)

add_library(latticewake_population STATIC
  src/actors/population/population_lifecycle_v1.cpp
  src/sim/actors/lifecycle/lifecycle_v1.cpp)
target_include_directories(latticewake_population PUBLIC src)
target_link_libraries(latticewake_population PUBLIC latticewake_enemy_roster)
latticewake_warnings(latticewake_population)

add_library(latticewake_d4_population_admission STATIC
  src/sim/actors/population/d4_population_admission_v1.cpp)
target_include_directories(latticewake_d4_population_admission PUBLIC src)
target_link_libraries(latticewake_d4_population_admission
  PUBLIC latticewake_population latticewake_sim)
latticewake_warnings(latticewake_d4_population_admission)

add_library(latticewake_d4_mixed_encounter STATIC
  src/sim/actors/embodiment/d4_embodiment_admission_v1.cpp
  src/sim/actors/population/d4_population_admission_v2.cpp
  src/sim/encounter/generation/d4_mixed_encounter_v1.cpp)
target_include_directories(latticewake_d4_mixed_encounter PUBLIC src)
target_link_libraries(latticewake_d4_mixed_encounter
  PUBLIC latticewake_embodiment)
latticewake_warnings(latticewake_d4_mixed_encounter)

add_library(latticewake_d4_mixed_runtime_admission STATIC
  src/sim/encounter/runtime/d4_mixed_encounter_admission_v1.cpp)
target_include_directories(latticewake_d4_mixed_runtime_admission PUBLIC src)
target_link_libraries(latticewake_d4_mixed_runtime_admission
  PUBLIC latticewake_d4_mixed_encounter
  PRIVATE latticewake_sim)
latticewake_warnings(latticewake_d4_mixed_runtime_admission)

add_library(latticewake_d4_mixed_runtime_scheduler STATIC
  src/sim/encounter/runtime/d4_mixed_encounter_scheduler_v1.cpp)
target_include_directories(latticewake_d4_mixed_runtime_scheduler PUBLIC src)
target_link_libraries(latticewake_d4_mixed_runtime_scheduler
  PUBLIC latticewake_d4_mixed_runtime_admission)
latticewake_warnings(latticewake_d4_mixed_runtime_scheduler)

add_library(latticewake_universe STATIC
  src/universe/coordinate.cpp
  src/universe/climate/climate_manifest.cpp
  src/universe/plane_catalog.cpp
  src/universe/progression/d5_fixture.cpp
  src/universe/progression/high_dimensions/high_dimension_fixtures.cpp
  src/universe/progression/high_dimensions/high_dimension_policy.cpp
  src/universe/progression/mandatory_axis_policy.cpp
  src/universe/seams/seam.cpp
  src/universe/topology/seam_registry.cpp
  src/universe/topology/sparse_topology.cpp
  src/universe/worldgen/world_generator.cpp
  src/universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.cpp)
target_include_directories(latticewake_universe PUBLIC src)
latticewake_warnings(latticewake_universe)

add_library(latticewake_d6_production_v1 STATIC
  src/universe/progression/production/v1/d5_to_d6_production_v1.cpp)
target_include_directories(latticewake_d6_production_v1 PUBLIC src)
target_link_libraries(latticewake_d6_production_v1 PUBLIC latticewake_universe)
latticewake_warnings(latticewake_d6_production_v1)

add_library(latticewake_procedural_observatory STATIC
  src/universe/worldgen/observatory/snapshot/procedural_candidate_manifest_v1.cpp)
target_include_directories(latticewake_procedural_observatory PUBLIC src)
target_link_libraries(latticewake_procedural_observatory
  PUBLIC latticewake_universe latticewake_content_catalog)
latticewake_warnings(latticewake_procedural_observatory)

add_library(latticewake_generation_manifest_v1 STATIC
  src/generation/manifest/v1/procedural_generation_manifest_v1.cpp)
target_include_directories(latticewake_generation_manifest_v1 PUBLIC src)
target_link_libraries(latticewake_generation_manifest_v1
  PUBLIC latticewake_content_catalog)
latticewake_warnings(latticewake_generation_manifest_v1)

add_library(latticewake_render_capture STATIC
  src/render/capture/rgba_capture_analysis_v1.cpp
  src/render/capture/png/rgba_png_writer_v1.cpp)
target_include_directories(latticewake_render_capture PUBLIC src)
latticewake_warnings(latticewake_render_capture)

# Pure, bounded save-schema transformers sit below both the live simulation
# and artifact transport. Keeping them independent prevents persistence from
# becoming a second campaign authority or creating a sim <-> save link cycle.
add_library(latticewake_migrations STATIC
  src/persistence/migrations/d4_to_d5.cpp
  src/persistence/migrations/high_dimensions/high_dimension_migration.cpp)
target_include_directories(latticewake_migrations PUBLIC src)
target_link_libraries(latticewake_migrations PUBLIC latticewake_universe)
latticewake_warnings(latticewake_migrations)

add_library(latticewake_physics STATIC
  src/physics/climate/climate_evolution.cpp
  src/physics/dynamics/contracts/dynamics_contract_v1.cpp
  src/physics/dynamics/integration/f0/v1/d4_rigid_contact_tick_proposal_f0_v1.cpp
  src/physics/dynamics/integration/physics_tick_adapter_v1.cpp
  src/physics/dynamics/solver/d4_rigid_contact_solver_v1.cpp
  src/physics/quantum/contracts/quantum_contract_v1.cpp
  src/physics/quantum/many_body/quantum_many_body_v1.cpp
  src/physics/quantum/solvers/quantum_scalar_v1.cpp
  src/physics/time_causality.cpp)
target_include_directories(latticewake_physics PUBLIC src)
latticewake_warnings(latticewake_physics)

add_library(latticewake_matter_registry_v1 STATIC
  src/physics/matter/registry/v1/matter_registry_v1.cpp)
target_include_directories(latticewake_matter_registry_v1 PUBLIC src)
latticewake_warnings(latticewake_matter_registry_v1)

add_library(latticewake_isotope_decay_v1 STATIC
  src/physics/matter/decay/v1/isotope_decay_contract_v1.cpp)
target_include_directories(latticewake_isotope_decay_v1 PUBLIC src)
latticewake_warnings(latticewake_isotope_decay_v1)

# Proposal-only bridge from admitted material identities to the decay solver.
# Trusted data-pack admission remains unavailable and this target is not linked
# into Simulation, persistence, the public ABI, or the production shared lib.
add_library(latticewake_material_decay_runtime_v1 STATIC
  src/physics/matter/decay/runtime/v1/material_decay_runtime_v1.cpp)
target_include_directories(latticewake_material_decay_runtime_v1 PUBLIC src)
target_link_libraries(latticewake_material_decay_runtime_v1
  PUBLIC latticewake_matter_registry_v1 latticewake_isotope_decay_v1)
latticewake_warnings(latticewake_material_decay_runtime_v1)

add_library(latticewake_material_surrogate_v1 STATIC
  src/intelligence/materials/v1/material_surrogate_contract_v1.cpp)
target_include_directories(latticewake_material_surrogate_v1 PUBLIC src)
latticewake_warnings(latticewake_material_surrogate_v1)

# Production remains fail-closed: the test-only validator receipt seam is
# compiled into a separate object target and can never enter this library.
add_library(latticewake_karma_consequence_v1 STATIC
  src/society/consequence/v1/karma_faction_consequence_v1.cpp)
target_include_directories(latticewake_karma_consequence_v1 PUBLIC src)
latticewake_warnings(latticewake_karma_consequence_v1)

add_library(latticewake_karma_consequence_v1_test_impl OBJECT
  src/society/consequence/v1/karma_faction_consequence_v1.cpp)
target_include_directories(latticewake_karma_consequence_v1_test_impl PUBLIC src)
target_compile_definitions(latticewake_karma_consequence_v1_test_impl PRIVATE
  LATTICEWAKE_CONSEQUENCE_TEST_ONLY=1)
latticewake_warnings(latticewake_karma_consequence_v1_test_impl)

target_link_libraries(latticewake_sim
  PUBLIC latticewake_universe latticewake_physics
  PRIVATE latticewake_migrations latticewake_d6_production_v1)

add_library(latticewake_persistence STATIC
  src/persistence/artifact.cpp
  src/persistence/atomic_store/atomic_store.cpp
  src/persistence/atomic_store/linux_file_ops.cpp
  src/persistence/d6/v1/d6_persistence_v1.cpp
  src/persistence/profile_metadata/profile_metadata_codec_v3.cpp
  src/persistence/replay_player/replay_player_v1.cpp)
target_include_directories(latticewake_persistence PUBLIC src)
target_link_libraries(latticewake_persistence
  PRIVATE latticewake_sim latticewake_migrations)
latticewake_warnings(latticewake_persistence)

add_library(latticewake_d7_test_impl OBJECT
  src/sim/progression/d7/v1/d7_campaign_state_v1.cpp
  src/sim/progression/d7/v1/d7_progression_adapter_v1.cpp
  src/persistence/d7/v1/d7_persistence_v1.cpp)
target_compile_definitions(latticewake_d7_test_impl
  PRIVATE LATTICEWAKE_D7_TEST_ONLY=1)
target_include_directories(latticewake_d7_test_impl PUBLIC src)
target_link_libraries(latticewake_d7_test_impl
  PUBLIC latticewake_sim latticewake_persistence latticewake_migrations
         latticewake_d6_production_v1 latticewake_universe)
latticewake_warnings(latticewake_d7_test_impl)

add_library(latticewake_hpc STATIC
  src/hpc/lattice_scheduler.cpp
  src/hpc/runtime/adaptive_resource_envelope_v1.cpp)
target_include_directories(latticewake_hpc PUBLIC src)
latticewake_warnings(latticewake_hpc)

target_link_libraries(latticewake_physics PUBLIC latticewake_universe latticewake_hpc)

add_library(latticewake_gameplay_climate STATIC
  src/gameplay/climate/climate_gameplay.cpp
  src/gameplay/climate/d5_route_climate.cpp)
target_include_directories(latticewake_gameplay_climate PUBLIC src)
target_link_libraries(latticewake_gameplay_climate
  PUBLIC latticewake_universe latticewake_physics)
latticewake_warnings(latticewake_gameplay_climate)

add_library(latticewake_gameplay_encounter STATIC
  src/gameplay/encounter/d4_counterfold_audit.cpp)
target_include_directories(latticewake_gameplay_encounter PUBLIC src)
target_link_libraries(latticewake_gameplay_encounter
  PUBLIC latticewake_content_catalog)
latticewake_warnings(latticewake_gameplay_encounter)

target_link_libraries(latticewake_sim PUBLIC latticewake_gameplay_climate)

add_library(latticewake_sim_bootstrap STATIC
  src/sim/bootstrap/d4_bootstrap.cpp)
target_include_directories(latticewake_sim_bootstrap PUBLIC src)
target_link_libraries(latticewake_sim_bootstrap
  PUBLIC latticewake_sim latticewake_content_catalog latticewake_content_binding
         latticewake_d4_population_admission)
latticewake_warnings(latticewake_sim_bootstrap)

add_library(latticewake_content_catalog STATIC src/content/catalog/catalog.cpp)
target_include_directories(latticewake_content_catalog PUBLIC src)
latticewake_warnings(latticewake_content_catalog)

add_library(latticewake_content_overlay_v2 STATIC
  src/content/catalog/overlay_v2.cpp
  src/content/runtime/d5_receipt_loader.cpp)
target_include_directories(latticewake_content_overlay_v2 PUBLIC src)
target_link_libraries(latticewake_content_overlay_v2
  PUBLIC latticewake_content_catalog)
latticewake_warnings(latticewake_content_overlay_v2)

# D5 progression re-admits the exact bounded product overlay before it can
# publish consequence/deception state.  This link does not make the overlay a
# topology or simulation mutator; it supplies only canonical content evidence.
target_link_libraries(latticewake_sim PRIVATE latticewake_content_overlay_v2)

add_library(latticewake_content_binding STATIC
  src/content/binding/binding.cpp)
target_include_directories(latticewake_content_binding PUBLIC src)
target_link_libraries(latticewake_content_binding
  PUBLIC latticewake_content_catalog)
latticewake_warnings(latticewake_content_binding)

add_library(latticewake_content_cooker STATIC
  src/content/cooker/cooked_reader.cpp)
target_include_directories(latticewake_content_cooker PUBLIC src)
target_link_libraries(latticewake_content_cooker PUBLIC latticewake_content_catalog)
latticewake_warnings(latticewake_content_cooker)

add_library(latticewake_content_runtime STATIC
  src/content/runtime/receipt_loader.cpp)
target_include_directories(latticewake_content_runtime PUBLIC src)
target_link_libraries(latticewake_content_runtime PUBLIC latticewake_content_cooker)
latticewake_warnings(latticewake_content_runtime)

add_library(latticewake_content_mixed_v2 STATIC
  src/content/mixed_v2/mixed_seven_reader_v1.cpp)
target_include_directories(latticewake_content_mixed_v2 PUBLIC src)
latticewake_warnings(latticewake_content_mixed_v2)

add_library(latticewake_content_mixed_v2_binding STATIC
  src/content/mixed_v2/binding/mixed_seven_binding_v1.cpp)
target_include_directories(latticewake_content_mixed_v2_binding PUBLIC src)
target_link_libraries(latticewake_content_mixed_v2_binding
  PUBLIC latticewake_content_mixed_v2)
latticewake_warnings(latticewake_content_mixed_v2_binding)

add_library(latticewake_content_roster_codex_v1 STATIC
  src/content/roster_codex/v1/roster_codex_reader_v1.cpp)
target_include_directories(latticewake_content_roster_codex_v1 PUBLIC src)
latticewake_warnings(latticewake_content_roster_codex_v1)

# Proposal-only parser for the separately cooked enemy champion/Echo/boss
# codex.  It intentionally has no Simulation, encounter, ABI, or managed link.
add_library(latticewake_content_enemy_codex_v1 STATIC
  src/content/enemy_codex/v1/enemy_champion_codex_reader_v1.cpp)
target_include_directories(latticewake_content_enemy_codex_v1 PUBLIC src)
latticewake_warnings(latticewake_content_enemy_codex_v1)

add_library(latticewake_content_roster_codex_v1_binding STATIC
  src/content/roster_codex/v1/binding/roster_codex_binding_v1.cpp)
target_include_directories(latticewake_content_roster_codex_v1_binding PUBLIC src)
target_link_libraries(latticewake_content_roster_codex_v1_binding
  PUBLIC latticewake_content_roster_codex_v1)
latticewake_warnings(latticewake_content_roster_codex_v1_binding)

add_library(latticewake_mixed_seven_bootstrap_v2 STATIC
  src/sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.cpp)
target_include_directories(latticewake_mixed_seven_bootstrap_v2 PUBLIC src)
target_link_libraries(latticewake_mixed_seven_bootstrap_v2
  PUBLIC latticewake_content_mixed_v2_binding latticewake_embodiment
         latticewake_mixed_resident_contract)
latticewake_warnings(latticewake_mixed_seven_bootstrap_v2)

target_link_libraries(latticewake_sim PRIVATE latticewake_mixed_seven_bootstrap_v2)

add_library(latticewake_mixed_seven_production_factory_v1 STATIC
  src/sim/bootstrap/mixed_v3/mixed_seven_production_factory_v1.cpp)
target_include_directories(latticewake_mixed_seven_production_factory_v1
  PUBLIC include PRIVATE src)
target_link_libraries(latticewake_mixed_seven_production_factory_v1
  PUBLIC latticewake_mixed_seven_bootstrap_v2
  PRIVATE latticewake_sim)
latticewake_warnings(latticewake_mixed_seven_production_factory_v1)

add_library(latticewake_spectral_codec STATIC
  src/codec/spectral/spectral_stream.cpp
  src/codec/mobius/mobius_topology_v1.cpp
  src/codec/transform/lsc_spectral_transform_v1.cpp
  src/codec/bitstream/lsc_container_v2.cpp
  src/codec/encoder/lsc_container_writer_v2.cpp
  src/codec/decoder/lsc_container_reader_v2.cpp)
target_include_directories(latticewake_spectral_codec PUBLIC src)
latticewake_warnings(latticewake_spectral_codec)

add_library(latticewake_wave_transport_v1 STATIC
  src/physics/transport/waves/v1/wave_transport_v1.cpp)
target_include_directories(latticewake_wave_transport_v1 PUBLIC src)
latticewake_warnings(latticewake_wave_transport_v1)

# Typed hybrid acoustic-law/medium CPU reference.  It is an isolated E1
# proposal and deliberately has no Simulation, mixer, or device dependency.
add_library(latticewake_acoustic_law_transport_v2 STATIC
  src/physics/transport/acoustics/v2/acoustic_law_transport_v2.cpp)
target_include_directories(latticewake_acoustic_law_transport_v2 PUBLIC src)
latticewake_warnings(latticewake_acoustic_law_transport_v2)

# Isolated E1 adapter: it replays the acoustic-law result and emits bounded
# proposal descriptors, but has no Simulation, mixer, or device authority.
add_library(latticewake_acoustic_transport_adapter_v1 STATIC
  src/audio/runtime/acoustic_v2/acoustic_transport_adapter_v1.cpp)
target_include_directories(latticewake_acoustic_transport_adapter_v1 PUBLIC src)
target_link_libraries(latticewake_acoustic_transport_adapter_v1
  PUBLIC latticewake_acoustic_law_transport_v2)
latticewake_warnings(latticewake_acoustic_transport_adapter_v1)

# E1 proposal-only presentation bridge. Production witness admission remains
# intentionally unavailable until a non-forgeable Mobius authority exists.
add_library(latticewake_phenomenon_presentation_v1 STATIC
  src/presentation/phenomena/v1/phenomenon_presentation_witness_v1.cpp)
target_include_directories(latticewake_phenomenon_presentation_v1 PUBLIC src)
target_link_libraries(latticewake_phenomenon_presentation_v1
  PUBLIC latticewake_generation_manifest_v1 latticewake_wave_transport_v1)
latticewake_warnings(latticewake_phenomenon_presentation_v1)

add_library(latticewake_d6_projection_contract_v1 STATIC
  src/projection/d6/v1/d6_projection_contract_v1.cpp)
target_include_directories(latticewake_d6_projection_contract_v1 PUBLIC src)
target_link_libraries(latticewake_d6_projection_contract_v1
  PUBLIC latticewake_sim)
latticewake_warnings(latticewake_d6_projection_contract_v1)

add_library(latticewake_universe_audio_generator_v1 STATIC
  src/audio/generation/universe/v1/universe_audio_generator_v1.cpp)
target_include_directories(latticewake_universe_audio_generator_v1 PUBLIC src)
target_link_libraries(latticewake_universe_audio_generator_v1
  PUBLIC latticewake_generation_manifest_v1 latticewake_wave_transport_v1
         latticewake_spectral_codec)
latticewake_warnings(latticewake_universe_audio_generator_v1)

add_library(latticewake_audio_spatial STATIC
  src/audio/spatial/spatial_audio.cpp)
target_include_directories(latticewake_audio_spatial PUBLIC src)
latticewake_warnings(latticewake_audio_spatial)

add_library(latticewake_audio_runtime STATIC
  src/audio/runtime/spatial_audio_adapter.cpp)
target_include_directories(latticewake_audio_runtime PUBLIC src)
target_link_libraries(latticewake_audio_runtime
  PUBLIC latticewake_audio_spatial latticewake_projection)
latticewake_warnings(latticewake_audio_runtime)

add_library(latticewake_semantic_audio_v1 STATIC
  src/audio/runtime/v1/semantic_audio_bridge_v1.cpp)
target_include_directories(latticewake_semantic_audio_v1 PUBLIC src)
target_link_libraries(latticewake_semantic_audio_v1
  PUBLIC latticewake_audio_spatial latticewake_spectral_codec)
latticewake_warnings(latticewake_semantic_audio_v1)

add_library(latticewake_training_selfplay STATIC
  src/training/selfplay/training_factory.cpp)
target_include_directories(latticewake_training_selfplay PUBLIC src)
latticewake_warnings(latticewake_training_selfplay)

add_library(latticewake_roster_training_v1 STATIC
  src/training/roster/v1/roster_training_contract_v1.cpp)
target_include_directories(latticewake_roster_training_v1 PUBLIC src)
latticewake_warnings(latticewake_roster_training_v1)

add_library(latticewake_training_capture STATIC
  src/training/capture/d4_training_capture.cpp)
target_include_directories(latticewake_training_capture PUBLIC src)
target_link_libraries(latticewake_training_capture
  PUBLIC latticewake_training_selfplay
  PRIVATE latticewake_persistence latticewake_sim latticewake_content_catalog
          latticewake_ai_policy latticewake_ai_command_admission
          latticewake_ai_runtime)
latticewake_warnings(latticewake_training_capture)

add_library(latticewake_ai_policy STATIC src/ai/policy/policy.cpp)
target_include_directories(latticewake_ai_policy PUBLIC src)
target_link_libraries(latticewake_ai_policy PUBLIC latticewake_hpc)
latticewake_warnings(latticewake_ai_policy)

add_library(latticewake_ai_doctrines STATIC
  src/ai/doctrines/d4_doctrine_pack.cpp)
target_include_directories(latticewake_ai_doctrines PUBLIC src)
target_link_libraries(latticewake_ai_doctrines
  PUBLIC latticewake_ai_policy latticewake_content_binding)
latticewake_warnings(latticewake_ai_doctrines)

add_library(latticewake_ai_command_admission STATIC
  src/ai/command_admission/command_admission.cpp)
target_include_directories(latticewake_ai_command_admission PUBLIC src)
target_link_libraries(latticewake_ai_command_admission PUBLIC latticewake_ai_policy)
latticewake_warnings(latticewake_ai_command_admission)

add_library(latticewake_ai_runtime STATIC
  src/ai/runtime/d4_runtime_bridge.cpp)
target_include_directories(latticewake_ai_runtime PUBLIC src)
target_link_libraries(latticewake_ai_runtime
  PUBLIC latticewake_ai_command_admission latticewake_content_catalog latticewake_sim)
latticewake_warnings(latticewake_ai_runtime)

add_library(latticewake_projection STATIC src/projection/projection_frame.cpp)
target_include_directories(latticewake_projection PUBLIC src)
target_link_libraries(latticewake_projection PUBLIC latticewake_universe)
latticewake_warnings(latticewake_projection)

add_library(latticewake_mixedseven_projection_v1 STATIC
  src/projection/mixedseven/v1/mixedseven_projection_v1.cpp)
target_include_directories(latticewake_mixedseven_projection_v1 PUBLIC src)
target_link_libraries(latticewake_mixedseven_projection_v1
  PUBLIC latticewake_mixed_resident_contract)
latticewake_warnings(latticewake_mixedseven_projection_v1)

add_library(latticewake_d5_campaign_projection STATIC
  src/projection/d5_campaign_projection.cpp)
target_include_directories(latticewake_d5_campaign_projection PUBLIC src)
target_link_libraries(latticewake_d5_campaign_projection PUBLIC latticewake_sim)
latticewake_warnings(latticewake_d5_campaign_projection)

add_library(latticewake_render_core STATIC src/render/core/render_core.cpp)
target_include_directories(latticewake_render_core PUBLIC src)
latticewake_warnings(latticewake_render_core)

add_library(latticewake_lpal_v1 STATIC
  src/platform/lpal/capability_v1.cpp
  src/platform/lpal/device_v1.cpp
  src/platform/lpal/memory_v1.cpp
  src/platform/lpal/sync_v1.cpp)
target_include_directories(latticewake_lpal_v1 PUBLIC src)
latticewake_warnings(latticewake_lpal_v1)

add_library(latticewake_adaptive_render_quality_v1 STATIC
  src/render/quality/adaptive/v1/adaptive_render_quality_v1.cpp)
target_include_directories(latticewake_adaptive_render_quality_v1 PUBLIC src)
target_link_libraries(latticewake_adaptive_render_quality_v1
  PUBLIC latticewake_lpal_v1)
latticewake_warnings(latticewake_adaptive_render_quality_v1)

add_library(latticewake_render_assets_v1 STATIC
  src/render/materials/v1/pbr_material_v1.cpp
  src/render/assets/v1/cooked_asset_v1.cpp)
target_include_directories(latticewake_render_assets_v1 PUBLIC src)
target_link_libraries(latticewake_render_assets_v1
  PUBLIC latticewake_adaptive_render_quality_v1)
latticewake_warnings(latticewake_render_assets_v1)

add_library(latticewake_scene3d_render STATIC
  src/render/scene3d/scene3d_renderer.cpp
  src/render/scene3d/scene3d_visual_grammar_v1.cpp)
target_include_directories(latticewake_scene3d_render PUBLIC src)
target_link_libraries(latticewake_scene3d_render PUBLIC latticewake_projection)
latticewake_warnings(latticewake_scene3d_render)

add_library(latticewake_render_foundation_v1 STATIC
  src/render/core/scene_packet_v1.cpp
  src/render/core/render_graph_v2.cpp)
target_include_directories(latticewake_render_foundation_v1 PUBLIC src)
target_link_libraries(latticewake_render_foundation_v1
  PUBLIC latticewake_scene3d_render)
latticewake_warnings(latticewake_render_foundation_v1)

find_package(Vulkan QUIET)
find_program(LATTICEWAKE_GLSLC glslc)
find_program(LATTICEWAKE_SPIRV_VAL spirv-val)
if(Vulkan_FOUND)
  add_library(latticewake_vulkan_policy STATIC
    src/render/backends/vulkan/vulkan_offscreen_backend.cpp)
  target_include_directories(latticewake_vulkan_policy PUBLIC src)
  target_link_libraries(latticewake_vulkan_policy
    PUBLIC latticewake_render_core PRIVATE Vulkan::Vulkan)
  latticewake_warnings(latticewake_vulkan_policy)

  add_library(latticewake_scene3d_vulkan STATIC
    src/render/backends/vulkan/scene3d_vulkan.cpp)
  target_include_directories(latticewake_scene3d_vulkan
    PUBLIC src PRIVATE ${Vulkan_INCLUDE_DIRS})
  target_link_libraries(latticewake_scene3d_vulkan
    PUBLIC latticewake_scene3d_render PRIVATE ${CMAKE_DL_LIBS})
  latticewake_warnings(latticewake_scene3d_vulkan)

  add_library(latticewake_scene_packet_vulkan_v1 STATIC
    src/render/backends/vulkan/v1/scene_packet_backend_v1.cpp)
  target_include_directories(latticewake_scene_packet_vulkan_v1 PUBLIC src)
  target_link_libraries(latticewake_scene_packet_vulkan_v1
    PUBLIC latticewake_render_foundation_v1 latticewake_lpal_v1
    PRIVATE ${CMAKE_DL_LIBS})
  latticewake_warnings(latticewake_scene_packet_vulkan_v1)

  # Proposal-only direct acquired-image recording contract. Production has no
  # admission issuer; the test implementation is compiled separately so its
  # issuer can never enter the product library.
  add_library(latticewake_vulkan_window_direct_v1 STATIC
    src/render/backends/vulkan/window_direct/v1/window_direct_v1.cpp)
  target_include_directories(latticewake_vulkan_window_direct_v1 PUBLIC src)
  target_link_libraries(latticewake_vulkan_window_direct_v1
    PUBLIC latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_window_direct_v1)

  add_library(latticewake_vulkan_window_direct_v1_test_impl OBJECT
    src/render/backends/vulkan/window_direct/v1/window_direct_v1.cpp)
  target_include_directories(latticewake_vulkan_window_direct_v1_test_impl
    PUBLIC src)
  target_compile_definitions(latticewake_vulkan_window_direct_v1_test_impl
    PRIVATE LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY=1)
  target_link_libraries(latticewake_vulkan_window_direct_v1_test_impl
    PUBLIC latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_window_direct_v1_test_impl)

  if(UNIX)
    add_library(latticewake_vulkan_presentation_v1 STATIC
      src/render/backends/vulkan/presentation/v1/presentation_v1.cpp)
    target_include_directories(latticewake_vulkan_presentation_v1 PUBLIC src)
    target_link_libraries(latticewake_vulkan_presentation_v1
      PUBLIC latticewake_lpal_v1 PRIVATE ${CMAKE_DL_LIBS})
    latticewake_warnings(latticewake_vulkan_presentation_v1)
  endif()
endif()

if(TARGET latticewake_vulkan_policy AND
   LATTICEWAKE_GLSLC AND LATTICEWAKE_SPIRV_VAL)
  set(LATTICEWAKE_RECT_RASTER_SPV
    "${CMAKE_CURRENT_BINARY_DIR}/shaders/rect_raster.spv")
  add_custom_command(
    OUTPUT "${LATTICEWAKE_RECT_RASTER_SPV}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/build_spirv.sh"
      "${LATTICEWAKE_RECT_RASTER_SPV}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/rect_raster.comp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/build_spirv.sh"
    VERBATIM)
  add_custom_target(latticewake_render_spirv
    DEPENDS "${LATTICEWAKE_RECT_RASTER_SPV}")
endif()

if(TARGET latticewake_scene3d_vulkan AND
   LATTICEWAKE_GLSLC AND LATTICEWAKE_SPIRV_VAL)
  set(LATTICEWAKE_SCENE3D_SPV
    "${CMAKE_CURRENT_BINARY_DIR}/shaders/scene3d.spv")
  add_custom_command(
    OUTPUT "${LATTICEWAKE_SCENE3D_SPV}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/build_scene3d_spirv.sh"
      "${LATTICEWAKE_SCENE3D_SPV}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/scene3d.comp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/scene3d_identity_v1.manifest"
      "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/render/build_scene3d_spirv.sh"
    VERBATIM)
  add_custom_target(latticewake_scene3d_spirv
    DEPENDS "${LATTICEWAKE_SCENE3D_SPV}")
endif()

if(TARGET latticewake_scene_packet_vulkan_v1 AND
   LATTICEWAKE_GLSLC AND LATTICEWAKE_SPIRV_VAL)
  set(LATTICEWAKE_SCENE_PACKET_V1_SPV
    "${CMAKE_CURRENT_BINARY_DIR}/shaders/procedural_scene_v1.spv")
  add_custom_command(
    OUTPUT "${LATTICEWAKE_SCENE_PACKET_V1_SPV}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${CMAKE_CURRENT_BINARY_DIR}/shaders"
    COMMAND "${CMAKE_COMMAND}" -E env
      "GLSLC=${LATTICEWAKE_GLSLC}"
      "SPIRV_VAL=${LATTICEWAKE_SPIRV_VAL}"
      bash
      "${CMAKE_CURRENT_SOURCE_DIR}/src/render/backends/vulkan/v1/build_spirv_v1.sh"
      "${LATTICEWAKE_SCENE_PACKET_V1_SPV}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/src/render/backends/vulkan/v1/procedural_scene_v1.comp"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/render/backends/vulkan/v1/build_spirv_v1.sh"
    VERBATIM)
  add_custom_target(latticewake_scene_packet_vulkan_v1_spirv
    DEPENDS "${LATTICEWAKE_SCENE_PACKET_V1_SPV}")

  set(LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV
    "${CMAKE_CURRENT_BINARY_DIR}/shaders/procedural_scene_v1_old.spv")
  add_custom_command(
    OUTPUT "${LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV}"
    COMMAND "${LATTICEWAKE_GLSLC}" --target-env=vulkan1.3 -O
      -fshader-stage=compute
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/render/backends/vulkan/v1/procedural_scene_v1_old_overflow_negative.comp"
      -o "${LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV}"
    COMMAND "${LATTICEWAKE_SPIRV_VAL}" --target-env vulkan1.3
      "${LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/render/backends/vulkan/v1/procedural_scene_v1_old_overflow_negative.comp"
    VERBATIM)
  add_custom_target(latticewake_scene_packet_vulkan_v1_old_spirv
    DEPENDS "${LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV}")
endif()

add_library(latticewake_d4_render_adapter STATIC
  src/render/adapters/d4_slice_adapter.cpp)
target_include_directories(latticewake_d4_render_adapter PUBLIC src)
target_link_libraries(latticewake_d4_render_adapter
  PUBLIC latticewake_sim latticewake_projection latticewake_render_core)
latticewake_warnings(latticewake_d4_render_adapter)

add_library(arena_d5_projection_v1_c STATIC
  src/interop/d5_projection_v1.cpp)
target_include_directories(arena_d5_projection_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_d5_projection_v1_c
  PRIVATE latticewake_d5_campaign_projection)
latticewake_warnings(arena_d5_projection_v1_c)

add_library(arena_mixed_seven_semantic_v1_c STATIC
  src/interop/mixed_seven_semantic_v1.cpp)
set_target_properties(arena_mixed_seven_semantic_v1_c PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(arena_mixed_seven_semantic_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_mixed_seven_semantic_v1_c PRIVATE latticewake_sim)
latticewake_warnings(arena_mixed_seven_semantic_v1_c)

add_library(arena_d6_v1_c STATIC
  src/interop/d6_v1.cpp)
set_target_properties(arena_d6_v1_c PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(arena_d6_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_d6_v1_c PRIVATE latticewake_sim)
latticewake_warnings(arena_d6_v1_c)

add_library(arena_d6_intents_v1_c STATIC
  src/interop/d6_intents_v1.cpp)
set_target_properties(arena_d6_intents_v1_c PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(arena_d6_intents_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_d6_intents_v1_c PRIVATE latticewake_sim)
latticewake_warnings(arena_d6_intents_v1_c)

add_library(arena_simulation_c STATIC src/interop/simulation_c_api.cpp)
target_include_directories(arena_simulation_c PUBLIC include PRIVATE src)
target_link_libraries(arena_simulation_c
  PRIVATE latticewake_sim latticewake_d4_render_adapter latticewake_persistence
          arena_scene3d_v5_c latticewake_ai_runtime arena_d5_projection_v1_c
          arena_mixed_seven_semantic_v1_c
          latticewake_d5_campaign_projection arena_d6_v1_c arena_d6_intents_v1_c
          latticewake_d6_product_trust_v1)
latticewake_warnings(arena_simulation_c)

add_library(arena_simulation_shared SHARED
  src/interop/atomic_store_v1.cpp
  src/interop/simulation_c_api.cpp
  src/interop/replay_player_v1.cpp
  src/interop/bootstrap_v6.cpp
  src/interop/mixed_seven_bootstrap_v1.cpp)
set_target_properties(arena_simulation_shared PROPERTIES OUTPUT_NAME arena_simulation)
target_include_directories(arena_simulation_shared PUBLIC include PRIVATE src)
target_link_libraries(arena_simulation_shared
  PRIVATE latticewake_sim latticewake_d4_render_adapter latticewake_persistence
          arena_scene3d_v5_c latticewake_ai_runtime latticewake_sim_bootstrap
          latticewake_content_runtime latticewake_mixed_seven_production_factory_v1
          arena_d5_projection_v1_c latticewake_d5_campaign_projection
          arena_mixed_seven_semantic_v1_c
          arena_d6_v1_c arena_d6_intents_v1_c latticewake_d6_product_trust_v1)
latticewake_warnings(arena_simulation_shared)

add_library(arena_mixed_seven_bootstrap_v1_c STATIC
  src/interop/mixed_seven_bootstrap_v1.cpp)
target_include_directories(arena_mixed_seven_bootstrap_v1_c
  PUBLIC include PRIVATE src)
target_link_libraries(arena_mixed_seven_bootstrap_v1_c
  PUBLIC arena_simulation_c
  PRIVATE latticewake_mixed_seven_production_factory_v1)
latticewake_warnings(arena_mixed_seven_bootstrap_v1_c)

add_library(arena_atomic_store_v1_c STATIC
  src/interop/atomic_store_v1.cpp)
target_include_directories(arena_atomic_store_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_atomic_store_v1_c PRIVATE latticewake_persistence)
latticewake_warnings(arena_atomic_store_v1_c)

add_library(arena_replay_player_v1_c STATIC
  src/interop/replay_player_v1.cpp)
target_include_directories(arena_replay_player_v1_c PUBLIC include PRIVATE src)
target_link_libraries(arena_replay_player_v1_c
  PRIVATE latticewake_persistence latticewake_sim)
latticewake_warnings(arena_replay_player_v1_c)

add_library(arena_persistence_v5_c STATIC
  src/interop/persistence_v5.cpp)
target_include_directories(arena_persistence_v5_c PUBLIC include PRIVATE src)
target_link_libraries(arena_persistence_v5_c
  PRIVATE latticewake_persistence latticewake_sim)
latticewake_warnings(arena_persistence_v5_c)

add_library(arena_scene3d_v5_c STATIC
  src/interop/scene3d_v5.cpp
  src/interop/gpu_primary/v1/scene3d_gpu_primary_v1.cpp)
target_include_directories(arena_scene3d_v5_c PUBLIC include PRIVATE src)
target_link_libraries(arena_scene3d_v5_c PRIVATE latticewake_scene3d_render)
latticewake_warnings(arena_scene3d_v5_c)

if(TARGET latticewake_scene3d_spirv)
  set(LATTICEWAKE_SCENE3D_EMBEDDED_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated/scene3d_gpu_primary_v1")
  set(LATTICEWAKE_SCENE3D_EMBEDDED_HPP
    "${LATTICEWAKE_SCENE3D_EMBEDDED_DIR}/scene3d_spirv_v1.hpp")
  add_custom_command(
    OUTPUT "${LATTICEWAKE_SCENE3D_EMBEDDED_HPP}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${LATTICEWAKE_SCENE3D_EMBEDDED_DIR}"
    COMMAND "${CMAKE_COMMAND}"
      -DINPUT=${LATTICEWAKE_SCENE3D_SPV}
      -DOUTPUT=${LATTICEWAKE_SCENE3D_EMBEDDED_HPP}
      -P "${CMAKE_CURRENT_SOURCE_DIR}/src/interop/gpu_primary/v1/embed_spirv_v1.cmake"
    DEPENDS "${LATTICEWAKE_SCENE3D_SPV}"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/interop/gpu_primary/v1/embed_spirv_v1.cmake"
    VERBATIM)
  add_custom_target(latticewake_scene3d_embedded_spirv_v1
    DEPENDS "${LATTICEWAKE_SCENE3D_EMBEDDED_HPP}")
  add_dependencies(arena_scene3d_v5_c
    latticewake_scene3d_embedded_spirv_v1)
  target_include_directories(arena_scene3d_v5_c PRIVATE
    "${LATTICEWAKE_SCENE3D_EMBEDDED_DIR}")
  target_compile_definitions(arena_scene3d_v5_c PRIVATE
    LATTICEWAKE_SCENE3D_GPU_PRIMARY_V1_VULKAN)
  target_link_libraries(arena_scene3d_v5_c PRIVATE
    latticewake_scene3d_vulkan)
endif()

add_library(arena_bootstrap_v6_c STATIC
  src/interop/bootstrap_v6.cpp)
target_include_directories(arena_bootstrap_v6_c PUBLIC include PRIVATE src)
target_link_libraries(arena_bootstrap_v6_c
  PUBLIC arena_simulation_c
  PRIVATE latticewake_sim_bootstrap latticewake_content_runtime)
latticewake_warnings(arena_bootstrap_v6_c)

# Admission-only borrowed-window lifecycle contract. It intentionally remains
# isolated from Simulation, Scene3D, SDL, and the player/shared-library path.
find_package(Threads REQUIRED)
add_library(latticewake_window_present_owner_v1 STATIC
  src/interop/window_present/v1/window_present_owner_v1.cpp)
target_include_directories(latticewake_window_present_owner_v1
  PUBLIC include PRIVATE src)
target_link_libraries(latticewake_window_present_owner_v1
  PRIVATE Threads::Threads)
latticewake_warnings(latticewake_window_present_owner_v1)

# The verifier registry is linked only through the private D6 product
# composition. Simulation, persistence, and the public ABI do not depend on it.
add_library(latticewake_d6_verifier_token_v1 STATIC
  src/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.cpp)
set_target_properties(latticewake_d6_verifier_token_v1 PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(latticewake_d6_verifier_token_v1
  PRIVATE src)
target_link_libraries(latticewake_d6_verifier_token_v1 PRIVATE Threads::Threads)
latticewake_warnings(latticewake_d6_verifier_token_v1)

add_library(latticewake_d6_product_trust_v1 STATIC
  src/sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.cpp)
set_target_properties(latticewake_d6_product_trust_v1 PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(latticewake_d6_product_trust_v1 PUBLIC src)
target_link_libraries(latticewake_d6_product_trust_v1
  PRIVATE latticewake_sim latticewake_persistence latticewake_migrations
          latticewake_d6_production_v1 latticewake_universe
          latticewake_content_catalog latticewake_d6_verifier_token_v1
          Threads::Threads)
latticewake_warnings(latticewake_d6_product_trust_v1)

add_library(latticewake_d6_atomic_store_v1 STATIC
  src/persistence/atomic_store/d6_atomic_store_v1.cpp)
set_target_properties(latticewake_d6_atomic_store_v1 PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(latticewake_d6_atomic_store_v1 PUBLIC src)
target_link_libraries(latticewake_d6_atomic_store_v1
  PRIVATE latticewake_persistence latticewake_d6_product_trust_v1)
latticewake_warnings(latticewake_d6_atomic_store_v1)

add_library(arena_d6_atomic_store_v1_c STATIC
  src/interop/d6_atomic_store_v1.cpp)
target_include_directories(arena_d6_atomic_store_v1_c
  PUBLIC include PRIVATE src)
set_target_properties(arena_d6_atomic_store_v1_c PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_link_libraries(arena_d6_atomic_store_v1_c
  PRIVATE latticewake_d6_atomic_store_v1)
latticewake_warnings(arena_d6_atomic_store_v1_c)

target_sources(arena_simulation_shared PRIVATE
  src/interop/d6_atomic_store_v1.cpp)
target_link_libraries(arena_simulation_shared
  PRIVATE latticewake_d6_atomic_store_v1)

# This D6 trust service is deliberately an unavailable-authority preflight.
# Keep it test-only until a non-circular ledger and canonical tick owner exist.
add_library(latticewake_d6_native_trust_service_v1_test_impl OBJECT
  src/sim/progression/d6/v1/trust_service/d6_native_trust_service_v1.cpp)
target_include_directories(latticewake_d6_native_trust_service_v1_test_impl
  PRIVATE src)
latticewake_warnings(latticewake_d6_native_trust_service_v1_test_impl)

function(latticewake_test target)
  add_executable(${target} ${ARGN})
  if(MSVC)
    target_compile_options(${target} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${target} PRIVATE -UNDEBUG)
  endif()
  latticewake_warnings(${target})
  add_test(NAME ${target} COMMAND ${target})
endfunction()

latticewake_test(simulation_test
  tests/sim/simulation_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(simulation_test
  PRIVATE latticewake_sim latticewake_persistence latticewake_content_catalog
          latticewake_d6_product_trust_v1)

latticewake_test(window_present_owner_v1_test
  tests/interop/window_present/v1/window_present_owner_v1_test.cpp)
target_link_libraries(window_present_owner_v1_test
  PRIVATE latticewake_window_present_owner_v1)

latticewake_test(d6_v1_header_test tests/interop/d6_v1_header_test.c)
target_include_directories(d6_v1_header_test PRIVATE include)

latticewake_test(mixed_seven_semantic_v1_header_test
  tests/interop/mixed_seven_semantic_v1_header_test.c)
target_include_directories(mixed_seven_semantic_v1_header_test PRIVATE include)

latticewake_test(d6_v1_test tests/interop/d6_v1_test.cpp)
target_include_directories(d6_v1_test PRIVATE include src)
target_link_libraries(d6_v1_test PRIVATE arena_d6_v1_c latticewake_sim)

latticewake_test(d6_intents_v1_header_test tests/interop/d6_intents_v1_header_test.c)
target_include_directories(d6_intents_v1_header_test PRIVATE include)
latticewake_test(d6_intents_v1_test tests/interop/d6_intents_v1_test.cpp)
target_include_directories(d6_intents_v1_test PRIVATE include src)
target_link_libraries(d6_intents_v1_test PRIVATE arena_d6_intents_v1_c latticewake_sim)

if(UNIX AND CMAKE_NM AND CMAKE_READELF)
  add_test(NAME d6_public_symbol_surface_v1_test
    COMMAND ${CMAKE_COMMAND}
      -DLIB=$<TARGET_FILE:arena_simulation_shared>
      -DNM=${CMAKE_NM}
      -DREADELF=${CMAKE_READELF}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/interop/d6_public_symbol_surface_v1_test.cmake)
endif()

latticewake_test(mixed_resident_state_v1_test
  tests/sim/state/mixed_resident/mixed_resident_state_v1_test.cpp)
target_link_libraries(mixed_resident_state_v1_test PRIVATE latticewake_sim)

latticewake_test(d4_resident_binding_v2_test
  tests/sim/state/mixed_resident/d4_resident_binding_v2_test.cpp)
target_link_libraries(d4_resident_binding_v2_test PRIVATE latticewake_sim)

latticewake_test(d4_single_authority_v10_test
  tests/sim/state/mixed_resident/d4_single_authority_v10_test.cpp)
target_link_libraries(d4_single_authority_v10_test PRIVATE latticewake_sim)

latticewake_test(mixed_resident_tick_v1_test
  tests/sim/tick/mixed_resident/mixed_resident_tick_v1_test.cpp)
target_link_libraries(mixed_resident_tick_v1_test PRIVATE latticewake_sim)

latticewake_test(d4_vertical_slice_test tests/sim/d4_vertical_slice/d4_vertical_slice_test.cpp)
target_link_libraries(d4_vertical_slice_test PRIVATE latticewake_sim)

latticewake_test(d4_return_vow_contract_test
  tests/sim/integration/d4_return_vow_contract_test.cpp)
target_link_libraries(d4_return_vow_contract_test PRIVATE latticewake_sim)

latticewake_test(d5_session_authority_test
  tests/sim/progression/d5_session_authority_test.cpp)
target_link_libraries(d5_session_authority_test
  PRIVATE latticewake_sim latticewake_persistence latticewake_universe)

latticewake_test(d5_continuity_test
  tests/sim/progression/d5_continuity_test.cpp)
target_link_libraries(d5_continuity_test
  PRIVATE latticewake_sim latticewake_migrations)

latticewake_test(d5_consequence_state_test
  tests/sim/progression/d5_consequence_state_test.cpp)
target_link_libraries(d5_consequence_state_test
  PRIVATE latticewake_sim latticewake_migrations)

latticewake_test(d4_to_d5_campaign_cutover_test
  tests/sim/progression/d4_to_d5_campaign_cutover_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d4_to_d5_campaign_cutover_test
  PRIVATE latticewake_sim latticewake_migrations latticewake_universe
          latticewake_content_catalog)

latticewake_test(high_dimension_session_authority_test
  tests/sim/progression/high_dimensions/high_dimension_session_authority_test.cpp)
target_link_libraries(high_dimension_session_authority_test
  PRIVATE latticewake_sim latticewake_persistence latticewake_universe)

latticewake_test(d7_campaign_state_v1_test
  tests/sim/progression/d7/v1/d7_campaign_state_v1_test.cpp
  tests/sim/progression/d7/v1/d7_test_fixture.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(d7_campaign_state_v1_test PRIVATE tests)
target_compile_definitions(d7_campaign_state_v1_test
  PRIVATE LATTICEWAKE_D7_TEST_ONLY=1)
target_link_libraries(d7_campaign_state_v1_test
  PRIVATE latticewake_d7_test_impl latticewake_content_catalog)

latticewake_test(d7_persistence_v1_test
  tests/persistence/d7/v1/d7_persistence_v1_test.cpp
  tests/sim/progression/d7/v1/d7_test_fixture.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(d7_persistence_v1_test PRIVATE tests)
target_compile_definitions(d7_persistence_v1_test
  PRIVATE LATTICEWAKE_D7_TEST_ONLY=1)
target_link_libraries(d7_persistence_v1_test
  PRIVATE latticewake_d7_test_impl latticewake_content_catalog)

latticewake_test(climate_sim_integration_test
  tests/sim/climate/climate_sim_integration_test.cpp)
target_link_libraries(climate_sim_integration_test PRIVATE latticewake_sim)

latticewake_test(canonical_state_test tests/sim/checkpoint/canonical_state_test.cpp)
target_link_libraries(canonical_state_test PRIVATE latticewake_sim)

latticewake_test(actor_test tests/sim/actors/actor_test.cpp)
target_link_libraries(actor_test PRIVATE latticewake_sim)

latticewake_test(sim_actor_embodiment_v1_test
  tests/sim/actors/embodiment/embodiment_v1_test.cpp)
target_link_libraries(sim_actor_embodiment_v1_test PRIVATE latticewake_embodiment)

latticewake_test(embodiment_generator_v2_test
  tests/actors/generation/embodiment/embodiment_generator_v2_test.cpp)
target_link_libraries(embodiment_generator_v2_test
  PRIVATE latticewake_embodiment latticewake_d4_mixed_encounter)

latticewake_test(sim_enemy_roster_v1_test
  tests/sim/encounter/generation/enemy_roster_v1_test.cpp)
target_link_libraries(sim_enemy_roster_v1_test PRIVATE latticewake_enemy_roster)

latticewake_test(sim_population_lifecycle_v1_test
  tests/sim/actors/lifecycle/lifecycle_v1_test.cpp)
target_link_libraries(sim_population_lifecycle_v1_test PRIVATE latticewake_population)

latticewake_test(d4_population_admission_v1_test
  tests/sim/actors/population/d4_population_admission_v1_test.cpp)
target_link_libraries(d4_population_admission_v1_test
  PRIVATE latticewake_d4_population_admission)

latticewake_test(d4_mixed_encounter_v1_test
  tests/sim/encounter/generation/d4_mixed_encounter_v1_test.cpp)
target_link_libraries(d4_mixed_encounter_v1_test
  PRIVATE latticewake_d4_mixed_encounter)

latticewake_test(d4_mixed_encounter_admission_v1_test
  tests/sim/encounter/runtime/d4_mixed_encounter_admission_v1_test.cpp)
target_link_libraries(d4_mixed_encounter_admission_v1_test
  PRIVATE latticewake_d4_mixed_runtime_admission latticewake_embodiment)

latticewake_test(d4_mixed_encounter_scheduler_v1_test
  tests/sim/encounter/runtime/d4_mixed_encounter_scheduler_v1_test.cpp)
target_link_libraries(d4_mixed_encounter_scheduler_v1_test
  PRIVATE latticewake_d4_mixed_runtime_scheduler)

latticewake_test(combat_test tests/sim/combat/combat_test.cpp)
target_link_libraries(combat_test PRIVATE latticewake_sim)

latticewake_test(canonical_encounter_test
  tests/sim/encounter/encounter_test.cpp)
target_link_libraries(canonical_encounter_test PRIVATE latticewake_sim)

latticewake_test(d4_bootstrap_test
  tests/sim/bootstrap/d4_bootstrap_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d4_bootstrap_test
  PRIVATE latticewake_sim_bootstrap latticewake_content_catalog)

latticewake_test(universe_topology_test tests/universe/topology_test.cpp)
target_link_libraries(universe_topology_test PRIVATE latticewake_universe)

latticewake_test(universe_axis_ablation_test tests/universe/axis_ablation/axis_ablation_test.cpp)
target_link_libraries(universe_axis_ablation_test PRIVATE latticewake_universe)

latticewake_test(universe_climate_manifest_test ../tests/universe/climate/climate_manifest_test.cpp)
target_link_libraries(universe_climate_manifest_test PRIVATE latticewake_universe)

latticewake_test(physics_time_causality_test tests/physics/time_causality_test.cpp)
target_link_libraries(physics_time_causality_test PRIVATE latticewake_physics)

latticewake_test(physics_dynamics_contract_v1_test
  tests/physics/dynamics/contracts/dynamics_contract_v1_test.cpp)
target_link_libraries(physics_dynamics_contract_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_tick_adapter_v1_test
  tests/physics/dynamics/integration/physics_tick_adapter_v1_test.cpp)
target_link_libraries(physics_tick_adapter_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_f0_tick_proposal_v1_test
  tests/physics/dynamics/integration/f0/v1/d4_rigid_contact_tick_proposal_f0_v1_test.cpp)
target_link_libraries(physics_f0_tick_proposal_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_d4_rigid_contact_solver_v1_test
  tests/physics/dynamics/solver/d4_rigid_contact_solver_v1_test.cpp)
target_link_libraries(physics_d4_rigid_contact_solver_v1_test PRIVATE latticewake_physics)

latticewake_test(matter_registry_v1_test
  tests/physics/matter/registry/v1/matter_registry_v1_test.cpp)
target_link_libraries(matter_registry_v1_test PRIVATE latticewake_matter_registry_v1)

latticewake_test(isotope_decay_contract_v1_test
  tests/physics/matter/decay/v1/isotope_decay_contract_v1_test.cpp)
target_link_libraries(isotope_decay_contract_v1_test
  PRIVATE latticewake_isotope_decay_v1)

latticewake_test(material_decay_runtime_v1_test
  tests/physics/matter/decay/runtime/v1/material_decay_runtime_v1_test.cpp)
target_link_libraries(material_decay_runtime_v1_test
  PRIVATE latticewake_material_decay_runtime_v1)

latticewake_test(material_surrogate_contract_v1_test
  tests/intelligence/materials/v1/material_surrogate_contract_v1_test.cpp)
target_link_libraries(material_surrogate_contract_v1_test
  PRIVATE latticewake_material_surrogate_v1)

latticewake_test(karma_faction_consequence_v1_test
  tests/society/consequence/v1/karma_faction_consequence_v1_test.cpp
  $<TARGET_OBJECTS:latticewake_karma_consequence_v1_test_impl>)
target_include_directories(karma_faction_consequence_v1_test PRIVATE src)
target_compile_definitions(karma_faction_consequence_v1_test PRIVATE
  LATTICEWAKE_CONSEQUENCE_TEST_ONLY=1)

latticewake_test(karma_faction_consequence_capacity_low_stack_test
  tests/society/consequence/v1/karma_faction_consequence_capacity_low_stack_test.cpp
  $<TARGET_OBJECTS:latticewake_karma_consequence_v1_test_impl>)
target_include_directories(karma_faction_consequence_capacity_low_stack_test
  PRIVATE src)
target_compile_definitions(karma_faction_consequence_capacity_low_stack_test
  PRIVATE LATTICEWAKE_CONSEQUENCE_TEST_ONLY=1)

latticewake_test(karma_faction_consequence_external_caller_negative_test
  tests/society/consequence/v1/karma_faction_consequence_external_caller_negative_test.cpp)
target_include_directories(karma_faction_consequence_external_caller_negative_test
  PRIVATE src)
target_link_libraries(karma_faction_consequence_external_caller_negative_test
  PRIVATE latticewake_karma_consequence_v1)

latticewake_test(physics_quantum_contract_v1_test
  tests/physics/quantum/contracts/quantum_contract_v1_test.cpp)
target_link_libraries(physics_quantum_contract_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_quantum_scalar_v1_test
  tests/physics/quantum/solvers/quantum_scalar_v1_test.cpp)
target_link_libraries(physics_quantum_scalar_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_quantum_many_body_v1_test
  tests/physics/quantum/many_body/quantum_many_body_v1_test.cpp)
target_link_libraries(physics_quantum_many_body_v1_test PRIVATE latticewake_physics)

latticewake_test(physics_climate_evolution_test ../tests/physics/climate/climate_evolution_test.cpp)
target_link_libraries(physics_climate_evolution_test PRIVATE latticewake_physics)

latticewake_test(gameplay_climate_test
  tests/gameplay/climate/climate_gameplay_test.cpp)
target_link_libraries(gameplay_climate_test PRIVATE latticewake_gameplay_climate)

latticewake_test(d5_route_climate_test
  tests/gameplay/climate/d5_route_climate_test.cpp)
target_link_libraries(d5_route_climate_test PRIVATE latticewake_gameplay_climate)

latticewake_test(gameplay_d4_counterfold_audit_test
  tests/gameplay/encounter/d4_counterfold_audit_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(gameplay_d4_counterfold_audit_test
  PRIVATE latticewake_gameplay_encounter latticewake_content_catalog)

latticewake_test(persistence_artifact_test
  tests/persistence/artifact_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(persistence_artifact_test
  PRIVATE latticewake_persistence latticewake_sim latticewake_content_catalog)

latticewake_test(persistence_d4_to_d5_migration_test
  tests/persistence/migrations/d4_to_d5_test.cpp)
target_link_libraries(persistence_d4_to_d5_migration_test
  PRIVATE latticewake_persistence latticewake_universe)

latticewake_test(persistence_high_dimension_migration_test
  tests/persistence/migrations/high_dimensions/high_dimension_migration_test.cpp)
target_link_libraries(persistence_high_dimension_migration_test
  PRIVATE latticewake_persistence latticewake_universe)

latticewake_test(persistence_atomic_store_test
  tests/persistence/atomic_store/atomic_store_test.cpp)
target_link_libraries(persistence_atomic_store_test PRIVATE latticewake_persistence)

latticewake_test(profile_metadata_codec_v3_test
  tests/persistence/profile_metadata/profile_metadata_codec_v3_test.cpp)
target_link_libraries(profile_metadata_codec_v3_test PRIVATE latticewake_persistence)

latticewake_test(replay_player_v1_test
  tests/persistence/replay_player_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(replay_player_v1_test
  PRIVATE latticewake_persistence latticewake_sim latticewake_content_catalog)

latticewake_test(replay_player_v1_c_test
  tests/interop/replay_player_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(replay_player_v1_c_test PRIVATE include src)
target_link_libraries(replay_player_v1_c_test
  PRIVATE arena_replay_player_v1_c latticewake_persistence latticewake_sim
          latticewake_content_catalog)

latticewake_test(atomic_store_v1_c_test
  tests/interop/atomic_store_v1_test.cpp)
target_include_directories(atomic_store_v1_c_test PRIVATE include src)
target_link_libraries(atomic_store_v1_c_test
  PRIVATE arena_atomic_store_v1_c latticewake_persistence latticewake_sim)

latticewake_test(d6_atomic_store_v1_test
  tests/persistence/atomic_store/d6_atomic_store_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d6_atomic_store_v1_test
  PRIVATE latticewake_d6_atomic_store_v1 latticewake_content_catalog)

latticewake_test(d6_atomic_store_v1_header_test
  tests/interop/d6_atomic_store_v1_header_test.c)
target_include_directories(d6_atomic_store_v1_header_test PRIVATE include)

latticewake_test(d6_atomic_store_v1_c_test
  tests/interop/d6_atomic_store_v1_test.cpp)
target_include_directories(d6_atomic_store_v1_c_test PRIVATE include src)
target_link_libraries(d6_atomic_store_v1_c_test
  PRIVATE arena_d6_atomic_store_v1_c latticewake_d6_atomic_store_v1)

latticewake_test(lattice_scheduler_test tests/hpc/lattice_scheduler_test.cpp)
target_link_libraries(lattice_scheduler_test PRIVATE latticewake_hpc)

latticewake_test(adaptive_resource_envelope_v1_test
  tests/hpc/runtime/adaptive_resource_envelope_v1_test.cpp)
target_link_libraries(adaptive_resource_envelope_v1_test PRIVATE latticewake_hpc)

latticewake_test(content_catalog_test
  tests/content/catalog/catalog_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(content_catalog_test PRIVATE latticewake_content_catalog)

latticewake_test(content_overlay_v2_test
  tests/content/catalog/overlay_v2_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(content_overlay_v2_test
  PRIVATE latticewake_content_overlay_v2 latticewake_content_catalog)

latticewake_test(d5_receipt_loader_test
  tests/content/runtime/d5_receipt_loader_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d5_receipt_loader_test
  PRIVATE latticewake_content_overlay_v2 latticewake_content_catalog)

latticewake_test(content_binding_test
  tests/content/binding/binding_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(content_binding_test
  PRIVATE latticewake_content_binding latticewake_content_catalog)

latticewake_test(content_cooker_test
  tests/content/cooker/cooked_reader_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(content_cooker_test
  PRIVATE latticewake_content_cooker latticewake_content_catalog)

latticewake_test(content_runtime_receipt_loader_test
  tests/content/runtime/receipt_loader_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(content_runtime_receipt_loader_test
  PRIVATE latticewake_content_runtime latticewake_content_cooker
          latticewake_content_catalog)

latticewake_test(mixed_seven_reader_v1_test
  tests/content/mixed_v2/mixed_seven_reader_v1_test.cpp)
target_link_libraries(mixed_seven_reader_v1_test
  PRIVATE latticewake_content_mixed_v2)
set_tests_properties(mixed_seven_reader_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(mixed_seven_binding_v1_test
  tests/content/mixed_v2/binding/mixed_seven_binding_v1_test.cpp)
target_link_libraries(mixed_seven_binding_v1_test
  PRIVATE latticewake_content_mixed_v2_binding)
set_tests_properties(mixed_seven_binding_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(mixed_seven_bootstrap_assembler_v1_test
  tests/sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1_test.cpp)
target_link_libraries(mixed_seven_bootstrap_assembler_v1_test
  PRIVATE latticewake_mixed_seven_bootstrap_v2)
set_tests_properties(mixed_seven_bootstrap_assembler_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(mixed_seven_bootstrap_v1_test
  tests/interop/mixed_seven_bootstrap_v1_test.cpp
  src/interop/mixed_seven_bootstrap_v1.cpp)
target_include_directories(mixed_seven_bootstrap_v1_test PRIVATE include src)
target_link_libraries(mixed_seven_bootstrap_v1_test PRIVATE
  latticewake_mixed_seven_production_factory_v1 arena_simulation_c
  arena_mixed_seven_semantic_v1_c)
set_tests_properties(mixed_seven_bootstrap_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(roster_codex_reader_v1_test
  tests/content/roster_codex/v1/roster_codex_reader_v1_test.cpp)
target_link_libraries(roster_codex_reader_v1_test
  PRIVATE latticewake_content_roster_codex_v1)
set_tests_properties(roster_codex_reader_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(enemy_champion_codex_reader_v1_test
  tests/content/enemy_codex/v1/enemy_champion_codex_reader_v1_test.cpp)
target_link_libraries(enemy_champion_codex_reader_v1_test
  PRIVATE latticewake_content_enemy_codex_v1)
set_tests_properties(enemy_champion_codex_reader_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(roster_codex_binding_v1_test
  tests/content/roster_codex/v1/binding/roster_codex_binding_v1_test.cpp)
target_link_libraries(roster_codex_binding_v1_test
  PRIVATE latticewake_content_roster_codex_v1_binding)
set_tests_properties(roster_codex_binding_v1_test PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

latticewake_test(spectral_stream_test
  tests/codec/spectral/spectral_stream_test.cpp)
target_link_libraries(spectral_stream_test PRIVATE latticewake_spectral_codec)

latticewake_test(mobius_topology_v1_test
  tests/codec/mobius/mobius_topology_v1_test.cpp)
target_link_libraries(mobius_topology_v1_test PRIVATE latticewake_spectral_codec)

latticewake_test(lsc_spectral_transform_v1_test
  tests/codec/transform/lsc_spectral_transform_v1_test.cpp)
target_link_libraries(lsc_spectral_transform_v1_test
  PRIVATE latticewake_spectral_codec)

latticewake_test(lsc_container_v2_test
  tests/codec/bitstream/lsc_container_v2_test.cpp)
target_link_libraries(lsc_container_v2_test PRIVATE latticewake_spectral_codec)

latticewake_test(lsc_container_v2_reference_decoder_conformance
  ../tests/codec/conformance/reference/lsc_container_v2_reference_decoder.cpp
  ../tests/codec/conformance/lsc_container_v2_reference_decoder_test.cpp)
target_include_directories(lsc_container_v2_reference_decoder_conformance
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tests/codec/conformance)

latticewake_test(lsc_container_v2_differential_test
  tests/codec/bitstream/lsc_container_v2_differential_test.cpp
  ../tests/codec/conformance/reference/lsc_container_v2_reference_decoder.cpp)
target_include_directories(lsc_container_v2_differential_test
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tests/codec/conformance)
target_link_libraries(lsc_container_v2_differential_test
  PRIVATE latticewake_spectral_codec)

latticewake_test(spatial_audio_test
  tests/audio/spatial/spatial_audio_test.cpp)
target_link_libraries(spatial_audio_test PRIVATE latticewake_audio_spatial)

latticewake_test(spatial_audio_adapter_test
  tests/audio/runtime/spatial_audio_adapter_test.cpp)
target_link_libraries(spatial_audio_adapter_test PRIVATE latticewake_audio_runtime)

latticewake_test(semantic_audio_bridge_v1_test
  tests/audio/runtime/semantic_audio_bridge_v1_test.cpp)
target_link_libraries(semantic_audio_bridge_v1_test
  PRIVATE latticewake_semantic_audio_v1)

latticewake_test(wave_transport_v1_test
  tests/physics/transport/waves/v1/wave_transport_v1_test.cpp)
target_link_libraries(wave_transport_v1_test
  PRIVATE latticewake_wave_transport_v1)

latticewake_test(acoustic_law_transport_v2_test
  tests/physics/transport/acoustics/v2/acoustic_law_transport_v2_test.cpp)
target_link_libraries(acoustic_law_transport_v2_test
  PRIVATE latticewake_acoustic_law_transport_v2)

latticewake_test(acoustic_transport_adapter_v1_test
  tests/audio/runtime/acoustic_v2/acoustic_transport_adapter_v1_test.cpp)
target_link_libraries(acoustic_transport_adapter_v1_test
  PRIVATE latticewake_acoustic_transport_adapter_v1)

latticewake_test(universe_audio_generator_v1_test
  tests/audio/generation/universe/v1/universe_audio_generator_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(universe_audio_generator_v1_test
  PRIVATE latticewake_universe_audio_generator_v1 latticewake_content_catalog)

latticewake_test(training_selfplay_test
  tests/training/selfplay/training_factory_test.cpp)
target_link_libraries(training_selfplay_test PRIVATE latticewake_training_selfplay)

latticewake_test(roster_training_contract_v1_test
  tests/training/roster/v1/roster_training_contract_v1_test.cpp)
target_link_libraries(roster_training_contract_v1_test
  PRIVATE latticewake_roster_training_v1)

latticewake_test(d4_training_capture_test
  tests/training/capture/d4_training_capture_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d4_training_capture_test PRIVATE latticewake_training_capture)

latticewake_test(ai_policy_test tests/ai/policy/policy_test.cpp)
target_link_libraries(ai_policy_test PRIVATE latticewake_ai_policy)

latticewake_test(d4_doctrine_pack_test
  tests/ai/doctrines/d4_doctrine_pack_test.cpp)
target_link_libraries(d4_doctrine_pack_test PRIVATE latticewake_ai_doctrines)

latticewake_test(ai_command_admission_test
  tests/sim/ai/command_admission_test.cpp)
target_link_libraries(ai_command_admission_test
  PRIVATE latticewake_ai_command_admission)

latticewake_test(ai_runtime_bridge_test
  tests/ai/runtime/d4_runtime_bridge_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(ai_runtime_bridge_test PRIVATE latticewake_ai_runtime)

latticewake_test(live_d4_tick_v6_test
  tests/ai/runtime/live_d4_tick_v6_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(live_d4_tick_v6_test PRIVATE include src)
target_link_libraries(live_d4_tick_v6_test
  PRIVATE arena_simulation_c latticewake_ai_runtime)

latticewake_test(canonical_actor_admission_test
  tests/sim/ai/canonical_actor_admission_test.cpp)
target_link_libraries(canonical_actor_admission_test PRIVATE latticewake_sim)

latticewake_test(projection_frame_test tests/projection/projection_frame_test.cpp)
target_link_libraries(projection_frame_test PRIVATE latticewake_projection)

latticewake_test(mixedseven_projection_v1_test
  tests/projection/mixedseven/v1/mixedseven_projection_v1_test.cpp)
target_link_libraries(mixedseven_projection_v1_test
  PRIVATE latticewake_mixedseven_projection_v1)

latticewake_test(d5_campaign_projection_test
  tests/projection/d5_campaign_projection_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d5_campaign_projection_test
  PRIVATE latticewake_d5_campaign_projection latticewake_content_catalog)

latticewake_test(render_core_test tests/render/core/render_core_test.cpp)
target_include_directories(render_core_test PRIVATE src/render/core)
target_link_libraries(render_core_test PRIVATE latticewake_render_core)

latticewake_test(lpal_v1_test tests/platform/lpal/lpal_v1_test.cpp)
target_link_libraries(lpal_v1_test PRIVATE latticewake_lpal_v1)

latticewake_test(adaptive_render_quality_v1_test
  tests/render/quality/adaptive/v1/adaptive_render_quality_v1_test.cpp)
target_link_libraries(adaptive_render_quality_v1_test
  PRIVATE latticewake_adaptive_render_quality_v1)

latticewake_test(cooked_asset_v1_test
  tests/render/assets/v1/cooked_asset_v1_test.cpp)
target_link_libraries(cooked_asset_v1_test
  PRIVATE latticewake_render_assets_v1)

latticewake_test(scene_packet_v1_test
  tests/render/core/scene_packet_v1_test.cpp)
target_link_libraries(scene_packet_v1_test
  PRIVATE latticewake_render_foundation_v1)

latticewake_test(render_graph_v2_test
  tests/render/core/render_graph_v2_test.cpp)
target_link_libraries(render_graph_v2_test
  PRIVATE latticewake_render_foundation_v1)

latticewake_test(scene3d_renderer_test
  tests/render/scene3d/scene3d_renderer_test.cpp)
target_link_libraries(scene3d_renderer_test PRIVATE latticewake_scene3d_render)

if(TARGET latticewake_vulkan_policy)
  latticewake_test(vulkan_backend_host_test
    tests/render/vulkan/vulkan_backend_host_test.cpp)
  target_link_libraries(vulkan_backend_host_test PRIVATE latticewake_vulkan_policy)
endif()

if(TARGET latticewake_scene3d_vulkan)
  latticewake_test(scene3d_vulkan_host_test
    tests/render/vulkan/scene3d_vulkan_test.cpp)
  target_link_libraries(scene3d_vulkan_host_test
    PRIVATE latticewake_scene3d_vulkan)
endif()

if(TARGET latticewake_vulkan_presentation_v1)
  latticewake_test(vulkan_presentation_v1_test
    tests/render/backends/vulkan/presentation/v1/presentation_v1_test.cpp)
  target_link_libraries(vulkan_presentation_v1_test
    PRIVATE latticewake_vulkan_presentation_v1)
endif()

# Proposal-only same-device composition evidence.  This target validates
# placement/resource claims but owns no Vulkan presentation or admission seam.
if(TARGET latticewake_lpal_v1)
  add_library(latticewake_vulkan_composition_v1 STATIC
    src/render/backends/vulkan/composition/v1/composition_v1.cpp)
  target_include_directories(latticewake_vulkan_composition_v1 PUBLIC src)
  target_link_libraries(latticewake_vulkan_composition_v1
    PUBLIC latticewake_lpal_v1)
  latticewake_warnings(latticewake_vulkan_composition_v1)

  latticewake_test(vulkan_composition_v1_test
    tests/render/backends/vulkan/composition/v1/composition_v1_test.cpp)
  target_link_libraries(vulkan_composition_v1_test
    PRIVATE latticewake_vulkan_composition_v1)

  if(LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS AND
     TARGET latticewake_scene_packet_vulkan_v1_spirv)
    add_executable(vulkan_composition_v1_device_test
      tests/render/backends/vulkan/composition/v1/composition_v1_device_test.cpp)
    latticewake_warnings(vulkan_composition_v1_device_test)
    target_link_libraries(vulkan_composition_v1_device_test
      PRIVATE latticewake_vulkan_composition_v1 Vulkan::Vulkan)
    add_dependencies(vulkan_composition_v1_device_test
      latticewake_scene_packet_vulkan_v1_spirv)
    add_test(NAME vulkan_composition_v1_device_test
      COMMAND vulkan_composition_v1_device_test
      "${LATTICEWAKE_SCENE_PACKET_V1_SPV}")
    set_tests_properties(vulkan_composition_v1_device_test
      PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()

if(TARGET latticewake_scene_packet_vulkan_v1_spirv)
  add_executable(scene_packet_vulkan_v1_contract_test
    tests/render/backends/vulkan/v1/scene_packet_backend_v1_contract_test.cpp)
  if(MSVC)
    target_compile_options(scene_packet_vulkan_v1_contract_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(scene_packet_vulkan_v1_contract_test PRIVATE -UNDEBUG)
  endif()
  latticewake_warnings(scene_packet_vulkan_v1_contract_test)
  target_link_libraries(scene_packet_vulkan_v1_contract_test
    PRIVATE latticewake_scene_packet_vulkan_v1)
  add_dependencies(scene_packet_vulkan_v1_contract_test
    latticewake_scene_packet_vulkan_v1_spirv)
  add_test(NAME scene_packet_vulkan_v1_contract_test COMMAND
    scene_packet_vulkan_v1_contract_test
    "${LATTICEWAKE_SCENE_PACKET_V1_SPV}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/backends/vulkan/v1/shader_identity_v1.manifest")
endif()

if(TARGET latticewake_vulkan_window_direct_v1)
  latticewake_test(vulkan_window_direct_v1_test
    tests/render/backends/vulkan/window_direct/v1/window_direct_v1_test.cpp
    $<TARGET_OBJECTS:latticewake_vulkan_window_direct_v1_test_impl>)
  target_compile_definitions(vulkan_window_direct_v1_test
    PRIVATE LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY=1)
  target_link_libraries(vulkan_window_direct_v1_test
    PRIVATE latticewake_scene_packet_vulkan_v1 latticewake_lpal_v1)

  latticewake_test(vulkan_window_direct_v1_external_negative_test
    tests/render/backends/vulkan/window_direct/v1/window_direct_v1_external_negative_test.cpp)
  target_link_libraries(vulkan_window_direct_v1_external_negative_test
    PRIVATE latticewake_vulkan_window_direct_v1)
endif()

if(TARGET latticewake_scene_packet_vulkan_v1_spirv AND
   LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS)
  add_executable(scene_packet_vulkan_v1_device_test
    tests/render/backends/vulkan/v1/scene_packet_backend_v1_device_test.cpp)
  if(MSVC)
    target_compile_options(scene_packet_vulkan_v1_device_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(scene_packet_vulkan_v1_device_test PRIVATE -UNDEBUG)
  endif()
  latticewake_warnings(scene_packet_vulkan_v1_device_test)
  target_link_libraries(scene_packet_vulkan_v1_device_test
    PRIVATE latticewake_scene_packet_vulkan_v1)
  add_dependencies(scene_packet_vulkan_v1_device_test
    latticewake_scene_packet_vulkan_v1_spirv
    latticewake_scene_packet_vulkan_v1_old_spirv)
  add_test(NAME scene_packet_vulkan_v1_device_test COMMAND
    scene_packet_vulkan_v1_device_test
    "${LATTICEWAKE_SCENE_PACKET_V1_SPV}"
    "${LATTICEWAKE_SCENE_PACKET_V1_OLD_SPV}")
endif()

if(TARGET latticewake_scene3d_spirv AND
   LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS)
  add_executable(scene3d_vulkan_device_test
    tests/render/vulkan/scene3d_vulkan_test.cpp)
  if(MSVC)
    target_compile_options(scene3d_vulkan_device_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(scene3d_vulkan_device_test PRIVATE -UNDEBUG)
  endif()
  latticewake_warnings(scene3d_vulkan_device_test)
  target_link_libraries(scene3d_vulkan_device_test
    PRIVATE latticewake_scene3d_vulkan)
  add_dependencies(scene3d_vulkan_device_test latticewake_scene3d_spirv)
  add_test(NAME scene3d_vulkan_device_test COMMAND
    scene3d_vulkan_device_test "${LATTICEWAKE_SCENE3D_SPV}")
endif()

if(TARGET latticewake_vulkan_presentation_v1 AND
   LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS)
  latticewake_test(vulkan_presentation_v1_device_test
    tests/render/backends/vulkan/presentation/v1/presentation_v1_device_test.cpp)
  target_link_libraries(vulkan_presentation_v1_device_test
    PRIVATE latticewake_vulkan_presentation_v1 Vulkan::Vulkan)
  set_tests_properties(vulkan_presentation_v1_device_test
    PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET latticewake_render_spirv AND
   LATTICEWAKE_ENABLE_VULKAN_DEVICE_TESTS)
  add_executable(vulkan_backend_device_test
    tests/render/vulkan/vulkan_backend_device_test.cpp)
  if(MSVC)
    target_compile_options(vulkan_backend_device_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(vulkan_backend_device_test PRIVATE -UNDEBUG)
  endif()
  latticewake_warnings(vulkan_backend_device_test)
  target_link_libraries(vulkan_backend_device_test
    PRIVATE latticewake_vulkan_policy Vulkan::Vulkan)
  add_dependencies(vulkan_backend_device_test latticewake_render_spirv)
  add_test(NAME vulkan_backend_device_test COMMAND
    vulkan_backend_device_test "${LATTICEWAKE_RECT_RASTER_SPV}")
endif()

latticewake_test(d4_slice_render_adapter_test
  tests/render/adapters/d4_slice_adapter_test.cpp)
target_link_libraries(d4_slice_render_adapter_test PRIVATE latticewake_d4_render_adapter)

latticewake_test(universe_d5_mandatory_axis_test
  tests/universe/progression/mandatory_axis_policy_test.cpp)
target_link_libraries(universe_d5_mandatory_axis_test PRIVATE latticewake_universe)

latticewake_test(universe_high_dimension_policy_test
  tests/universe/progression/high_dimensions/high_dimension_policy_test.cpp)
target_link_libraries(universe_high_dimension_policy_test
  PRIVATE latticewake_universe)

latticewake_test(universe_world_generator_test
  tests/universe/worldgen/world_generator_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(universe_world_generator_test
  PRIVATE latticewake_universe latticewake_content_catalog)

latticewake_test(high_dimension_world_substrate_v1_test
  tests/universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1_test.cpp)
target_link_libraries(high_dimension_world_substrate_v1_test
  PRIVATE latticewake_universe)

latticewake_test(d5_to_d6_production_v1_test
  tests/universe/progression/production/v1/d5_to_d6_production_v1_test.cpp)
target_link_libraries(d5_to_d6_production_v1_test
  PRIVATE latticewake_d6_production_v1 latticewake_universe)

latticewake_test(d6_progression_adapter_v1_test
  tests/sim/progression/d6/v1/d6_progression_adapter_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(d6_progression_adapter_v1_test
  PRIVATE latticewake_sim latticewake_migrations latticewake_d6_production_v1
          latticewake_universe latticewake_content_catalog)

latticewake_test(d6_verifier_token_registry_v1_test
  tests/sim/progression/d6/v1/verifier_token/verifier_token_registry_v1_test.cpp)
target_link_libraries(d6_verifier_token_registry_v1_test
  PRIVATE latticewake_sim latticewake_persistence latticewake_universe
          latticewake_d6_verifier_token_v1 Threads::Threads)

latticewake_test(d6_product_trust_composition_v1_test
  tests/sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(d6_product_trust_composition_v1_test PRIVATE src)
target_link_libraries(d6_product_trust_composition_v1_test
  PRIVATE latticewake_d6_product_trust_v1 latticewake_content_catalog
          Threads::Threads)

latticewake_test(d6_verifier_token_consumer_surface_v1_test
  tests/sim/progression/d6/v1/verifier_token/verifier_token_consumer_surface_v1_test.cpp)
target_include_directories(d6_verifier_token_consumer_surface_v1_test
  PRIVATE src)

latticewake_test(d6_native_trust_service_v1_test
  tests/sim/progression/d6/v1/trust_service/d6_native_trust_service_v1_test.cpp
  src/content/catalog/d4_fixture.cpp
  $<TARGET_OBJECTS:latticewake_d6_native_trust_service_v1_test_impl>)
target_include_directories(d6_native_trust_service_v1_test PRIVATE src)
target_link_libraries(d6_native_trust_service_v1_test
  PRIVATE latticewake_sim latticewake_migrations latticewake_d6_production_v1
          latticewake_universe latticewake_content_catalog)

latticewake_test(procedural_candidate_manifest_v1_test
  tests/universe/worldgen/observatory/snapshot/procedural_candidate_manifest_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(procedural_candidate_manifest_v1_test
  PRIVATE latticewake_procedural_observatory latticewake_content_catalog)

latticewake_test(procedural_generation_manifest_v1_test
  tests/generation/manifest/v1/procedural_generation_manifest_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(procedural_generation_manifest_v1_test
  PRIVATE latticewake_generation_manifest_v1 latticewake_content_catalog)

latticewake_test(phenomenon_presentation_witness_v1_test
  tests/presentation/phenomena/v1/phenomenon_presentation_witness_v1_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_link_libraries(phenomenon_presentation_witness_v1_test
  PRIVATE latticewake_phenomenon_presentation_v1 latticewake_content_catalog)

latticewake_test(d6_projection_contract_v1_test
  tests/projection/d6/v1/d6_projection_contract_v1_test.cpp)
target_link_libraries(d6_projection_contract_v1_test
  PRIVATE latticewake_d6_projection_contract_v1)

latticewake_test(rgba_capture_analysis_v1_test
  tests/render/capture/rgba_capture_analysis_v1_test.cpp)
target_link_libraries(rgba_capture_analysis_v1_test
  PRIVATE latticewake_render_capture)

latticewake_test(rgba_png_writer_v1_test
  tests/render/capture/png/rgba_png_writer_v1_test.cpp)
target_link_libraries(rgba_png_writer_v1_test
  PRIVATE latticewake_render_capture)

latticewake_test(simulation_c_api_test tests/interop/simulation_c_api_test.c)
target_include_directories(simulation_c_api_test PRIVATE include)
target_link_libraries(simulation_c_api_test PRIVATE arena_simulation_c)
set_target_properties(simulation_c_api_test PROPERTIES LINKER_LANGUAGE CXX)

latticewake_test(d5_projection_v1_test tests/interop/d5_projection_v1_test.cpp)
target_include_directories(d5_projection_v1_test PRIVATE include src)
target_link_libraries(d5_projection_v1_test
  PRIVATE arena_d5_projection_v1_c latticewake_d5_campaign_projection)

latticewake_test(simulation_c_api_parity_test
  tests/interop/simulation_c_api_parity_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(simulation_c_api_parity_test PRIVATE include src)
target_link_libraries(simulation_c_api_parity_test
  PRIVATE arena_simulation_c latticewake_sim latticewake_persistence)

latticewake_test(persistence_v5_c_test tests/interop/persistence_v5_test.c)
target_include_directories(persistence_v5_c_test PRIVATE include)
target_link_libraries(persistence_v5_c_test PRIVATE arena_persistence_v5_c)
set_target_properties(persistence_v5_c_test PROPERTIES LINKER_LANGUAGE CXX)

latticewake_test(persistence_v5_test tests/interop/persistence_v5_test.cpp)
target_include_directories(persistence_v5_test PRIVATE include src)
target_link_libraries(persistence_v5_test
  PRIVATE arena_persistence_v5_c latticewake_persistence latticewake_sim)

latticewake_test(scene3d_v5_test
  tests/interop/scene3d_v5_test.c
  tests/interop/scene3d_v5_test.cpp)
target_include_directories(scene3d_v5_test PRIVATE include src)
target_link_libraries(scene3d_v5_test
  PRIVATE arena_scene3d_v5_c latticewake_projection)
set_target_properties(scene3d_v5_test PROPERTIES LINKER_LANGUAGE CXX)

latticewake_test(scene3d_gpu_primary_v1_host_test
  tests/interop/gpu_primary/v1/scene3d_gpu_primary_v1_test.cpp)
target_include_directories(scene3d_gpu_primary_v1_host_test PRIVATE include src)
target_link_libraries(scene3d_gpu_primary_v1_host_test
  PRIVATE arena_scene3d_v5_c latticewake_projection)

latticewake_test(bootstrap_v6_test
  tests/interop/bootstrap_v6_test.cpp
  src/content/catalog/d4_fixture.cpp)
target_include_directories(bootstrap_v6_test PRIVATE include src)
target_link_libraries(bootstrap_v6_test
  PRIVATE arena_bootstrap_v6_c latticewake_content_catalog)
set_target_properties(bootstrap_v6_test PROPERTIES LINKER_LANGUAGE CXX)

latticewake_test(bootstrap_v6_c_test tests/interop/bootstrap_v6_test.c)
target_include_directories(bootstrap_v6_c_test PRIVATE include)
target_link_libraries(bootstrap_v6_c_test PRIVATE arena_bootstrap_v6_c)
set_target_properties(bootstrap_v6_c_test PROPERTIES LINKER_LANGUAGE CXX)

find_program(LATTICEWAKE_NODE_EXECUTABLE NAMES node nodejs)
if(BUILD_TESTING AND LATTICEWAKE_NODE_EXECUTABLE)
  add_test(
    NAME nuclear_decay_pack_cooker_test
    COMMAND "${LATTICEWAKE_NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../tests/physics/nuclear/decay_pack.test.mjs")
  set_tests_properties(nuclear_decay_pack_cooker_test PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif()

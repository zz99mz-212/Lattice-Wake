#pragma once

// The source-local UNV-007 lifecycle contract is owned by actors/population.
// This forwarding header gives future simulation consumers an explicit, narrow
// include path without creating a second lifecycle authority.
#include "actors/population/population_lifecycle_v1.hpp"

namespace latticewake::sim::actors::lifecycle {
using ::latticewake::actors::population::AggregatePopulationCellV1;
using ::latticewake::actors::population::PopulationEventKindV1;
using ::latticewake::actors::population::PopulationEventReceiptV1;
using ::latticewake::actors::population::PopulationEventV1;
using ::latticewake::actors::population::PopulationInitializeRequestV1;
using ::latticewake::actors::population::PopulationLifecycleStateV1;
using ::latticewake::actors::population::PopulationStatusV1;
using ::latticewake::actors::population::ResidentLifecycleV1;
using ::latticewake::actors::population::ResidentRecordV1;
using ::latticewake::actors::population::apply_population_event;
using ::latticewake::actors::population::initialize_population;
using ::latticewake::actors::population::seal_population_state;
using ::latticewake::actors::population::validate_population_state;
} // namespace latticewake::sim::actors::lifecycle

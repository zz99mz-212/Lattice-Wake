#include "universe/topology/seam_registry.hpp"

namespace latticewake::universe {

const SeamDefinition* SeamRegistry::find(std::uint64_t seam_id) const noexcept {
  for (std::size_t index = 0; index < size_; ++index) {
    if (seams_[index].id == seam_id) {
      return &seams_[index];
    }
  }
  return nullptr;
}

SeamRegistryStatus SeamRegistry::validate_endpoints(
    const SeamDefinition& seam) const noexcept {
  if (topology_ == nullptr ||
      validate_seam(topology_->schema(), seam) != SeamStatus::Valid) {
    return SeamRegistryStatus::InvalidSeam;
  }
  const auto* source = topology_->find_node(seam.source_node_id);
  const auto* destination = topology_->find_node(seam.destination_node_id);
  if (source == nullptr || destination == nullptr) {
    return SeamRegistryStatus::MissingEndpoint;
  }
  if (source->coordinate != seam.source_surface) {
    return SeamRegistryStatus::SourceNodeMismatch;
  }
  Coordinate resolved;
  if (apply_transform(topology_->schema(), seam.transform, source->coordinate,
                      resolved) != SeamStatus::Valid ||
      resolved != destination->coordinate) {
    return SeamRegistryStatus::DestinationNodeMismatch;
  }
  return SeamRegistryStatus::Valid;
}

SeamRegistryStatus SeamRegistry::append(const SeamDefinition& seam) noexcept {
  if (find(seam.id) != nullptr) {
    return SeamRegistryStatus::DuplicateIdentity;
  }
  if (size_ == seams_.size()) {
    return SeamRegistryStatus::CapacityExceeded;
  }
  seams_[size_++] = seam;
  return SeamRegistryStatus::Valid;
}

SeamRegistryStatus SeamRegistry::admit_reciprocal_pair(
    const SeamDefinition& forward, const SeamDefinition& inverse) noexcept {
  if (size_ > seams_.size() - 2U) {
    return SeamRegistryStatus::CapacityExceeded;
  }
  if (forward.id == inverse.id || find(forward.id) != nullptr ||
      find(inverse.id) != nullptr) {
    return SeamRegistryStatus::DuplicateIdentity;
  }
  if (forward.inverse_id != inverse.id || inverse.inverse_id != forward.id ||
      forward.one_way_law_id != 0 || inverse.one_way_law_id != 0) {
    return SeamRegistryStatus::InverseIdentityMismatch;
  }
  const auto forward_status = validate_endpoints(forward);
  if (forward_status != SeamRegistryStatus::Valid) {
    return forward_status;
  }
  const auto inverse_status = validate_endpoints(inverse);
  if (inverse_status != SeamRegistryStatus::Valid) {
    return inverse_status;
  }
  if (forward.source_node_id != inverse.destination_node_id ||
      forward.destination_node_id != inverse.source_node_id) {
    return SeamRegistryStatus::InverseEndpointMismatch;
  }
  SignedPermutationTransform expected_inverse;
  if (inverse_transform(topology_->schema(), forward.plane, forward.transform,
                        expected_inverse) != SeamStatus::Valid ||
      inverse.transform != expected_inverse || inverse.plane != forward.plane) {
    return SeamRegistryStatus::InverseTransformMismatch;
  }
  // Pair admission is atomic because all validation and capacity checks occur
  // before either fixed record is written.
  seams_[size_] = forward;
  seams_[size_ + 1U] = inverse;
  size_ += 2U;
  return SeamRegistryStatus::Valid;
}

SeamRegistryStatus SeamRegistry::admit_one_way(
    const SeamDefinition& seam) noexcept {
  if (seam.inverse_id != 0 || seam.one_way_law_id == 0) {
    return SeamRegistryStatus::InverseIdentityMismatch;
  }
  const auto status = validate_endpoints(seam);
  return status == SeamRegistryStatus::Valid ? append(seam) : status;
}

SeamRegistryStatus SeamRegistry::validate_reference(
    std::uint64_t seam_id) const noexcept {
  const auto* seam = find(seam_id);
  if (seam == nullptr) {
    return SeamRegistryStatus::MissingInverse;
  }
  if (seam->inverse_id == 0) {
    return seam->one_way_law_id != 0 ? SeamRegistryStatus::Valid
                                     : SeamRegistryStatus::MissingInverse;
  }
  const auto* inverse = find(seam->inverse_id);
  if (inverse == nullptr) {
    return SeamRegistryStatus::MissingInverse;
  }
  return inverse->inverse_id == seam->id ? SeamRegistryStatus::Valid
                                         : SeamRegistryStatus::InverseIdentityMismatch;
}

}  // namespace latticewake::universe

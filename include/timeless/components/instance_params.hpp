#pragma once
#include <glm/glm.hpp>

#include "timeless/components/component.hpp"

// Per-entity data for an instanced model's shader: the aModelParams attribute
// (RenderingSystem::prepare_instanced_models).
//
// Entities that draw the same model share one Model, and instancing groups
// them by it, so Model::params is the same for every instance of a model.
// This component gives each entity its own: when an entity has one, its value
// is uploaded instead of Model::params. The engine gives it no meaning; the
// game's shader decides what the four floats are. The instance data is only
// rebuilt by prepare_instanced_models, so call that again after changing it.
class InstanceParams : public Component {
public:
  glm::vec4 value = glm::vec4(0.0f);
};

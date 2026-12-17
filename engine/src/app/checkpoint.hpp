#pragma once
#include <functional>
namespace obskur {
class Engine;
// A development checkpoint is local to the same scene. A topology change requests the
// portable save path instead of applying old Box2D ids to a different world.
std::function<bool()> checkpoint(Engine& engine);
} // namespace obskur

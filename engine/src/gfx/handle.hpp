#pragma once

// RAII ownership of GL object names (ARCHITECTURE.md §6.4). Every GL object the engine creates
// lives in a Handle, so it is deleted exactly once, never leaks, and cannot be copied. Deleting
// an object also drops it from the state cache (gfx/state.hpp): GL unbinds a deleted object, and
// a later object may reuse its name.
//
// gfx assumes one GL context per process at a time (the engine's window). Handles must be
// destroyed while that context is current.

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace obskur::gfx {

enum class ObjectKind : std::uint8_t { Buffer, VertexArray, Texture, Framebuffer, Shader, Program };
inline constexpr std::size_t kObjectKindCount = 6;

const char* objectKindName(ObjectKind kind);

// GL objects of a kind that are alive right now, for leak checks and the debug overlay.
std::size_t liveObjectCount(ObjectKind kind);

namespace detail {
void countCreated(ObjectKind kind);
// Deletes the object, forgets it in the state cache and counts it.
void destroyObject(ObjectKind kind, std::uint32_t id);
} // namespace detail

// A move-only owner of one GL object name; 0 means empty.
template <ObjectKind Kind>
class Handle {
public:
    Handle() = default;
    // Takes ownership of a name that was just created (glGen*, glCreate*).
    explicit Handle(std::uint32_t id) : id_(id) {
        if (id_ != 0) detail::countCreated(Kind);
    }
    ~Handle() { reset(); }

    Handle(Handle&& other) noexcept : id_(std::exchange(other.id_, 0)) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            id_ = std::exchange(other.id_, 0);
        }
        return *this;
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    std::uint32_t id() const { return id_; }
    explicit operator bool() const { return id_ != 0; }

    // Deletes the object now and leaves the handle empty.
    void reset() {
        if (id_ != 0) detail::destroyObject(Kind, std::exchange(id_, 0));
    }

private:
    std::uint32_t id_ = 0;
};

} // namespace obskur::gfx

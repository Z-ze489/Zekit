#pragma once
/// @brief Cross-platform registry mapping resource IDs to embedded image bytes.
/// Register before first lookup;
/// the table stores raw pointers without copying or owning them, so data must live until process exit.
/// Re-registering an ID overrides the earlier entry. Registration and lookup are both locked.

#include <cstddef>

namespace Kit {

    /// @brief A read-only view of resource bytes (does not own them)
    struct EmbeddedResource {
        const void* data = nullptr;   /// < First byte; nullptr = not found
        std::size_t size = 0;         /// < Byte count

        explicit operator bool() const noexcept { return data != nullptr && size > 0; }
    };

    /// @brief Registers an embedded resource; a later registration with the same ID overrides an earlier one.
    /// @param data Must live until process exit (pass a static array).
    /// Silently ignored when id <= 0, data == nullptr, or size == 0; treat as unregistered if it cannot be fetched.
    void RegisterEmbeddedResource(int id, const void* data, std::size_t size);

    /// @brief Looks up a resource by ID
    /// @return `{data, size}` if found, otherwise `{nullptr, 0}` (`if (r)` checks for empty)
    /// The returned view is valid only until the next registration;
    /// the pointer itself points to caller-provided static data.
    EmbeddedResource FindEmbeddedResource(int id);

} // namespace Kit

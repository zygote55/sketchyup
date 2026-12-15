#pragma once
#include <stdexcept>

namespace sketchy {
// Transaction callers can distinguish a lock from an invalid geometric input
// without parsing or forwarding the native editor's diagnostic text.
class LockedEntityError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};
} // namespace sketchy

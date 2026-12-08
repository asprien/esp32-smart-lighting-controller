#pragma once

#include <cstdint>

namespace final_gate {

// A scheduled alarm has exactly one terminal outcome, unless it is pending.
struct Counts {
  std::uint32_t scheduled;
  std::uint32_t started;
  std::uint32_t completed;
  std::uint32_t cancelled;
  std::uint32_t aborted;
  bool pending;
  bool high;
};

inline bool consistent(const Counts& c) {
  return c.scheduled == c.completed + c.cancelled + c.aborted + (c.pending ? 1U : 0U) &&
         c.started == c.completed + c.aborted + (c.pending && c.high ? 1U : 0U) &&
         (!c.high || c.pending);
}

}  // namespace final_gate

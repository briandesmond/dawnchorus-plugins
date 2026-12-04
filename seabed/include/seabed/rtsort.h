#pragma once
// A stable sort that never allocates, for the audio thread.
//
// std::stable_sort asks for a temporary buffer, and whether it does depends on
// the standard library and on how many elements there are: libc++ skips it
// below 128, libstdc++ never does. So the same code passed the allocation test
// on a Mac and failed it on Linux, and would fail on a Mac too the day a block
// held more notes. A block's events are few and arrive nearly in order, which
// is insertion sort's best case.
#include <utility>

namespace seabed {

template <class It, class Less>
void insertionSortStable(It first, It last, Less less) {
  if (first == last) return;
  for (It i = first + 1; i != last; ++i) {
    auto v = std::move(*i);
    It j = i;
    // Strictly less, so equal elements keep their order.
    while (j != first && less(v, *(j - 1))) { *j = std::move(*(j - 1)); --j; }
    *j = std::move(v);
  }
}

}  // namespace seabed

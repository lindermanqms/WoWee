#pragma once

#include <cstddef>
#include <utility>
#include <vector>

namespace wowee {
namespace rendering {

/// Takes every item that matches out of `items`, and its counterpart out of
/// `parallel`, in one pass that keeps the order of the rest. `drop` is called
/// once for each item on its way out. The two must be the same length.
///
/// By index, with nothing held across a change of size: an end() read before an
/// erase and used after it walks into what the erase left behind.
template <typename Item, typename Other, typename Matches, typename Drop>
size_t eraseParallel(std::vector<Item>& items, std::vector<Other>& parallel,
                     Matches matches, Drop drop) {
    size_t kept = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        if (matches(items[i])) {
            drop(items[i]);
            continue;
        }
        if (kept != i) {
            items[kept] = std::move(items[i]);
            parallel[kept] = std::move(parallel[i]);
        }
        ++kept;
    }
    const size_t removed = items.size() - kept;
    items.erase(items.begin() + static_cast<std::ptrdiff_t>(kept), items.end());
    parallel.erase(parallel.begin() + static_cast<std::ptrdiff_t>(kept), parallel.end());
    return removed;
}

} // namespace rendering
} // namespace wowee

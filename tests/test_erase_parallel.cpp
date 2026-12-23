// Taking a tile's chunks out of the list of all of them.
//
// The first version read end() in the same call that erased, so the search for
// a second run went on past the new end. When the tile was among the last ones
// loaded, what lay there was stale copies of its own chunks: they were destroyed
// again, then the live ones behind them, then whatever memory came next.
#include <catch_amalgamated.hpp>
#include "rendering/erase_parallel.hpp"

#include <vector>

using wowee::rendering::eraseParallel;

namespace {
struct Chunk {
    int tile;
    int id;
};

struct Result {
    std::vector<int> left;      // ids still listed
    std::vector<int> parallel;  // the other list, which holds the same ids
    std::vector<int> dropped;
    size_t removed = 0;
};

/// One chunk per entry of `tiles`, numbered in order.
Result removeTile(const std::vector<int>& tiles, int tile) {
    std::vector<Chunk> chunks;
    Result r;
    for (int t : tiles) {
        const int id = static_cast<int>(chunks.size());
        chunks.push_back({t, id});
        r.parallel.push_back(id);
    }
    r.removed = eraseParallel(
        chunks, r.parallel, [tile](const Chunk& c) { return c.tile == tile; },
        [&r](const Chunk& c) { r.dropped.push_back(c.id); });
    for (const Chunk& c : chunks) r.left.push_back(c.id);
    return r;
}
} // namespace

TEST_CASE("The last tile goes once and nothing after it", "[terrain][erase]") {
    const Result r = removeTile({1, 1, 2, 2, 2}, 2);
    CHECK(r.dropped == std::vector<int>{2, 3, 4});
    CHECK(r.left == std::vector<int>{0, 1});
    CHECK(r.parallel == r.left);
    CHECK(r.removed == 3);
}

TEST_CASE("A tile with fewer chunks behind it than its own", "[terrain][erase]") {
    const Result r = removeTile({1, 2, 2, 2, 3}, 2);
    CHECK(r.dropped == std::vector<int>{1, 2, 3});
    CHECK(r.left == std::vector<int>{0, 4});
    CHECK(r.parallel == r.left);
}

TEST_CASE("A tile in several runs keeps the order of the rest", "[terrain][erase]") {
    const Result r = removeTile({2, 1, 2, 3, 3, 2, 1}, 2);
    CHECK(r.dropped == std::vector<int>{0, 2, 5});
    CHECK(r.left == std::vector<int>{1, 3, 4, 6});
    CHECK(r.parallel == r.left);
}

TEST_CASE("Nothing to take, or everything", "[terrain][erase]") {
    CHECK(removeTile({1, 3}, 2).removed == 0);
    CHECK(removeTile({1, 3}, 2).left == std::vector<int>{0, 1});
    CHECK(removeTile({}, 2).removed == 0);
    CHECK(removeTile({2, 2}, 2).left.empty());
    CHECK(removeTile({2, 2}, 2).parallel.empty());
}

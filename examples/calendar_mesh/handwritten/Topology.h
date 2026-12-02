#pragma once
#include <cstdint>

namespace handwritten_model {
// Lexicographic directed edges, identical to the CSV bit numbering.
struct Edge { unsigned from, to; };
static const Edge edges[24] = {
    {0,1}, {0,3}, {1,0}, {1,2}, {1,4}, {2,1}, {2,5},
    {3,0}, {3,4}, {3,6}, {4,1}, {4,3}, {4,5}, {4,7},
    {5,2}, {5,4}, {5,8}, {6,3}, {6,7}, {7,4}, {7,6}, {7,8}, {8,5}, {8,7}
};
static const unsigned edgeBegin[10] = {0,2,5,7,10,14,17,19,22,24};
// Reserved input edge per node; -1 denotes local injection.
static const int ingress[9] = {-1,0,3,17,4,22,20,-1,21};
// Node masks for cycles 0..16. Later cycles have no reservations.
static const std::uint32_t reservations[17] = {
    0,1,1,0,0,2,2,4,20,16,0,0,128,0,320,0,40
};
} // namespace handwritten_model

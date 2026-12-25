#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include <blunder/aabb.hpp>

class Line3;

/**
 * @brief Binary spatial tree for triangles represented by their AABBs.
 *
 * Triangle indices refer to positions in the AABB vector supplied to the
 * constructor. A triangle may be referenced by more than one leaf.
 */
class BBTree
{
public:
    enum class SplitStrategy
    {
        /// Splits the node at the geometric midpoint of its longest axis.
        EqualHalves,
        /// Chooses a split minimizing the difference in overlapping references.
        BalancedReferences,
        /// Chooses a split minimizing the difference in overlapping triangle area.
        BalancedTriangleArea,
        /// Chooses a split using child AABB surface area and reference counts.
        SurfaceAreaHeuristic
    };

    /**
     * @brief Builds a tree using the selected longest-axis split strategy.
     * @param split_strategy Defaults to equal-sized child bounds.
     */
    explicit BBTree(
        const std::vector<AABB>& triangle_bounds,
        SplitStrategy split_strategy = SplitStrategy::EqualHalves);

    /**
     * @brief Builds a tree using per-triangle area weights.
     * @param triangle_areas Areas parallel to triangle_bounds; values must be
     * finite and non-negative.
     * @param split_strategy Defaults to balancing the summed area in the
     * overlapping child references.
     */
    BBTree(
        const std::vector<AABB>& triangle_bounds,
        const std::vector<double>& triangle_areas,
        SplitStrategy split_strategy = SplitStrategy::BalancedTriangleArea);

    /**
     * @brief Finds unique triangle indices in leaves intersected by a ray.
     * @return Sorted candidate indices; candidates may not intersect the
     * triangle itself.
     */
    std::vector<std::size_t> ray_candidates(const Line3& ray) const;

private:
    BBTree(
        const AABB& bounds,
        std::vector<std::size_t> triangle_indices,
        const std::vector<AABB>& triangle_bounds,
        const std::vector<double>& triangle_areas,
        SplitStrategy split_strategy,
        std::size_t depth);

    void subdivide(
        const std::vector<AABB>& triangle_bounds,
        const std::vector<double>& triangle_areas,
        SplitStrategy split_strategy,
        std::size_t depth);
    void collect_ray_candidates(
        const Line3& ray,
        std::vector<std::size_t>& candidates) const;

    AABB bounds_;
    std::vector<std::size_t> triangle_indices_;
    std::array<std::unique_ptr<BBTree>, 2> children_{};
};

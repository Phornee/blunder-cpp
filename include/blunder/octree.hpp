#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include <blunder/aabb.hpp>

class Line3;

/**
 * @brief Spatial index for mesh triangles represented by their bounding boxes.
 *
 * Each node owns the triangles whose bounds fit entirely within one of its
 * octants. Triangles that span multiple octants remain in the node.
 */
class MeshOctree
{
public:
    /**
     * @brief Builds an octree covering all supplied triangle bounds.
     * @param triangle_bounds Per-triangle axis-aligned bounding boxes. The
     * vector position is used as the triangle index.
     */
    explicit MeshOctree(const std::vector<AABB>& triangle_bounds);

    /**
     * @brief Finds all triangle indices that may intersect a ray.
     * @param ray Ray to use for octree traversal.
     * @return Unique, sorted triangle indices. This is conservative:
     * returned indices may not intersect the ray exactly.
     */
    std::vector<std::size_t> ray_candidates(const Line3& ray) const;

private:
    /// @brief Constructs a node after its bounds and triangle subset are known.
    MeshOctree(const AABB& bounds, std::vector<std::size_t> triangle_indices,
        const std::vector<AABB>& triangle_bounds,
        std::size_t depth);

    /// @brief Partitions this node's triangles into child octants.
    void subdivide(const std::vector<AABB>& triangle_bounds, std::size_t depth);

    /// @brief Appends candidates found while recursively traversing this node.
    void collect_ray_candidates(const Line3& ray, std::vector<std::size_t>& candidates) const;

    AABB                                        bounds_;
    std::vector<std::size_t>                    triangle_indices_;
    std::array<std::unique_ptr<MeshOctree>, 8>  children_{};
};

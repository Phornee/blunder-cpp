#include <blunder/bbtree.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

#include <geom3/line3.hpp>

namespace
{
    constexpr std::size_t MaxLeafTriangles = 8;
    constexpr std::size_t MaxDepth = 10;
    constexpr long double TraversalCost = 1.0L;
    constexpr long double TriangleIntersectionCost = 1.0L;

    struct SplitEvent
    {
        double position;
        long double weight;
        bool starts_in_lower_child;
    };

    double coordinate(const Vector3& point, std::size_t axis)
    {
        return axis == 0 ? point.x : axis == 1 ? point.y : point.z;
    }

    BBTree::SplitStrategy validate_strategy(BBTree::SplitStrategy strategy)
    {
        switch (strategy) {
        case BBTree::SplitStrategy::EqualHalves:
        case BBTree::SplitStrategy::BalancedReferences:
        case BBTree::SplitStrategy::BalancedTriangleArea:
        case BBTree::SplitStrategy::SurfaceAreaHeuristic:
            return strategy;
        }
        throw std::invalid_argument("Invalid BBTree split strategy");
    }

    const std::vector<double>& empty_triangle_areas()
    {
        static const std::vector<double> areas;
        return areas;
    }

    const std::vector<double>& validate_triangle_areas(
        const std::vector<AABB>& triangle_bounds,
        const std::vector<double>& triangle_areas,
        BBTree::SplitStrategy strategy)
    {
        if (triangle_areas.empty()
            && strategy != BBTree::SplitStrategy::BalancedTriangleArea) {
            return triangle_areas;
        }
        if (triangle_areas.size() != triangle_bounds.size()) {
            throw std::invalid_argument(
                "Triangle areas must match the number of triangle bounds");
        }
        for (const double area : triangle_areas) {
            if (!std::isfinite(area) || area < 0.0) {
                throw std::invalid_argument(
                    "Triangle areas must be finite and non-negative");
            }
        }
        return triangle_areas;
    }

    std::vector<std::size_t> make_triangle_indices(std::size_t count)
    {
        std::vector<std::size_t> indices;
        indices.reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            indices.push_back(index);
        }
        return indices;
    }

    std::size_t longest_axis(const AABB& bounds)
    {
        const Vector3 size = bounds.maximum() - bounds.minimum();
        if (size.y > size.x && size.y >= size.z) {
            return 1;
        }
        if (size.z > size.x && size.z > size.y) {
            return 2;
        }
        return 0;
    }

    long double box_surface_area(long double x, long double y, long double z)
    {
        return 2.0L * (x * y + y * z + z * x);
    }

    long double sah_split_cost(
        const AABB& bounds,
        std::size_t axis,
        double split_position,
        long double lower_count,
        long double upper_count)
    {
        const Vector3 size = bounds.maximum() - bounds.minimum();
        long double lower_x = size.x;
        long double lower_y = size.y;
        long double lower_z = size.z;
        long double upper_x = size.x;
        long double upper_y = size.y;
        long double upper_z = size.z;
        if (axis == 0) {
            lower_x = split_position - bounds.minimum().x;
            upper_x = bounds.maximum().x - split_position;
        } else if (axis == 1) {
            lower_y = split_position - bounds.minimum().y;
            upper_y = bounds.maximum().y - split_position;
        } else {
            lower_z = split_position - bounds.minimum().z;
            upper_z = bounds.maximum().z - split_position;
        }
        return lower_count * box_surface_area(lower_x, lower_y, lower_z)
            + upper_count * box_surface_area(upper_x, upper_y, upper_z);
    }

    struct SplitChoice
    {
        double position;
        long double objective;
    };

    SplitChoice heuristic_split_position(
        const AABB& bounds,
        std::size_t axis,
        const std::vector<std::size_t>& triangle_indices,
        const std::vector<AABB>& triangle_bounds,
        const std::vector<double>* triangle_areas,
        BBTree::SplitStrategy strategy)
    {
        const double minimum = coordinate(bounds.minimum(), axis);
        const double maximum = coordinate(bounds.maximum(), axis);
        const double midpoint = minimum + (maximum - minimum) * 0.5;
        std::vector<SplitEvent> events;
        events.reserve(triangle_indices.size() * 2);
        long double total_weight = 0.0L;

        for (const std::size_t triangle_index : triangle_indices) {
            const AABB& triangle = triangle_bounds[triangle_index];
            const long double weight = triangle_areas == nullptr
                ? 1.0L
                : static_cast<long double>((*triangle_areas)[triangle_index]);
            total_weight += weight;
            events.push_back({
                std::max(minimum, coordinate(triangle.minimum(), axis)), weight, true});
            events.push_back({
                std::min(maximum, coordinate(triangle.maximum(), axis)), weight, false});
        }
        std::sort(events.begin(), events.end(), [](const SplitEvent& first, const SplitEvent& second) {
            return first.position < second.position;
        });

        long double lower_weight = 0.0L;
        long double upper_weight = total_weight;
        SplitChoice best{
            midpoint,
            std::numeric_limits<long double>::infinity()};
        double best_midpoint_distance = std::numeric_limits<double>::infinity();
        const auto consider = [&](double position, long double lower, long double upper) {
            if (!(position > minimum && position < maximum)) {
                return;
            }
            const long double objective =
                strategy == BBTree::SplitStrategy::SurfaceAreaHeuristic
                    ? sah_split_cost(bounds, axis, position, lower, upper)
                    : std::abs(lower - upper);
            const double midpoint_distance = std::abs(position - midpoint);
            if (objective < best.objective
                || (objective == best.objective && midpoint_distance < best_midpoint_distance)) {
                best.objective = objective;
                best_midpoint_distance = midpoint_distance;
                best.position = position;
            }
        };

        for (std::size_t event = 0; event < events.size();) {
            const double position = events[event].position;
            long double starts = 0.0L;
            long double ends = 0.0L;
            std::size_t next_event = event;
            while (next_event < events.size()
                && events[next_event].position == position) {
                if (events[next_event].starts_in_lower_child) {
                    starts += events[next_event].weight;
                } else {
                    ends += events[next_event].weight;
                }
                ++next_event;
            }

            // Touching bounds overlap both children at the event coordinate.
            consider(position, lower_weight + starts, upper_weight);
            lower_weight += starts;
            upper_weight -= ends;
            if (next_event < events.size()) {
                const double next_position = events[next_event].position;
                if (next_position > position) {
                    if (strategy == BBTree::SplitStrategy::SurfaceAreaHeuristic) {
                        const double after_position = std::nextafter(position, next_position);
                        if (after_position > position && after_position < next_position) {
                            consider(after_position, lower_weight, upper_weight);
                        }
                        const double before_position = std::nextafter(next_position, position);
                        if (before_position > position && before_position < next_position) {
                            consider(before_position, lower_weight, upper_weight);
                        }
                    }
                    const double interval_midpoint =
                        position + (next_position - position) * 0.5;
                    consider(interval_midpoint, lower_weight, upper_weight);
                }
            }
            event = next_event;
        }
        return best;
    }

    std::array<AABB, 2> split_bounds(
        const AABB& bounds,
        std::size_t axis,
        double split_position)
    {
        Vector3 lower_maximum = bounds.maximum();
        Vector3 upper_minimum = bounds.minimum();

        if (axis == 0) {
            lower_maximum.x = split_position;
            upper_minimum.x = split_position;
        } else if (axis == 1) {
            lower_maximum.y = split_position;
            upper_minimum.y = split_position;
        } else {
            lower_maximum.z = split_position;
            upper_minimum.z = split_position;
        }

        return {
            AABB(bounds.minimum(), lower_maximum),
            AABB(upper_minimum, bounds.maximum())};
    }

}

BBTree::BBTree(
    const std::vector<AABB>& triangle_bounds,
    SplitStrategy split_strategy)
    : BBTree(
          AABB(triangle_bounds),
          make_triangle_indices(triangle_bounds.size()),
          triangle_bounds,
          validate_triangle_areas(
              triangle_bounds,
              empty_triangle_areas(),
              split_strategy),
          validate_strategy(split_strategy),
          0)
{
}

BBTree::BBTree(
    const std::vector<AABB>& triangle_bounds,
    const std::vector<double>& triangle_areas,
    SplitStrategy split_strategy)
    : BBTree(
          AABB(triangle_bounds),
          make_triangle_indices(triangle_bounds.size()),
          triangle_bounds,
          validate_triangle_areas(triangle_bounds, triangle_areas, split_strategy),
          validate_strategy(split_strategy),
          0)
{
}

BBTree::BBTree(
    const AABB& bounds,
    std::vector<std::size_t> triangle_indices,
    const std::vector<AABB>& triangle_bounds,
    const std::vector<double>& triangle_areas,
    SplitStrategy split_strategy,
    std::size_t depth)
    : bounds_(bounds),
      triangle_indices_(std::move(triangle_indices))
{
    subdivide(triangle_bounds, triangle_areas, split_strategy, depth);
}

void BBTree::subdivide(
    const std::vector<AABB>& triangle_bounds,
    const std::vector<double>& triangle_areas,
    SplitStrategy split_strategy,
    std::size_t depth)
{
    if (triangle_indices_.size() <= MaxLeafTriangles || depth >= MaxDepth) {
        return;
    }

    const Vector3 size = bounds_.maximum() - bounds_.minimum();
    const std::size_t axis = longest_axis(bounds_);
    const double minimum = axis == 0
        ? bounds_.minimum().x
        : axis == 1 ? bounds_.minimum().y : bounds_.minimum().z;
    const double maximum = axis == 0
        ? bounds_.maximum().x
        : axis == 1 ? bounds_.maximum().y : bounds_.maximum().z;
    const double extent = axis == 0 ? size.x : axis == 1 ? size.y : size.z;
    const double midpoint = minimum + extent * 0.5;
    if (!(maximum > minimum)) {
        return;
    }

    double split_position = midpoint;
    long double split_objective = 0.0L;
    if (split_strategy != SplitStrategy::EqualHalves) {
        const SplitChoice choice = heuristic_split_position(
            bounds_,
            axis,
            triangle_indices_,
            triangle_bounds,
            split_strategy == SplitStrategy::BalancedTriangleArea
                ? &triangle_areas
                : nullptr,
            split_strategy);
        split_position = choice.position;
        split_objective = choice.objective;
    }
    if (split_strategy == SplitStrategy::SurfaceAreaHeuristic) {
        const long double parent_area = box_surface_area(size.x, size.y, size.z);
        if (parent_area == 0.0L) {
            return;
        }
        const long double split_cost = TraversalCost
            + TriangleIntersectionCost * split_objective / parent_area;
        const long double leaf_cost =
            TriangleIntersectionCost * triangle_indices_.size();
        if (split_cost >= leaf_cost) {
            return;
        }
    }
    if (!(split_position > minimum && split_position < maximum)) {
        return;
    }

    const std::array<AABB, 2> children_bounds =
        split_bounds(bounds_, axis, split_position);
    std::array<std::vector<std::size_t>, 2> child_triangles;
    for (const std::size_t triangle_index : triangle_indices_) {
        for (std::size_t child = 0; child < children_bounds.size(); ++child) {
            if (children_bounds[child].overlaps(triangle_bounds[triangle_index])) {
                child_triangles[child].push_back(triangle_index);
            }
        }
    }

    if (child_triangles[0] == triangle_indices_
        && child_triangles[1] == triangle_indices_) {
        return;
    }

    triangle_indices_.clear();
    for (std::size_t child = 0; child < children_bounds.size(); ++child) {
        children_[child] = std::unique_ptr<BBTree>(new BBTree(
            children_bounds[child],
            std::move(child_triangles[child]),
            triangle_bounds,
            triangle_areas,
            split_strategy,
            depth + 1));
    }
}

std::vector<std::size_t> BBTree::ray_candidates(const Line3& ray) const
{
    std::vector<std::size_t> candidates;
    collect_ray_candidates(ray, candidates);
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(
        std::unique(candidates.begin(), candidates.end()),
        candidates.end());
    return candidates;
}

void BBTree::collect_ray_candidates(
    const Line3& ray,
    std::vector<std::size_t>& candidates) const
{
    if (!bounds_.intersects(ray)) {
        return;
    }

    if (!children_[0] && !children_[1]) {
        candidates.insert(
            candidates.end(),
            triangle_indices_.begin(),
            triangle_indices_.end());
        return;
    }

    for (const std::unique_ptr<BBTree>& child : children_) {
        if (child) {
            child->collect_ray_candidates(ray, candidates);
        }
    }
}

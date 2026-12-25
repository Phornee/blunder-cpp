#include <blunder/primitives/mesh_object.hpp>

#include <blunder/aabb.hpp>
#include <blunder/bbtree.hpp>
#include <blunder/primitives/parsers/blunder_parser.hpp>
#include <blunder/primitives/parsers/mesh_parser.hpp>
#include <blunder/primitives/parsers/wavefront_parser.hpp>
#include <blunder/utils/scoped_log_timer.hpp>
#include <blunder/utils/string.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include <geom3/line3.hpp>

namespace {
bool is_inside(const Vector3& barycentric)
{
    return barycentric.x >= -epsilon && barycentric.x <= 1.0 + epsilon
        && barycentric.y >= -epsilon && barycentric.y <= 1.0 + epsilon
        && barycentric.z >= -epsilon && barycentric.z <= 1.0 + epsilon;
}

}

namespace {
struct Vertex
{
    explicit Vertex(const Vector3& position, const Vector3& normal = Vector3{0.0, 0.0, 0.0})
        : position(position), normal(normal)
    {
    }

    Vector3 position;
    Vector3 normal{0.0, 0.0, 0.0};
};

class MeshTriangle
{
public:
    MeshTriangle(Vertex& a, Vertex& b, Vertex& c)
        : a_(&a),
          b_(&b),
          c_(&c),
          ab_(b.position - a.position),
          ac_(c.position - a.position),
          d00_(ab_.dot(ab_)),
          d01_(ab_.dot(ac_)),
          d11_(ac_.dot(ac_)),
          denom_(d00_ * d11_ - d01_ * d01_),
          normal_{0.0, 0.0, 0.0},
          bounds_(a.position, a.position)
    {
        const Vector3 cross = ab_.cross(ac_);
        if (cross.is_zero()) {
            throw std::invalid_argument("A triangle must have three non-collinear vertices");
        }
        normal_ = cross.normalized();
        bounds_.set_bounds(
            Vector3(
                std::min({a.position.x, b.position.x, c.position.x}),
                std::min({a.position.y, b.position.y, c.position.y}),
                std::min({a.position.z, b.position.z, c.position.z})),
            Vector3(
                std::max({a.position.x, b.position.x, c.position.x}),
                std::max({a.position.y, b.position.y, c.position.y}),
                std::max({a.position.z, b.position.z, c.position.z})));
    }

    const Vertex& a() const { return *a_; }
    const Vertex& b() const { return *b_; }
    const Vertex& c() const { return *c_; }

    Vector3 barycentric(const Vector3& point) const
    {
        const Vector3 ap = point - a_->position;
        const double d20 = ap.dot(ab_);
        const double d21 = ap.dot(ac_);
        const double bar_b = (d11_ * d20 - d01_ * d21) / denom_;
        const double bar_c = (d00_ * d21 - d01_ * d20) / denom_;
        return {1.0 - bar_b - bar_c, bar_b, bar_c};
    }

    bool contains(const Vector3& point) const
    {
        return std::abs(normal_.dot(point - a_->position)) <= epsilon
            && is_inside(barycentric(point));
    }

    Vector3 normal() const
    {
        return normal_;
    }

    const AABB& bounds() const
    {
        return bounds_;
    }

    std::optional<Hit> closest_intersection(const Line3& line) const
    {
        // Backface culling: if the triangle is facing away from the ray (or parallel), there is no intersection.
        const double denominator = normal_.dot(line.v);
        if (denominator >= -epsilon) {
            return std::nullopt;
        }

        const double lambda = normal_.dot(a_->position - line.a) / denominator;
        const Vector3 point = line.calc_point(lambda);
        const Vector3 coordinates = barycentric(point);
        if (coordinates.x < 0.0 || coordinates.x > 1.0
            || coordinates.y < 0.0 || coordinates.y > 1.0
            || coordinates.z < 0.0 || coordinates.z > 1.0) {
            return std::nullopt;
        }
        return Hit{lambda, nullptr, point, normal_, coordinates};
    }

private:
    Vertex* a_;
    Vertex* b_;
    Vertex* c_;
    Vector3 ab_;
    Vector3 ac_;
    double d00_;
    double d01_;
    double d11_;
    double denom_;
    Vector3 normal_;
    AABB bounds_;
};

class MeshShape final : public Shape
{
public:
    explicit MeshShape(const std::string& file)
    {
        {
            const ScopedLogTimer timer("Model loading and parsing");
            std::string extension = std::filesystem::path(file).extension().string();
            extension = to_lower(extension);

            std::unique_ptr<mesh_parser::MeshParser> parser;
            if (extension == ".obj") {
                parser = std::make_unique<wavefront_parser::WavefrontParser>();
            } else {
                parser = std::make_unique<blunder_parser::BlunderParser>();
            }
            mesh_parser::ParsedMesh mesh = parser->load(file);

            vertices_.reserve(mesh.vertices.size());
            for (const mesh_parser::ParsedVertex& vertex : mesh.vertices) {
                vertices_.push_back(std::make_unique<Vertex>(vertex.position, vertex.normal));
            }

            for (const auto& face : mesh.faces) {
                if (face[0] >= vertices_.size()
                    || face[1] >= vertices_.size()
                    || face[2] >= vertices_.size()) {
                    continue;
                }

                try {
                    triangles_.emplace_back(
                        *vertices_[face[0]],
                        *vertices_[face[1]],
                        *vertices_[face[2]]);
                } catch (const std::invalid_argument&) {
                    // Skip degenerate triangles.
                }
            }
        }
    }

    MeshShape(
        std::vector<std::unique_ptr<Vertex>> vertices,
        std::vector<MeshTriangle> triangles)
        : vertices_(std::move(vertices)),
          triangles_(std::move(triangles))
    {
        const ScopedLogTimer timer("BBTree building");
        build_bbtree();
    }

    std::vector<Vector3> vertex_positions() const
    {
        std::vector<Vector3> positions;
        positions.reserve(vertices_.size());
        for (const std::unique_ptr<Vertex>& vertex : vertices_) {
            positions.push_back(vertex->position);
        }
        return positions;
    }

    std::unique_ptr<MeshShape> transformed(const Matrix4& transform) const
    {
        std::vector<std::unique_ptr<Vertex>> transformed_vertices;
        transformed_vertices.reserve(vertices_.size());
        std::unordered_map<const Vertex*, Vertex*> vertex_map;
        vertex_map.reserve(vertices_.size());

        for (const std::unique_ptr<Vertex>& vertex : vertices_) {
            auto transformed_vertex =
                std::make_unique<Vertex>(transform * vertex->position);
            vertex_map.emplace(vertex.get(), transformed_vertex.get());
            transformed_vertices.push_back(std::move(transformed_vertex));
        }
        //TODO: transform the normals?
        std::vector<MeshTriangle> transformed_triangles;
        transformed_triangles.reserve(triangles_.size());
        for (const MeshTriangle& triangle : triangles_) {
            try {
                transformed_triangles.emplace_back(
                    *vertex_map.at(&triangle.a()),
                    *vertex_map.at(&triangle.b()),
                    *vertex_map.at(&triangle.c()));
            } catch (const std::invalid_argument&) {
                // Skip triangles that become degenerate after transformation.
            }
        }

        return std::make_unique<MeshShape>(
            std::move(transformed_vertices),
            std::move(transformed_triangles));
    }

    Vector3 normal(const Vector3&) const override
    {
        return Vector3::zero;
    }

    std::vector<Hit> intersects(const Line3& line) const override
    {
        std::vector<Hit> intersections;
        for (const std::size_t index : bbtree_->ray_candidates(line)) {
            const MeshTriangle& triangle = triangles_[index];
            const std::optional<Hit> hit = triangle.closest_intersection(line);
            if (hit && hit->lambda >= epsilon) {
                intersections.push_back(*hit);
            }
        }
        return intersections;
    }

    std::optional<Hit> closest_intersection(const Line3& line) const override
    {
        std::optional<Hit> closest;
        for (const std::size_t index : bbtree_->ray_candidates(line)) {
            const MeshTriangle& triangle = triangles_[index];
            const std::optional<Hit> hit = triangle.closest_intersection(line);
            if (hit && hit->lambda >= epsilon
                && (!closest || hit->lambda < closest->lambda)) {
                closest = hit;
            }
        }
        return closest;
    }

private:
    void build_bbtree()
    {
        std::vector<AABB> triangle_bounds;
        triangle_bounds.reserve(triangles_.size());
        for (const MeshTriangle& triangle : triangles_) {
            triangle_bounds.push_back(triangle.bounds());
        }
        bbtree_ = std::make_unique<BBTree>(
            triangle_bounds,
            BBTree::SplitStrategy::SurfaceAreaHeuristic);
    }

    std::vector<std::unique_ptr<Vertex>> vertices_;
    std::vector<MeshTriangle> triangles_;
    std::unique_ptr<BBTree> bbtree_;
};
}

MeshObject::MeshObject(
    std::string name,
    const Material& material,
    const std::string& file)
    : Object(
          std::move(name),
          material,
          std::make_unique<MeshShape>(file)),
      file_(file)
{
    // transform_shape();
}

const std::string& MeshObject::filename() const
{
    return file_;
}

void MeshObject::transform_shape() const
{
    MeshShape* mesh = dynamic_cast<MeshShape*>(shape_.get());
    if (mesh == nullptr) {
        throw std::logic_error("MeshObject must contain a MeshShape");
    }

    std::unique_ptr<MeshShape> transformed_mesh = mesh->transformed(transform_);
    const std::vector<Vector3> vertices = transformed_mesh->vertex_positions();
    // bounding_box_.emplace(vertices.front(), vertices.front());
    // bounding_box_->set_from_vertices(vertices);
    transformed_shape_ = std::move(transformed_mesh);
}

Color MeshObject::albedo_at(const Vector3& point) const
{
    (void)point;
    return material().color();
}
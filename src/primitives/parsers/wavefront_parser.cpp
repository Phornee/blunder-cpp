#include <blunder/primitives/parsers/wavefront_parser.hpp>

#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
/// Removes the OBJ comment suffix so the remaining text can be tokenized.
void strip_comment(std::string& line)
{
    const std::size_t comment = line.find('#');
    if (comment != std::string::npos) {
        line.resize(comment);
    }
}

/// Resolves an OBJ 1-based or relative index to a zero-based array index.
std::size_t parse_index(
    const std::string& text,
    std::size_t item_count,
    std::size_t line_number,
    const std::string& item_name)
{
    long long index = 0;
    std::size_t parsed_length = 0;

    // Parse the full token as an integer, preserving useful line-specific errors.
    try {
        index = std::stoll(text, &parsed_length);
    } catch (const std::invalid_argument&) {
        throw std::invalid_argument(
            "Invalid OBJ " + item_name + " index at line " + std::to_string(line_number));
    } catch (const std::out_of_range&) {
        throw std::invalid_argument(
            "OBJ " + item_name + " index is out of range at line "
            + std::to_string(line_number));
    }

    // OBJ indices cannot be zero; negative values count backward from the current array end.
    if (parsed_length != text.size() || index == 0) {
        throw std::invalid_argument(
            "Invalid OBJ " + item_name + " index at line " + std::to_string(line_number));
    }

    const long long count = static_cast<long long>(item_count);
    const long long resolved_index = index > 0 ? index - 1 : count + index;

    // Reject references outside the entries already read for this OBJ record type.
    if (resolved_index < 0 || resolved_index >= count) {
        throw std::invalid_argument(
            "OBJ " + item_name + " index is out of range at line "
            + std::to_string(line_number));
    }

    // Convert the validated OBJ index to the zero-based indexing used internally.
    return static_cast<std::size_t>(resolved_index);
}

/// Identifies the position and optional normal referenced by one OBJ face corner.
struct FaceVertex
{
    std::size_t position;
    std::optional<std::size_t> normal;
};

/// Parses an OBJ face token such as "v", "v/vt", "v//vn", or "v/vt/vn".
FaceVertex face_vertex(
    const std::string& reference,
    std::size_t position_count,
    std::size_t normal_count,
    std::size_t line_number)
{
    // The position index is required; texture-coordinate indices are not used.
    const std::size_t first_slash = reference.find('/');
    const std::string position_text = reference.substr(0, first_slash);
    FaceVertex result{
        parse_index(position_text, position_count, line_number, "vertex"),
        std::nullopt};

    // Tokens without a normal component retain the default zero normal.
    if (first_slash == std::string::npos) {
        return result;
    }

    const std::size_t second_slash = reference.find('/', first_slash + 1);
    if (second_slash == std::string::npos || second_slash + 1 == reference.size()) {
        return result;
    }

    // Resolve the normal independently because OBJ position and normal arrays
    // have separate index spaces.
    result.normal = parse_index(
        reference.substr(second_slash + 1),
        normal_count,
        line_number,
        "normal");
    return result;
}
}

namespace wavefront_parser {

mesh_parser::ParsedMesh WavefrontParser::parse(std::istream& stream) const
{
    // Keep source arrays separate: OBJ face tokens index positions and normals independently.
    mesh_parser::ParsedMesh mesh;
    std::vector<Vector3> positions;
    std::vector<Vector3> normals;
    using VertexKey = std::pair<std::size_t, std::optional<std::size_t>>;

    // Reuse a parsed vertex only when both its position and normal references match.
    std::map<VertexKey, std::size_t> vertex_indices;

    std::string raw;
    std::size_t line_number = 0;

    // Read one directive at a time, stripping comments before tokenization.
    while (std::getline(stream, raw)) {
        ++line_number;
        strip_comment(raw);
        std::istringstream line_input(raw);
        std::string directive;
        line_input >> directive;

        // Store position and normal records; other OBJ directives are not needed here.
        if (directive == "v" || directive == "vn") {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            if (!(line_input >> x >> y >> z)) {
                throw std::invalid_argument(
                    std::string("Invalid OBJ ")
                    + (directive == "v" ? "vertex" : "normal")
                    + " at line " + std::to_string(line_number));
            }
            if (directive == "v") {
                positions.emplace_back(x, y, z);
            } else {
                normals.emplace_back(x, y, z);
            }
        } else if (directive == "f") {
            // Parse every face corner before building output vertices.
            std::vector<FaceVertex> face;
            std::string reference;
            while (line_input >> reference) {
                face.push_back(face_vertex(
                    reference, positions.size(), normals.size(), line_number));
            }

            if (face.size() < 3) {
                throw std::invalid_argument(
                    "OBJ face has fewer than three vertices at line "
                    + std::to_string(line_number));
            }

            // Map each corner to a normal-aware vertex, keeping hard-normal seams distinct.
            std::vector<std::size_t> parsed_face;
            parsed_face.reserve(face.size());
            for (const FaceVertex& face_vertex : face) {
                const VertexKey key{face_vertex.position, face_vertex.normal};
                const auto existing = vertex_indices.find(key);
                if (existing != vertex_indices.end()) {
                    parsed_face.push_back(existing->second);
                    continue;
                }

                // Faces without an explicit normal use the same zero default as other parsers.
                const Vector3 normal = face_vertex.normal
                    ? normals[*face_vertex.normal]
                    : Vector3{0.0, 0.0, 0.0};
                const std::size_t vertex_index = mesh.vertices.size();
                mesh.vertices.push_back({positions[face_vertex.position], normal});
                vertex_indices.emplace(key, vertex_index);
                parsed_face.push_back(vertex_index);
            }

            // Triangulate polygons as a fan rooted at their first corner.
            for (std::size_t i = 1; i + 1 < face.size(); ++i) {
                mesh.faces.push_back({
                    parsed_face[0],
                    parsed_face[i],
                    parsed_face[i + 1]});
            }
        }
    }

    // Reject empty or otherwise unusable OBJ files instead of returning a success-shaped mesh.
    if (mesh.vertices.empty() || mesh.faces.empty()) {
        throw std::invalid_argument("OBJ mesh must contain vertices and faces");
    }
    return mesh;
}

}

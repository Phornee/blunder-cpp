#include <blunder/primitives/parsers/wavefront_parser.hpp>

#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void strip_comment(std::string& line)
{
    const std::size_t comment = line.find('#');
    if (comment != std::string::npos) {
        line.resize(comment);
    }
}

std::size_t vertex_index(
    const std::string& reference,
    std::size_t vertex_count,
    std::size_t line_number)
{
    const std::size_t slash = reference.find('/');
    const std::string index_text = reference.substr(0, slash);
    long long index = 0;
    std::size_t parsed_length = 0;
    try {
        index = std::stoll(index_text, &parsed_length);
    } catch (const std::invalid_argument&) {
        throw std::invalid_argument(
            "Invalid OBJ vertex index at line " + std::to_string(line_number));
    } catch (const std::out_of_range&) {
        throw std::invalid_argument(
            "OBJ vertex index is out of range at line " + std::to_string(line_number));
    }

    if (parsed_length != index_text.size() || index == 0) {
        throw std::invalid_argument(
            "Invalid OBJ vertex index at line " + std::to_string(line_number));
    }

    const long long count = static_cast<long long>(vertex_count);
    const long long resolved_index = index > 0 ? index - 1 : count + index;
    if (resolved_index < 0 || resolved_index >= count) {
        throw std::invalid_argument(
            "OBJ vertex index is out of range at line " + std::to_string(line_number));
    }
    return static_cast<std::size_t>(resolved_index);
}
}

namespace wavefront_parser {

mesh_parser::ParsedMesh WavefrontParser::parse(std::istream& stream) const
{
    mesh_parser::ParsedMesh mesh;

    std::string raw;
    std::size_t line_number = 0;
    while (std::getline(stream, raw)) {
        ++line_number;
        strip_comment(raw);
        std::istringstream line_input(raw);
        std::string directive;
        line_input >> directive;

        if (directive == "v") {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            if (!(line_input >> x >> y >> z)) {
                throw std::invalid_argument(
                    "Invalid OBJ vertex at line " + std::to_string(line_number));
            }
            mesh.points.emplace_back(x, y, z);
        } else if (directive == "f") {
            std::vector<std::size_t> face;
            std::string reference;
            while (line_input >> reference) {
                face.push_back(
                    vertex_index(reference, mesh.points.size(), line_number));
            }

            if (face.size() < 3) {
                throw std::invalid_argument(
                    "OBJ face has fewer than three vertices at line "
                    + std::to_string(line_number));
            }
            for (std::size_t i = 1; i + 1 < face.size(); ++i) {
                mesh.faces.push_back({face[0], face[i], face[i + 1]});
            }
        }
    }

    if (mesh.points.empty() || mesh.faces.empty()) {
        throw std::invalid_argument("OBJ mesh must contain vertices and faces");
    }
    return mesh;
}

}

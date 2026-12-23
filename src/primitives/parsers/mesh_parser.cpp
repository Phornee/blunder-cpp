#include <blunder/primitives/parsers/mesh_parser.hpp>

#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>

namespace mesh_parser {

ParsedMesh MeshParser::load(const std::string& filename) const
{
    std::ifstream stream(filename);
    if (!stream) {
        throw std::runtime_error("Unable to open mesh file: " + filename);
    }
    return parse(stream);
}

void MeshParser::save_yml(
    const ParsedMesh& mesh,
    const std::string& filename)
{
    std::ofstream stream(filename, std::ios::out | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error("Unable to open mesh file for writing: " + filename);
    }

    stream << std::setprecision(std::numeric_limits<double>::max_digits10);
    stream << "points:\n";
    for (const ParsedVertex& vertex : mesh.vertices) {
        stream << "    - [" << vertex.position.x << ", "
               << vertex.position.y << ", " << vertex.position.z << "]\n";
    }

    stream << "\nfaces:\n";
    for (const std::array<std::size_t, 3>& face : mesh.faces) {
        stream << "    - [" << face[0] << ", " << face[1] << ", " << face[2] << "]\n";
    }

    stream.flush();
    if (!stream) {
        throw std::runtime_error("Unable to write mesh file: " + filename);
    }
}

}

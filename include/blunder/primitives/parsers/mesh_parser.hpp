#pragma once

#include <array>
#include <cstddef>
#include <istream>
#include <string>
#include <vector>

#include <geom3/Vector3.hpp>

namespace mesh_parser {

struct ParsedMesh
{
    std::vector<Vector3> points;
    std::vector<std::array<std::size_t, 3>> faces;
};

class MeshParser
{
public:
    virtual ~MeshParser() = default;

    ParsedMesh load(const std::string& filename) const;
    static void save_yml(const ParsedMesh& mesh, const std::string& filename);

protected:
    virtual ParsedMesh parse(std::istream& stream) const = 0;
};

}

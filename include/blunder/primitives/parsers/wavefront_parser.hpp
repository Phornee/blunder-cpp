#pragma once

#include <istream>

#include <blunder/primitives/parsers/mesh_parser.hpp>

namespace wavefront_parser {

class WavefrontParser final : public mesh_parser::MeshParser
{
protected:
    mesh_parser::ParsedMesh parse(std::istream& stream) const override;
};

}

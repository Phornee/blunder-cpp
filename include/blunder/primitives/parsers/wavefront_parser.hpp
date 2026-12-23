#pragma once

#include <istream>

#include <blunder/primitives/parsers/mesh_parser.hpp>

namespace wavefront_parser {

/**
 * Parses Wavefront OBJ geometry into the shared mesh representation.
 *
 * Position and normal indices are read from face references; texture
 * coordinates and unrelated OBJ directives are ignored.
 */
class WavefrontParser final : public mesh_parser::MeshParser
{
protected:
    /**
     * Reads OBJ vertex positions, vertex normals, and polygon faces.
     *
     * Faces are triangulated as a fan. Vertices are split when a position is
     * referenced with different normals, and missing normals default to zero.
     *
     * @param stream Input stream containing OBJ text.
     * @return Parsed positions, normals, and triangle indices.
     * @throws std::invalid_argument If the OBJ contains invalid geometry or indices.
     */
    mesh_parser::ParsedMesh parse(std::istream& stream) const override;
};

}

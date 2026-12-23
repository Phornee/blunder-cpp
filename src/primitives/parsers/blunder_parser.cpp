#include <blunder/primitives/parsers/blunder_parser.hpp>

#include <array>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::string trim(const std::string& text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }

    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

void strip_comment(std::string& line)
{
    const std::size_t comment = line.find('#');
    if (comment != std::string::npos) {
        line.resize(comment);
    }
}

bool starts_section(const std::string& line, const std::string& name)
{
    const std::string key = trim(line);
    return key == name + ':' || key.rfind(name + ":", 0) == 0;
}

std::vector<std::string> parse_list(const std::string& line)
{
    std::string text = trim(line);
    if (!text.empty() && text.front() == '-') {
        text = trim(text.substr(1));
    }

    if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
        text = text.substr(1, text.size() - 2);
    }

    const std::string separators = ", ";
    std::vector<std::string> values;
    std::size_t start = 0;
    while (start < text.size()) {
        while (start < text.size()
               && (text[start] == ',' || std::isspace(static_cast<unsigned char>(text[start])))) {
            ++start;
        }
        if (start >= text.size()) {
            break;
        }

        const std::size_t comma = text.find_first_of(separators, start);
        if (comma == std::string::npos) {
            values.push_back(trim(text.substr(start)));
            break;
        }
        values.push_back(trim(text.substr(start, comma - start)));
        start = comma + 1;
    }
    return values;
}

bool parse_inline_numbers(const std::string& line, std::vector<double>& numbers)
{
    std::string text = trim(line);
    if (!text.empty() && text.front() == '-') {
        text = trim(text.substr(1));
    }
    if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
        text = text.substr(1, text.size() - 2);
    }

    std::size_t position = 0;
    while (position < text.size()) {
        while (position < text.size()
               && (text[position] == ',' || std::isspace(static_cast<unsigned char>(text[position])))) {
            ++position;
        }
        if (position >= text.size()) {
            break;
        }

        char* end = nullptr;
        const double value = std::strtod(text.c_str() + position, &end);
        if (end == text.c_str() + position) {
            return false;
        }
        numbers.push_back(value);
        position = static_cast<std::size_t>(end - text.c_str());
    }
    return !numbers.empty();
}

std::size_t point_index(const std::string& text)
{
    std::size_t parsed = 0;
    try {
        parsed = std::stoull(trim(text));
    } catch (...) {
        throw std::invalid_argument("A mesh face contains a non-integer point index");
    }
    return parsed;
}

std::vector<Vector3> parse_points(std::istream& input)
{
    std::vector<Vector3> points;
    bool in_section = false;

    std::string raw;
    while (std::getline(input, raw)) {
        strip_comment(raw);
        const std::string line = trim(raw);
        if (line.empty()) {
            continue;
        }
        if (starts_section(line, "points")) {
            in_section = true;
            continue;
        }
        if (starts_section(line, "faces")) {
            break;
        }
        if (in_section) {
            std::string data = line;
            if (!data.empty() && data.front() == '-') {
                data = trim(data.substr(1));
            }

            const std::size_t colon = data.find(':');
            if (colon != std::string::npos) {
                data = trim(data.substr(colon + 1));
            }

            std::vector<double> point;
            if (parse_inline_numbers(data, point) && point.size() >= 3) {
                points.emplace_back(point[0], point[1], point[2]);
            }
        }
    }
    return points;
}

std::vector<std::array<std::size_t, 3>> parse_faces(std::istream& input)
{
    std::vector<std::array<std::size_t, 3>> faces;
    bool in_section = false;

    std::string raw;
    while (std::getline(input, raw)) {
        strip_comment(raw);
        const std::string line = trim(raw);
        if (line.empty()) {
            continue;
        }
        if (starts_section(line, "faces")) {
            in_section = true;
            continue;
        }
        if (in_section) {
            std::vector<std::string> values = parse_list(line);
            if (values.size() >= 3) {
                faces.push_back({
                    point_index(values[0]),
                    point_index(values[1]),
                    point_index(values[2])});
            }
        }
    }
    return faces;
}
}

namespace blunder_parser {

mesh_parser::ParsedMesh BlunderParser::parse(std::istream& stream) const
{
    std::ostringstream contents;
    contents << stream.rdbuf();

    const std::string text = contents.str();
    std::istringstream points_input(text);
    std::istringstream faces_input(text);

    mesh_parser::ParsedMesh mesh;
    for (const Vector3& point : parse_points(points_input)) {
        mesh.vertices.push_back({point, Vector3{0.0, 0.0, 0.0}});
    }
    mesh.faces = parse_faces(faces_input);
    return mesh;
}

}

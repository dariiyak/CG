#include "math.hpp"
#include <iostream>
#include <stdexcept>
using namespace math;
void require(bool ok) {
    if (!ok)
        throw std::runtime_error("Invalid procedural normal");
}
int main() {
    const auto mesh = litParallelepiped();
    for (size_t i = 0; i < mesh.size(); i += 3) {
        const auto a = mesh[i].position, b = mesh[i + 1].position, c = mesh[i + 2].position;
        const auto n = mesh[i].normal;
        const auto uv0 = mesh[i].uv, uv1 = mesh[i + 1].uv, uv2 = mesh[i + 2].uv;
        const float area =
            (uv1[0] - uv0[0]) * (uv2[1] - uv0[1]) - (uv1[1] - uv0[1]) * (uv2[0] - uv0[0]);
        require(std::abs(area) > .99f);
        for (size_t j = 0; j < 3; ++j)
            for (float value : mesh[i + j].uv)
                require(value >= 0 && value <= 1);
        require(std::abs(dot(n, n) - 1) < 1e-5f);
        require(std::abs(dot(n, b - a)) < 1e-5f && std::abs(dot(n, c - a)) < 1e-5f);
        require(dot(n, (a + b + c) * (1.f / 3)) > 0);
        // Inverse transpose for a nonuniform diagonal scale preserves perpendicularity.
        Vec3 transformedNormal{n.x / 2, n.y / .7f, n.z / 3};
        auto edge = b - a;
        require(std::abs(dot(transformedNormal, {edge.x * 2, edge.y * .7f, edge.z * 3})) < 1e-5f);
        for (size_t j = 1; j < 3; ++j)
            require(dot(n, mesh[i + j].normal) > .99999f);
    }
    for (size_t face = 0; face < mesh.size(); face += 6) {
        require(mesh[face].uv == mesh[face + 3].uv);
        require(mesh[face + 2].uv == mesh[face + 4].uv);
        require(dot(mesh[face].position - mesh[face + 3].position,
                    mesh[face].position - mesh[face + 3].position) < 1e-8f);
        require(dot(mesh[face + 2].position - mesh[face + 4].position,
                    mesh[face + 2].position - mesh[face + 4].position) < 1e-8f);
    }
    std::cout << "PASS: unit outward face normals, hard edges, nonuniform scaling, nondegenerate "
                 "UVs and face seams\n";
}

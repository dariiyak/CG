#include "math.hpp"
#include <iostream>
#include <map>
#include <stdexcept>
using namespace math;
void expect(bool b, const char *message) {
    if (!b)
        throw std::runtime_error(message);
}
bool close(float a, float b) {
    return std::abs(a - b) < .0001f;
}
int main() {
    try {
        auto v = parallelepiped();
        auto a = v[1].position - v[0].position, b = v[2].position - v[0].position,
             c = v[4].position - v[0].position;
        expect(close(dot(a, cross(b, c)), 2.6f * 1.8f * 1.6f), "parallelepiped volume");
        for (int i = 0; i < 8; ++i) {
            auto p = v[0].position + a * float(bool(i & 1)) + b * float(bool(i & 2)) +
                     c * float(bool(i & 4));
            expect(dot(p - v[i].position, p - v[i].position) < 1e-8, "parallel edge geometry");
            expect(v[i].color.x >= 0 && v[i].color.x <= 1 && v[i].color.y >= 0 &&
                       v[i].color.y <= 1 && v[i].color.z >= 0 && v[i].color.z <= 1,
                   "color range");
        }
        float volume = 0;
        std::map<std::pair<int, int>, int> uses;
        for (size_t i = 0; i < triangles.size(); i += 3) {
            int x = triangles[i], y = triangles[i + 1], z = triangles[i + 2];
            auto p = v[x].position, q = v[y].position, r = v[z].position;
            expect(dot(cross(q - p, r - p), (p + q + r) * (1.f / 3)) > 0, "outward winding");
            volume += dot(p, cross(q, r)) / 6;
            for (auto e : {std::pair{x, y}, std::pair{y, z}, std::pair{z, x}}) {
                if (e.first > e.second)
                    std::swap(e.first, e.second);
                uses[e]++;
            }
        }
        expect(close(volume, 2.6f * 1.8f * 1.6f), "closed mesh signed volume");
        for (auto [e, n] : uses)
            expect(n == 2, "closed mesh edges");
        auto m = model({1, 2, 3}, {0, 0, 90}, {2, 3, 4});
        auto p = transform(m, {1, 0, 0, 1});
        expect(close(p[0], 1) && close(p[1], 4) && close(p[2], 3), "S then R then T");
        auto view = lookAt({0, 0, 5}, {0, 0, 0});
        p = transform(view, {0, 0, 5, 1});
        expect(close(p[0], 0) && close(p[1], 0) && close(p[2], 0), "camera maps to origin");
        for (auto projection :
             {perspective(radians(45), 1.6f, .1f, 100)}) {
            auto n = transform(projection, {0, 0, -.1f, 1}),
                 f = transform(projection, {0, 0, -100, 1});
            expect(close(n[2] / n[3], 0) && close(f[2] / f[3], 1), "Vulkan depth endpoints");
        }
        auto ortho = orthographic(6, .1f, 35);
        auto nearCorner = transform(ortho, {-6, 6, -.1f, 1});
        auto farCorner = transform(ortho, {6, -6, -35, 1});
        expect(close(nearCorner[0], -1) && close(nearCorner[1], -1) &&
               close(nearCorner[2], 0) && close(nearCorner[3], 1), "shadow near plane");
        expect(close(farCorner[0], 1) && close(farCorner[1], 1) &&
               close(farCorner[2], 1) && close(farCorner[3], 1), "shadow far plane");
        auto overhead = transform(ortho * lookAt({0, 15, 0}, {}), {0, 0, 0, 1});
        expect(close(overhead[0], 0) && close(overhead[1], 0) &&
               overhead[2] > 0 && overhead[2] < 1, "overhead light");
        auto pr = perspective(radians(45), 1, .1f, 100);
        auto p1 = transform(pr, {1, 0, -2, 1}), p2 = transform(pr, {1, 0, -4, 1});
        expect(close(p1[0] / p1[3], 2 * p2[0] / p2[3]), "perspective distance");
        std::cout << "PASS: geometry, manifold, winding, volume, colors, transforms, perspective, orthographic shadow projection\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}

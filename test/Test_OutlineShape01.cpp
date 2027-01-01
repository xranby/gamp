/*
 * Author: Xerxes Rånby
 * Copyright Gothel Software e.K.
 *
 * SPDX-License-Identifier: MIT
 *
 * This Source Code Form is subject to the terms of the MIT License
 * If a copy of the MIT was not distributed with this file,
 * you can obtain one at https://opensource.org/license/mit/.
 */
#include <cmath>
#include <vector>

#include <gamp/graph/OutlineShape.hpp>

#include <jau/test/catch2_ext.hpp>

using namespace gamp::graph;

struct Corner { float x, y; bool on; };

/** What the triangles of a closed contour fill: a curve has 2/3 of its triangle if it is bent outwards, and leaves 1/3 of it if inwards. */
static float filled(const std::vector<Corner>& c) {
    OutlineShape shape;
    shape.setIsQuadraticNurbs();
    shape.moveTo(c[0].x, c[0].y, 0);
    for(size_t k = 1; k <= c.size(); ++k) {
        const Corner &p = c[k % c.size()], &q = c[(k + 1) % c.size()];
        if( p.on ) {
            shape.lineTo(p.x, p.y, 0);
        } else {
            shape.quadTo(p.x, p.y, 0, q.x, q.y, 0);
            ++k;
        }
    }
    shape.closePath();
    float sum = 0;
    for(const auto& t : shape.getTriangles()) {
        const auto& v = t->vertices();
        const float a = std::abs(( v[1].coord().x - v[0].coord().x ) * ( v[2].coord().y - v[0].coord().y ) - ( v[1].coord().y - v[0].coord().y ) * ( v[2].coord().x - v[0].coord().x )) / 2;
        float bent = 0;
        bool curve = false;
        for(int i = 0; i < 3; ++i) {
            curve |= v[i].texCoord().x != 0 || v[i].texCoord().y != 0;
            if( std::abs(v[i].texCoord().y) > std::abs(bent) ) { bent = v[i].texCoord().y; }
        }
        sum += !curve ? a : bent > 0 ? 2 * a / 3 : a / 3;
    }
    return sum;
}

/** The exact area, by Green's theorem: of the polygon of the ends, and 2/3 of each curve's triangle. */
static float exact(const std::vector<Corner>& c) {
    float sum = 0;
    for(size_t k = 0; k < c.size(); ++k) {
        const Corner &a = c[k], &b = c[(k + 1) % c.size()], &e = c[(k + 2) % c.size()];
        if( !a.on ) { continue; }
        const Corner& to = b.on ? b : e;
        sum += ( a.x * to.y - to.x * a.y ) / 2;
        if( !b.on ) { sum += ( ( b.x - a.x ) * ( e.y - a.y ) - ( b.y - a.y ) * ( e.x - a.x ) ) / 3; }
    }
    return std::abs(sum);
}

TEST_CASE("Curves that overlap beyond the vertex they share", "[graph][outline]") {
    // Panels of an umbrella, seen from the side: each curve is a neighbor of both others.
    const std::vector<std::vector<Corner>> panels = {
        {{0, 0, true}, {0.5940f, -0.1272f, false}, {0.7071f, -0.5919f, true}, {0.7576f, -0.3708f, false}, {1, -0.5f, true}, {0.84f, -0.05f, false}},
        {{0, 0, true}, {0.7408f, -0.1015f, false}, {0.8819f, -0.5613f, true}, {0.8161f, -0.3404f, false}, {0.9569f, -0.4623f, true}, {0.8038f, -0.0183f, false}},
        {{0, 0, true}, {0.4505f, -0.3622f, false}, {0.5380f, -1.0312f, true}, {0.5203f, -0.8608f, false}, {0.5236f, -0.9257f, true}, {0.4385f, -0.2738f, false}},
    };
    for(const auto& p : panels) {
        REQUIRE(std::abs(filled(p) - exact(p)) < 0.01f * exact(p));
    }
}

TEST_CASE("Curves that only touch stay as they are", "[graph][outline]") {
    // A round one of four curves
    const std::vector<Corner> round = {{1, 0, true}, {1, 1, false}, {0, 1, true}, {-1, 1, false}, {-1, 0, true}, {-1, -1, false}, {0, -1, true}, {1, -1, false}};
    REQUIRE(std::abs(filled(round) - exact(round)) < 0.001f);
}

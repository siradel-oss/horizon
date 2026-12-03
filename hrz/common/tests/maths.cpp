// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/maths.h"

#include <gtest/gtest.h>

TEST(PolygonSignedArea, empty)
{
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>()), 0.0);
}

TEST(PolygonSignedArea, single_point)
{
    lm::dvec2 pts[1] = {{1, 2}};
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), 0.0);
}

TEST(PolygonSignedArea, square_ccw)
{
    lm::dvec2 pts[4] = {
        {0, 0},
        {3, 0},
        {3, 3},
        {0, 3},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), 9.0);
}

TEST(PolygonSignedArea, square_cw)
{
    lm::dvec2 pts[4] = {
        {0, 0},
        {0, 3},
        {3, 3},
        {3, 0},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), -9.0);
}

TEST(PolygonSignedArea, closed_ring)
{
    // Repeating the first point at the end must not change the result.
    lm::dvec2 pts[5] = {
        {0, 0}, {3, 0}, {3, 3}, {0, 3}, {0, 0},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), 9.0);
}

TEST(PolygonSignedArea, concave_ccw)
{
    // L shape.
    lm::dvec2 pts[6] = {
        {0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), 3.0);
}

TEST(PolygonSignedArea, concave_cw)
{
    // L shape.
    lm::dvec2 pts[6] = {
        {0, 2}, {1, 2}, {1, 1}, {2, 1}, {2, 0}, {0, 0},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), -3.0);
}

TEST(PolygonSignedArea, translated)
{
    lm::dvec2 pts[4] = {
        {-5, 10},
        {-2, 10},
        {-2, 13},
        {-5, 13},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec2>(pts)), 9.0);
}

TEST(PolygonSignedArea, float_vertices)
{
    lm::vec2 pts[3] = {
        {0, 0},
        {2, 0},
        {1, 2},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::vec2>(pts)), 2.0);
}

TEST(PolygonSignedArea, z_is_ignored)
{
    lm::dvec3 pts[4] = {
        {0, 0, 1},
        {3, 0, -4},
        {3, 3, 7},
        {0, 3, 0},
    };
    EXPECT_DOUBLE_EQ(hrz::compute_polygon_signed_area(std::span<const lm::dvec3>(pts)), 9.0);
}

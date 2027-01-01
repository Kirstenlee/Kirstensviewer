/**
 * @file raytrace.cpp
 * @brief Functions called by box object scripts.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "linden_common.h"

#include "math.h"
#include "v3math.h"
#include "llquaternion.h"
#include "m3math.h"
#include "raytrace.h"

#include <cmath>  // for std::fma

// S24 FIX : trimmed to the ray tests the viewer calls, and the ones they rely on.

 // S24 PERF
bool line_plane(const LLVector3& line_point, const LLVector3& line_direction,
	const LLVector3& plane_point, const LLVector3 plane_normal,
	LLVector3& intersection)
{
	F32 N = line_direction * plane_normal;
	if (0.0f == N)
	{
		return false;
	}

	// t = (plane_normal * line_point - plane_point * plane_normal) / N
	F32 t = (plane_normal * line_point - plane_point * plane_normal) / N;

	// intersection = line_point + t * line_direction (using FMA for precision)
	intersection.mV[0] = std::fma(t, line_direction.mV[0], line_point.mV[0]);
	intersection.mV[1] = std::fma(t, line_direction.mV[1], line_point.mV[1]);
	intersection.mV[2] = std::fma(t, line_direction.mV[2], line_point.mV[2]);

	return true;
}

// S24 PERF
bool ray_plane(const LLVector3& ray_point, const LLVector3& ray_direction,
	const LLVector3& plane_point, const LLVector3 plane_normal,
	LLVector3& intersection)
{
	F32 N = ray_direction * plane_normal;
	if (0.0f == N)
	{
		return false;
	}

	// alpha is distance along ray
	F32 alpha = -(plane_normal * ray_point - plane_point * plane_normal) / N;
	if (alpha < 0.0f)
	{
		return false;
	}

	intersection.mV[0] = std::fma(alpha, ray_direction.mV[0], ray_point.mV[0]);
	intersection.mV[1] = std::fma(alpha, ray_direction.mV[1], ray_point.mV[1]);
	intersection.mV[2] = std::fma(alpha, ray_direction.mV[2], ray_point.mV[2]);

	return true;
}

// S24 PERF
bool ray_triangle(const LLVector3& ray_point, const LLVector3& ray_direction,
	const LLVector3& point_0, const LLVector3& point_1, const LLVector3& point_2,
	LLVector3& intersection, LLVector3& intersection_normal)
{
	LLVector3 side_01 = point_1 - point_0;
	LLVector3 side_12 = point_2 - point_1;

	intersection_normal = side_01 % side_12;
	intersection_normal.normVec();

	if (ray_plane(ray_point, ray_direction, point_0, intersection_normal, intersection))
	{
		LLVector3 side_20 = point_0 - point_2;
		return (intersection_normal * (side_01 % (intersection - point_0)) >= 0.0f &&
			intersection_normal * (side_12 % (intersection - point_1)) >= 0.0f &&
			intersection_normal * (side_20 % (intersection - point_2)) >= 0.0f);
	}
	return false;
}

// S24 PERF
bool ray_sphere(const LLVector3& ray_point, const LLVector3& ray_direction,
	const LLVector3& sphere_center, F32 sphere_radius,
	LLVector3& intersection, LLVector3& intersection_normal)
{
	LLVector3 ray_to_sphere = sphere_center - ray_point;
	F32 dot = ray_to_sphere * ray_direction;

	LLVector3 closest_approach = dot * ray_direction - ray_to_sphere;
	F32 shortest_distance = closest_approach.magVecSquared();
	if (shortest_distance > sphere_radius * sphere_radius)
	{
		return false;
	}

	F32 half_chord = sqrtf(sphere_radius * sphere_radius - shortest_distance);
	closest_approach = sphere_center + closest_approach;

	// initial intersection point
	intersection.mV[0] = std::fma(half_chord, ray_direction.mV[0], closest_approach.mV[0]);
	intersection.mV[1] = std::fma(half_chord, ray_direction.mV[1], closest_approach.mV[1]);
	intersection.mV[2] = std::fma(half_chord, ray_direction.mV[2], closest_approach.mV[2]);

	if (ray_direction * (intersection - ray_point) < 0.0f)
	{
		return false;
	}

	shortest_distance = ray_direction * ((closest_approach - half_chord * ray_direction) - ray_point);
	if (shortest_distance > 0.0f)
	{
		intersection.mV[0] = std::fma(-2.0f * half_chord, ray_direction.mV[0], intersection.mV[0]);
		intersection.mV[1] = std::fma(-2.0f * half_chord, ray_direction.mV[1], intersection.mV[1]);
		intersection.mV[2] = std::fma(-2.0f * half_chord, ray_direction.mV[2], intersection.mV[2]);
	}

	intersection_normal = intersection - sphere_center;
	if (sphere_radius > 0.0f)
	{
		intersection_normal *= 1.0f / sphere_radius;
	}
	else
	{
		intersection_normal.setVec(0.0f, 0.0f, 0.0f);
	}

	return true;
}

bool ray_tetrahedron(const LLVector3& ray_point, const LLVector3& ray_direction,
	const LLVector3& t_center, const LLVector3& t_scale, const LLQuaternion& t_rotation,
	LLVector3& intersection, LLVector3& intersection_normal)
{
	F32 a = 0.5f * F_SQRT3;             // height of unit triangle
	F32 b = 1.0f / F_SQRT3;             // distance of center of unit triangle to each point
	F32 c = F_SQRT2 / F_SQRT3;          // height of unit tetrahedron
	F32 d = 0.5f * F_SQRT3 / F_SQRT2;   // distance of center of tetrahedron to each point

	// if we want the tetrahedron to have unit height (c = 1.0) then we need to divide
	// each constant by hieght of a unit tetrahedron
	F32 oo_c = 1.0f / c;
	a = a * oo_c;
	b = b * oo_c;
	c = 1.0f;
	d = d * oo_c;
	F32 e = 0.5f * oo_c;

	LLVector3 point0(0.0f, 0.0f, t_scale.mV[VZ] * d);
	LLVector3 point1(t_scale.mV[VX] * b, 0.0f, t_scale.mV[VZ] * (d - c));
	LLVector3 point2(t_scale.mV[VX] * (b - a), e * t_scale.mV[VY], t_scale.mV[VZ] * (d - c));
	LLVector3 point3(t_scale.mV[VX] * (b - a), -e * t_scale.mV[VY], t_scale.mV[VZ] * (d - c));

	// transform these points into absolute frame
	point0 = (point0 * t_rotation) + t_center;
	point1 = (point1 * t_rotation) + t_center;
	point2 = (point2 * t_rotation) + t_center;
	point3 = (point3 * t_rotation) + t_center;

	// test ray intersection for each face
	bool b_hit = false;
	LLVector3 face_intersection, face_normal;
	F32 distance_squared = 1.0e12f;
	F32 temp;

	// face 0
	if (ray_direction * ((point2 - point1) % (point0 - point1)) < 0.0f &&
		ray_triangle(ray_point, ray_direction, point1, point2, point0, intersection, intersection_normal))
	{
		distance_squared = (ray_point - intersection).magVecSquared();
		b_hit = true;
	}

	// face 1
	if (ray_direction * ((point3 - point2) % (point0 - point2)) < 0.0f &&
		ray_triangle(ray_point, ray_direction, point2, point3, point0, face_intersection, face_normal))
	{
		if (b_hit)
		{
			temp = (ray_point - face_intersection).magVecSquared();
			if (temp < distance_squared)
			{
				distance_squared = temp;
				intersection = face_intersection;
				intersection_normal = face_normal;
			}
		}
		else
		{
			distance_squared = (ray_point - face_intersection).magVecSquared();
			intersection = face_intersection;
			intersection_normal = face_normal;
			b_hit = true;
		}
	}

	// face 2
	if (ray_direction * ((point1 - point3) % (point0 - point3)) < 0.0f &&
		ray_triangle(ray_point, ray_direction, point3, point1, point0, face_intersection, face_normal))
	{
		if (b_hit)
		{
			temp = (ray_point - face_intersection).magVecSquared();
			if (temp < distance_squared)
			{
				distance_squared = temp;
				intersection = face_intersection;
				intersection_normal = face_normal;
			}
		}
		else
		{
			distance_squared = (ray_point - face_intersection).magVecSquared();
			intersection = face_intersection;
			intersection_normal = face_normal;
			b_hit = true;
		}
	}

	// face 3
	if (ray_direction * ((point2 - point3) % (point1 - point3)) < 0.0f &&
		ray_triangle(ray_point, ray_direction, point3, point2, point1, face_intersection, face_normal))
	{
		if (b_hit)
		{
			temp = (ray_point - face_intersection).magVecSquared();
			if (temp < distance_squared)
			{
				intersection = face_intersection;
				intersection_normal = face_normal;
			}
		}
		else
		{
			intersection = face_intersection;
			intersection_normal = face_normal;
			b_hit = true;
		}
	}

	return b_hit;
}

bool linesegment_sphere(const LLVector3& point_a, const LLVector3& point_b,
	const LLVector3& sphere_center, F32 sphere_radius,
	LLVector3& intersection, LLVector3& intersection_normal)
{
	LLVector3 ray_direction = point_b - point_a;
	F32 segment_length = ray_direction.normVec();

	if (ray_sphere(point_a, ray_direction, sphere_center, sphere_radius, intersection, intersection_normal))
	{
		LLVector3 diff = point_a - intersection;
		if ((segment_length * segment_length) >= diff.magVecSquared())
		{
			return true;
		}
	}
	return false;
}

bool linesegment_tetrahedron(const LLVector3& point_a, const LLVector3& point_b,
	const LLVector3& t_center, const LLVector3& t_scale, const LLQuaternion& t_rotation,
	LLVector3& intersection, LLVector3& intersection_normal)
{
	LLVector3 ray_direction = point_b - point_a;
	F32 segment_length = ray_direction.normVec();

	if (ray_tetrahedron(point_a, ray_direction, t_center, t_scale, t_rotation, intersection, intersection_normal))
	{
		LLVector3 diff = intersection - point_a;
		if ((segment_length * segment_length) >= diff.magVecSquared())
		{
			return true;
		}
	}
	return false;
}

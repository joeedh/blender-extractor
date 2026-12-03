#pragma once

/** \file
 * Rotation and matrix math for the object and armature exporters.
 *
 * Matrices are stored as Blender stores them in DNA: `m[column][row]`, so `m[3]` holds
 * the translation of a 4x4 matrix. They act on column vectors: `M * v`.
 *
 * Euler angles are stored as (x, y, z) angles in radians, whatever the order. The order
 * names the sequence in which the axes are applied: "XYZ" rotates about X first, then Y,
 * then Z, so its matrix is `Rz * Ry * Rx`.
 */

namespace bx::exporter {

struct Mat3 {
  float m[3][3];
};

struct Mat4 {
  float m[4][4];
};

Mat3 mat3_identity();
Mat4 mat4_identity();

/** `order` is a rotation mode from 1 (XYZ) to 6 (ZYX). */
Mat3 euler_to_mat3(const float euler[3], int order);

/** (w, x, y, z). The quaternion is normalized first. A zero quaternion counts as
 * (0, 1, 0, 0), a half turn about X, because that is what Blender makes of it. */
Mat3 quat_to_mat3(const float quat[4]);

/** A zero axis gives the identity. The axis need not be normalized. */
Mat3 axis_angle_to_mat3(const float axis[3], float angle);

Mat3 mul(const Mat3 &a, const Mat3 &b);
Mat4 mul(const Mat4 &a, const Mat4 &b);

/** Inverse by Gauss-Jordan elimination in double precision. Returns false, leaving `out`
 * as the identity, when the matrix is singular. */
bool invert(const Mat4 &a, Mat4 &out);

/** The stored rotation fields of an object or pose bone, as one matrix. */
struct Rotation {
  int mode = 1; ///< rotation mode: 0 quaternion, 1-6 Euler, -1 axis-angle
  float euler[3] = {0, 0, 0};
  float quat[4] = {1, 0, 0, 0};
  float axis[3] = {0, 1, 0};
  float angle = 0;
};
Mat3 rotation_matrix(const Rotation &r);

/** translation * rotation * scale. */
Mat4 compose(const float location[3], const Mat3 &rotation, const float scale[3]);

} // namespace bx::exporter

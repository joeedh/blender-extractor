#include "export/transform.h"

#include <cmath>

namespace bx::exporter {

namespace {

/* Rotation by `angle` about axis 0 (X), 1 (Y) or 2 (Z), for column vectors:
 *
 *   Rx = | 1  0  0 |   Ry = |  c  0  s |   Rz = | c -s  0 |
 *        | 0  c -s |        |  0  1  0 |        | s  c  0 |
 *        | 0  s  c |        | -s  0  c |        | 0  0  1 |
 *
 * Written as m[column][row]. */
Mat3 axis_rotation(int axis, float angle)
{
  const float c = std::cos(angle);
  const float s = std::sin(angle);
  Mat3 r = mat3_identity();
  const int i = (axis + 1) % 3;
  const int j = (axis + 2) % 3;
  r.m[i][i] = c;
  r.m[j][j] = c;
  r.m[i][j] = s;
  r.m[j][i] = -s;
  return r;
}

} // namespace

Mat3 mat3_identity()
{
  return Mat3{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
}

Mat4 mat4_identity()
{
  return Mat4{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
}

Mat3 euler_to_mat3(const float euler[3], int order)
{
  /* The axes in the order they are applied; the matrix is last * middle * first. */
  static constexpr int sequences[6][3] = {
      {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
  const int *seq = sequences[(order >= 1 && order <= 6 ? order : 1) - 1];
  const Mat3 first = axis_rotation(seq[0], euler[seq[0]]);
  const Mat3 middle = axis_rotation(seq[1], euler[seq[1]]);
  const Mat3 last = axis_rotation(seq[2], euler[seq[2]]);
  return mul(last, mul(middle, first));
}

Mat3 quat_to_mat3(const float quat[4])
{
  double q[4] = {quat[0], quat[1], quat[2], quat[3]};
  const double len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (len == 0.0) {
    q[0] = 0, q[1] = 1, q[2] = 0, q[3] = 0;
  } else {
    for (double &v : q) {
      v /= len;
    }
  }
  const double w = q[0], x = q[1], y = q[2], z = q[3];
  /* The rotation of a unit quaternion, row by row:
   *   | 1-2(yy+zz)   2(xy-wz)    2(xz+wy) |
   *   |  2(xy+wz)   1-2(xx+zz)   2(yz-wx) |
   *   |  2(xz-wy)    2(yz+wx)   1-2(xx+yy) | */
  Mat3 r;
  r.m[0][0] = float(1 - 2 * (y * y + z * z));
  r.m[1][0] = float(2 * (x * y - w * z));
  r.m[2][0] = float(2 * (x * z + w * y));
  r.m[0][1] = float(2 * (x * y + w * z));
  r.m[1][1] = float(1 - 2 * (x * x + z * z));
  r.m[2][1] = float(2 * (y * z - w * x));
  r.m[0][2] = float(2 * (x * z - w * y));
  r.m[1][2] = float(2 * (y * z + w * x));
  r.m[2][2] = float(1 - 2 * (x * x + y * y));
  return r;
}

Mat3 axis_angle_to_mat3(const float axis[3], float angle)
{
  const double len = std::sqrt(double(axis[0]) * axis[0] + double(axis[1]) * axis[1] +
                               double(axis[2]) * axis[2]);
  if (len == 0.0) {
    return mat3_identity();
  }
  const double n[3] = {axis[0] / len, axis[1] / len, axis[2] / len};
  const double c = std::cos(angle);
  const double s = std::sin(angle);
  /* Rodrigues: R = c I + s [n]x + (1 - c) n n^T, where [n]x is the cross-product matrix.
   */
  const double cross[3][3] = {{0, -n[2], n[1]}, {n[2], 0, -n[0]}, {-n[1], n[0], 0}};
  Mat3 r;
  for (int row = 0; row < 3; row++) {
    for (int col = 0; col < 3; col++) {
      const double id = row == col ? 1.0 : 0.0;
      r.m[col][row] = float(c * id + s * cross[row][col] + (1 - c) * n[row] * n[col]);
    }
  }
  return r;
}

Mat3 mul(const Mat3 &a, const Mat3 &b)
{
  Mat3 r;
  for (int col = 0; col < 3; col++) {
    for (int row = 0; row < 3; row++) {
      float sum = 0;
      for (int k = 0; k < 3; k++) {
        sum += a.m[k][row] * b.m[col][k];
      }
      r.m[col][row] = sum;
    }
  }
  return r;
}

Mat4 mul(const Mat4 &a, const Mat4 &b)
{
  Mat4 r;
  for (int col = 0; col < 4; col++) {
    for (int row = 0; row < 4; row++) {
      float sum = 0;
      for (int k = 0; k < 4; k++) {
        sum += a.m[k][row] * b.m[col][k];
      }
      r.m[col][row] = sum;
    }
  }
  return r;
}

bool invert(const Mat4 &a, Mat4 &out)
{
  /* Gauss-Jordan on [A | I], with partial pivoting; rows of A are a.m[*][row]. */
  double w[4][8];
  for (int row = 0; row < 4; row++) {
    for (int col = 0; col < 4; col++) {
      w[row][col] = a.m[col][row];
      w[row][col + 4] = row == col ? 1.0 : 0.0;
    }
  }
  out = mat4_identity();
  for (int col = 0; col < 4; col++) {
    int pivot = col;
    for (int row = col + 1; row < 4; row++) {
      if (std::fabs(w[row][col]) > std::fabs(w[pivot][col])) {
        pivot = row;
      }
    }
    if (w[pivot][col] == 0.0) {
      return false;
    }
    for (int k = 0; k < 8; k++) {
      const double t = w[col][k];
      w[col][k] = w[pivot][k];
      w[pivot][k] = t;
    }
    const double inv = 1.0 / w[col][col];
    for (int k = 0; k < 8; k++) {
      w[col][k] *= inv;
    }
    for (int row = 0; row < 4; row++) {
      if (row != col && w[row][col] != 0.0) {
        const double f = w[row][col];
        for (int k = 0; k < 8; k++) {
          w[row][k] -= f * w[col][k];
        }
      }
    }
  }
  for (int row = 0; row < 4; row++) {
    for (int col = 0; col < 4; col++) {
      out.m[col][row] = float(w[row][col + 4]);
    }
  }
  return true;
}

Mat3 rotation_matrix(const Rotation &r)
{
  if (r.mode == 0) {
    return quat_to_mat3(r.quat);
  }
  if (r.mode == -1) {
    return axis_angle_to_mat3(r.axis, r.angle);
  }
  return euler_to_mat3(r.euler, r.mode);
}

Mat4 compose(const float location[3], const Mat3 &rotation, const float scale[3])
{
  Mat4 r = mat4_identity();
  for (int col = 0; col < 3; col++) {
    for (int row = 0; row < 3; row++) {
      r.m[col][row] = rotation.m[col][row] * scale[col];
    }
    r.m[3][col] = location[col];
  }
  return r;
}

} // namespace bx::exporter

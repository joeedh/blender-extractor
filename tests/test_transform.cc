/* Rotation and matrix math (src/export/transform.h), against values worked out by hand.
 */

#include "export/transform.h"

#include "litestl/tests/test_util.h"

#include <cmath>

using namespace bx::exporter;

test_init;

namespace {

constexpr float HALF_PI = 1.57079632679f;

bool near(float a, float b)
{
  return std::fabs(a - b) < 1e-6f;
}

/* Applies `m` to the column vector v. */
void apply(const Mat3 &m, const float v[3], float out[3])
{
  for (int row = 0; row < 3; row++) {
    out[row] = m.m[0][row] * v[0] + m.m[1][row] * v[1] + m.m[2][row] * v[2];
  }
}

bool maps(const Mat3 &m, float x, float y, float z, float ex, float ey, float ez)
{
  const float v[3] = {x, y, z};
  float r[3];
  apply(m, v, r);
  return near(r[0], ex) && near(r[1], ey) && near(r[2], ez);
}

void check_axes()
{
  /* A quarter turn about each axis, counter-clockwise looking down the axis. */
  const float x[3] = {HALF_PI, 0, 0};
  const float y[3] = {0, HALF_PI, 0};
  const float z[3] = {0, 0, HALF_PI};
  test_assert(maps(euler_to_mat3(x, 1), 0, 1, 0, 0, 0, 1));
  test_assert(maps(euler_to_mat3(y, 1), 0, 0, 1, 1, 0, 0));
  test_assert(maps(euler_to_mat3(z, 1), 1, 0, 0, 0, 1, 0));
}

void check_orders()
{
  /* X then Z (XYZ, XZY): X turns +Y into +Z, Z leaves +Z alone. */
  const float xz[3] = {HALF_PI, 0, HALF_PI};
  test_assert(maps(euler_to_mat3(xz, 1), 0, 1, 0, 0, 0, 1));
  test_assert(maps(euler_to_mat3(xz, 2), 0, 1, 0, 0, 0, 1));
  /* Z then X (ZXY, ZYX): Z turns +Y into -X, which X leaves alone. */
  test_assert(maps(euler_to_mat3(xz, 5), 0, 1, 0, -1, 0, 0));
  test_assert(maps(euler_to_mat3(xz, 6), 0, 1, 0, -1, 0, 0));
  /* Y then Z (YZX) against Z then Y (ZYX), on +X. */
  const float yz[3] = {0, HALF_PI, HALF_PI};
  test_assert(maps(euler_to_mat3(yz, 4), 1, 0, 0, 0, 0, -1));
  test_assert(maps(euler_to_mat3(yz, 6), 1, 0, 0, 0, 0, -1) == false);
  test_assert(maps(euler_to_mat3(yz, 6), 1, 0, 0, 0, 1, 0));
}

void check_quaternions()
{
  const float s = std::sqrt(0.5f);
  const float about_z[4] = {s, 0, 0, s};
  test_assert(maps(quat_to_mat3(about_z), 1, 0, 0, 0, 1, 0));
  /* Not normalized: the same rotation. */
  const float scaled[4] = {3 * s, 0, 0, 3 * s};
  test_assert(maps(quat_to_mat3(scaled), 1, 0, 0, 0, 1, 0));
  /* Zero: a half turn about X, as in Blender. */
  const float zero[4] = {0, 0, 0, 0};
  test_assert(maps(quat_to_mat3(zero), 0, 1, 0, 0, -1, 0));
}

void check_axis_angle()
{
  const float axis[3] = {0, 0, 5};
  test_assert(maps(axis_angle_to_mat3(axis, HALF_PI), 1, 0, 0, 0, 1, 0));
  const float none[3] = {0, 0, 0};
  test_assert(maps(axis_angle_to_mat3(none, 1.0f), 1, 2, 3, 1, 2, 3));
}

void check_compose_and_invert()
{
  const float loc[3] = {1, 2, 3};
  const float scale[3] = {2, 3, 4};
  const float z[3] = {0, 0, HALF_PI};
  const Mat4 m = compose(loc, euler_to_mat3(z, 1), scale);
  /* (1, 0, 0) scales to (2, 0, 0), turns to (0, 2, 0), moves to (1, 4, 3). */
  test_assert(near(m.m[0][0] + m.m[3][0], 1) && near(m.m[0][1] + m.m[3][1], 4));
  test_assert(near(m.m[3][2], 3));

  Mat4 inv;
  test_assert(invert(m, inv));
  const Mat4 id = mul(m, inv);
  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < 4; r++) {
      test_assert(std::fabs(id.m[c][r] - (c == r ? 1.0f : 0.0f)) < 1e-5f);
    }
  }
  Mat4 singular = mat4_identity();
  singular.m[1][1] = 0;
  test_assert(!invert(singular, inv));
}

} // namespace

int main()
{
  check_axes();
  check_orders();
  check_quaternions();
  check_axis_angle();
  check_compose_and_invert();
  return test_end();
}

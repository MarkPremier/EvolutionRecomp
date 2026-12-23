/* Widescreen on fixed-function draws (issue #52): narrowed about the view's
 * centre, as a vertex program's are, not about the screen's left edge. */
#include <cassert>
#include <cmath>
#include "../../../xboxrecomp_fork/src/kernel/nv2a_gpu.cpp"

extern "C" {
void (*g_xbox_path_hook)(const char *) = nullptr;
int nv2a_pb_exec_batch_spans(float) { assert(false); return 0; }
void xbox_Nv2aAcknowledgeHandshakes(void) { assert(false); }
void xbox_CloakMarker(const char *) { assert(false); }
void xbox_FramebufferSize(uint32_t *, uint32_t *) { assert(false); }
}

static float rows[192][4];
static const float screen[4] = {640, 480, 0, 0};

/* The composite of a camera looking along `yaw`/`pitch` from `eye`, for a
 * viewport centred on (cx, cy), as Direct3D gives it to the console: pixels. */
static void camera(float yaw, float pitch, const float *eye, float cx, float cy, float sx, float sy, float bias)
{
    float forward[3] = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    float right[3] = {std::cos(yaw), 0, -std::sin(yaw)};
    float up[3] = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)};
    std::memset(rows, 0, sizeof rows);
    for (int i = 0; i < 3; i++) {
        rows[0][i] = sx * right[i] + cx * forward[i];
        rows[1][i] = -sy * up[i] + cy * forward[i];
        rows[3][i] = forward[i];
    }
    for (int row : {0, 1, 3}) rows[row][3] = -(rows[row][0] * eye[0] + rows[row][1] * eye[1] + rows[row][2] * eye[2]);
    rows[59][0] = rows[59][1] = bias;
}

static void project(const float *p, float *pixel)
{
    float w = rows[3][0] * p[0] + rows[3][1] * p[1] + rows[3][2] * p[2] + rows[3][3];
    for (int axis = 0; axis < 2; axis++)
        pixel[axis] = (rows[axis][0] * p[0] + rows[axis][1] * p[1] + rows[axis][2] * p[2] + rows[axis][3]) / w + rows[59][axis];
}

static bool close_to(float a, float b) { return std::fabs(a - b) < 0.05f; }

int main()
{
    const float eye[3] = {120, -35, 900};
    const float views[][4] = {{320, 240, 320, 320}, {160, 120, 160, 160}, {480, 360, 160, 160}, {320, 120, 320, 320}};
    for (const auto &view : views)
        for (float wide : {4.0f / 3.0f, 7.0f / 4.0f, 1.2f})
            for (int axis = 0; axis < 2; axis++) {
                float factor = axis ? wide : 1.0f / wide, bias = 0.53125f;
                camera(0.7f, -0.3f, eye, view[0], view[1], view[2], view[3], bias);
                float points[4][3], before[4][2], after[4][2];
                for (int i = 0; i < 4; i++)   /* ahead: dead centre, then off to the sides */
                    for (int c = 0; c < 3; c++)
                        points[i][c] = eye[c] + 200 * rows[3][c] + (i == 1) * 40 * std::cos(0.7f + c) +
                                       (i == 2) * 25 * (c == 1) - (i == 3) * 60 * (c == 0);
                for (int i = 0; i < 4; i++) project(points[i], before[i]);
                scale_fixed_projection(rows, axis, factor, screen);
                for (int i = 0; i < 4; i++) {
                    project(points[i], after[i]);
                    float centre = view[axis] + bias;
                    assert(close_to(after[i][axis], centre + (before[i][axis] - centre) * factor));
                    assert(close_to(after[i][!axis], before[i][!axis]));
                }
                assert(close_to(before[0][0], view[0] + bias) && close_to(after[0][0], before[0][0]));
            }
    /* Not a view (flat, w always 1): about the middle of the screen. */
    std::memset(rows, 0, sizeof rows);
    rows[0][0] = rows[1][1] = rows[3][3] = 1;
    float left[3] = {100, 50, 0}, middle[3] = {320, 240, 0}, pixel[2];
    scale_fixed_projection(rows, 0, 0.75f, screen);
    project(middle, pixel); assert(close_to(pixel[0], 320) && close_to(pixel[1], 240));
    project(left, pixel); assert(close_to(pixel[0], 155) && close_to(pixel[1], 50));
    std::puts("PASS: fixed-function draws widen about the view's centre (full screen and split screen, x and y)");
    return 0;
}

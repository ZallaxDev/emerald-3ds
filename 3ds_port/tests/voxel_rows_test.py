"""A chunk's parts cut to the rows in the picture (voxel_chunk_rows.h and
PartRowsSeen of ctr_voxel.c): every triangle kept once, and none with a point
in the picture left out, whatever the camera's angle, its height or the
chunk's place."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


HEAD = r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "voxel_chunk_rows.h"
#define VOXEL_ROWS_ALL (VOXEL_ROWS << 4)
typedef struct { float x, y, z, w; } VoxelPlane;
typedef struct { struct { float box[1][1][6]; VoxelRowSpan row[1][1][VOXEL_ROWS]; } parts; } VoxelChunk;
static VoxelPlane sFrustum[4];
static bool sFrustumValid = true;
'''

BODY = r'''
static uint32_t seed = 7;
static float Random(float lo, float hi)
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return lo + (hi - lo) * (float)(seed % 65536u) / 65535.0f;
}

/* The four side planes of a camera pitched down `pitch`, `back` from (tx, ty, tz). */
static void Camera(float pitch, float back, float tx, float ty, float tz)
{
    float s = sinf(pitch), c = cosf(pitch), ty2 = tanf(0.35f), tx2 = ty2 * 400.0f / 240.0f;
    float f[3] = {0, -s, -c}, u[3] = {0, c, -s}, eye[3] = {tx, ty + s * back, tz + c * back};

    for (int i = 0; i < 4; ++i)
    {
        float sign = i & 1 ? -1.0f : 1.0f, n[3];

        for (int a = 0; a < 3; ++a)
            n[a] = i < 2 ? f[a] + sign * (a == 0 ? 1.0f : 0.0f) / tx2 : f[a] + sign * u[a] / ty2;
        sFrustum[i] = (VoxelPlane){n[0], n[1], n[2], -(n[0] * eye[0] + n[1] * eye[1] + n[2] * eye[2])};
    }
}

static bool Inside(float x, float y, float z)
{
    for (int i = 0; i < 4; ++i)
        if (sFrustum[i].x * x + sFrustum[i].y * y + sFrustum[i].z * z + sFrustum[i].w < 0.0f)
            return false;
    return true;
}

#define MOST 900u
int main(void)
{
    static VoxelGpuVertex v[MOST];
    static uint16_t index[MOST], was[MOST], room[MOST];
    static uint8_t rowOf[MOST / 3u];
    unsigned long inside = 0, drawn = 0, all = 0;

    for (unsigned round = 0; round < 4000; ++round)
    {
        unsigned count = round % 50u == 0 ? 0 : 3u * (1u + (unsigned)Random(0, MOST / 3u - 1u));
        VoxelChunk chunk;
        float *box = chunk.parts.box[0][0], tall = Random(0.0f, 12.0f), deep = Random(-12.0f, 0.0f);
        int wx = (int)Random(-20, 20), wz = (int)Random(-20, 20);
        uint16_t end[VOXEL_ROWS - 1u];
        unsigned rows, first, last;

        for (int a = 0; a < 3; ++a) { box[a] = 1e9f; box[3 + a] = -1e9f; }
        for (unsigned t = 0; t < count; t += 3)
        {
            float x = Random(0, 8), y = Random(deep, tall), z = Random(0, 8) + y;

            for (unsigned k = 0; k < 3; ++k)
            {
                float p[3] = {x + Random(-1.5f, 1.5f), y + Random(-1.5f, 1.5f), z + Random(-1.5f, 1.5f)};
                float w = p[2] - p[1];
                VoxelGpuVertex *g = &v[t + k];

                memset(g, 0, sizeof(*g));
                g->x = (int16_t)lrintf(p[0] * VOXEL_POS_SCALE);
                g->y = (int16_t)lrintf(p[1] * VOXEL_POS_SCALE);
                g->z = (int16_t)lrintf(p[2] * VOXEL_POS_SCALE);
                index[t + k] = was[t + k] = (uint16_t)(t + k);
                box[0] = fminf(box[0], p[0]); box[3] = fmaxf(box[3], p[0]);
                box[1] = fminf(box[1], p[1]); box[4] = fmaxf(box[4], p[1]);
                box[2] = fminf(box[2], w); box[5] = fmaxf(box[5], w);
            }
        }
        for (unsigned r = 0; r < VOXEL_ROWS; ++r)
            chunk.parts.row[0][0][r] = (VoxelRowSpan){INT16_MAX, INT16_MIN};
        if (count == 0)
            for (int a = 0; a < 6; ++a) box[a] = 0;
        VoxelRows_Sort(index, count, v, (int)(box[2] * VOXEL_POS_SCALE), (int)(box[5] * VOXEL_POS_SCALE),
                       rowOf, room, end, chunk.parts.row[0][0]);
        /* each triangle once, whole, in its order within the row */
        {
            static bool seen[MOST];
            unsigned r = 0;

            memset(seen, 0, sizeof(seen));
            for (unsigned t = 0; t < count; t += 3)
            {
                assert(index[t] % 3u == 0 && index[t + 1] == index[t] + 1u && index[t + 2] == index[t] + 2u);
                assert(!seen[index[t]]);
                seen[index[t]] = true;
                while (r < VOXEL_ROWS - 1u && t >= end[r]) ++r;
                assert(rowOf[index[t] / 3u] == r);
                if (t > (r ? end[r - 1u] : 0u)) assert(index[t] > index[t - 3u]);
            }
        }
        Camera(Random(0.35f, 1.45f), Random(4.0f, 24.0f), Random(-8, 8), Random(-2, 10), Random(-8, 8));
        rows = PartRowsSeen(&chunk, wx, wz, 0, 0);
        first = (rows & 15u) != 0 ? end[(rows & 15u) - 1u] : 0u;
        last = rows == 0 ? 0u : (rows >> 4) < VOXEL_ROWS ? end[(rows >> 4) - 1u] : count;
        all += count;
        drawn += last > first ? last - first : 0u;
        for (unsigned t = 0; t < count; t += 3)
        {
            bool in = false;

            for (unsigned i = 0; i <= 6 && !in; ++i)
                for (unsigned j = 0; i + j <= 6 && !in; ++j)
                {
                    float a = i / 6.0f, b = j / 6.0f, c = 1.0f - a - b;
                    const VoxelGpuVertex *p = &v[index[t]], *q = &v[index[t + 1]], *s = &v[index[t + 2]];

                    in = Inside(wx + (a * p->x + b * q->x + c * s->x) / VOXEL_POS_SCALE,
                                (a * p->y + b * q->y + c * s->y) / VOXEL_POS_SCALE,
                                wz + (a * p->z + b * q->z + c * s->z) / VOXEL_POS_SCALE);
                }
            inside += in ? 3 : 0;
            assert(!in || (t >= first && t < last));
        }
    }
    assert(inside > 100000 && drawn < all);
    printf("PASS chunk rows: %lu vertices, %lu in the picture, %lu drawn, none of those left out\n", all, inside, drawn);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default='gcc')
    args = parser.parse_args()
    voxel = (ROOT / 'src/voxel/ctr_voxel.c').read_text(encoding='utf-8')
    source = HEAD + function(voxel, 'static unsigned PartRowsSeen(') + BODY
    (ROOT / 'build').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='voxel-rows-', dir=ROOT / 'build') as folder:
        path = Path(folder)
        (path / 'rows.c').write_text(source, encoding='utf-8')
        subprocess.run([args.cc, '-std=gnu99', '-O2', '-Wall', '-Wextra', '-Werror', f'-I{ROOT / "src/voxel"}',
                        str(path / 'rows.c'), '-lm', '-o', str(path / 'rows.exe')], check=True)
        subprocess.run([str(path / 'rows.exe')], check=True)


if __name__ == '__main__':
    main()

/*
 * The 2D field's pan on the voxel camera (VoxelCamera_Pan): the camera moved
 * by a pan of so many GBA pixels must move the ground at the target by that
 * many pixels of the 240-pixel picture, the other way, at every pitch and
 * zoom the options give and through the swoop to the 2D field; and the next
 * follow step must take it off again, so a shake never drifts the camera.
 *
 * And the camera of the areas that want a close view (3ds_close_view.h).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/voxel/voxel_camera.c"

/* What voxel_camera.c asks of the rest of the port. */
static int sPitch = 40, sZoom = 100;
int CtrSettings_VoxelPitch(void) { return sPitch; }
int CtrSettings_VoxelZoom(void) { return sZoom; }
static bool sClose;
bool CtrCloseView_Wanted(void) { return sClose; }
bool VoxelWorld_MapIsConnected(void) { return true; }
void VoxelWorld_GetMapDimensions(int *width, int *height) { *width = *height = 40; }
const VoxelMapInstance *VoxelWorld_Instance(unsigned index) { (void)index; return NULL; }
unsigned VoxelWorld_ClosedEdges(void) { return 0; }
float VoxelRelief_Base(const VoxelMapInstance *inst) { (void)inst; return 0.0f; }
float VoxelRelief_Lean(void) { return 0.0f; }
float CtrFieldView_Limit(float at, float before, float after, float low, float high, unsigned closed)
{ (void)before; (void)after; (void)low; (void)high; (void)closed; return at; }
void CtrFieldView_SetVoxelShift(int x, int y) { (void)x; (void)y; }

static int sFailures;

/* Where a world point lands on the picture, pixels from its middle, right
 * and down: a pinhole camera from the eye to the target, as Mtx_LookAt and
 * Mtx_Persp make it (ctr_voxel.c, CameraMatrices). */
static void Project(const VoxelCamera *cam, float px, float py, float pz, float *sx, float *sy)
{
    float fx = cam->targetX - cam->x, fy = cam->targetY - cam->y, fz = cam->targetZ - cam->z;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    float rx, ry, rz, rl, ux, uy, uz, dx, dy, dz, depth, t;

    fx /= fl; fy /= fl; fz /= fl;
    /* right = forward x up(0,1,0) */
    rx = -fz; ry = 0.0f; rz = fx;
    rl = sqrtf(rx * rx + rz * rz);
    rx /= rl; rz /= rl;
    /* up = right x forward */
    ux = ry * fz - rz * fy;
    uy = rz * fx - rx * fz;
    uz = rx * fy - ry * fx;
    dx = px - cam->x; dy = py - cam->y; dz = pz - cam->z;
    depth = dx * fx + dy * fy + dz * fz;
    t = tanf(cam->fov * 0.5f * VOXEL_DEG_TO_RAD);
    *sx = (dx * rx + dy * ry + dz * rz) / depth / t * (VOXEL_PICTURE_HEIGHT * 0.5f);
    *sy = -(dx * ux + dy * uy + dz * uz) / depth / t * (VOXEL_PICTURE_HEIGHT * 0.5f);
}

static void Expect(const char *what, float got, float want, float tolerance)
{
    if (fabsf(got - want) > tolerance)
    {
        printf("FAIL %s: %.4f, not %.4f\n", what, got, want);
        ++sFailures;
    }
}

static void CheckPan(int pitch, int zoom, float swoop, float panX, float panY)
{
    VoxelCamera cam;
    float gx, gz, sx, sy;
    char what[96];

    sPitch = pitch;
    sZoom = zoom;
    VoxelCamera_Init(&cam);
    VoxelCamera_SetGround(&cam, 2.0f, 1);
    VoxelCamera_Snap(&cam, 30.0f, 20.0f);
    VoxelCamera_Swoop(&cam, swoop);
    gx = cam.targetX;
    gz = cam.targetZ;
    VoxelCamera_Pan(&cam, panX, panY);

    /* The ground the camera looked at, where the pan has moved it to: the
     * picture moves as the GBA's does, left for a pan right, up for down. */
    Project(&cam, gx, cam.ground, gz, &sx, &sy);
    snprintf(what, sizeof(what), "pitch %d zoom %d swoop %.1f pan %+.0f,%+.0f", pitch, zoom, swoop,
             panX, panY);
    Expect(what, sx, -panX, 0.05f);
    Expect(what, sy, -panY, 0.05f);

    /* The next follow step takes the pan off before it follows: with the
     * player where it was, the camera's target is back where it was. */
    VoxelCamera_Update(&cam, 30.0f, 20.0f);
    snprintf(what, sizeof(what), "pitch %d: no drift after the pan", pitch);
    Expect(what, cam.targetX, 30.0f + VOXEL_TILE_MIDDLE, 0.0001f);
    Expect(what, cam.targetZ, 20.0f, 0.0001f);
}

int main(void)
{
    static const int pitches[] = {34, 37, 40, 43, 46};
    static const int zooms[] = {70, 100, 130};
    static const float pans[][2] = {{0, 3}, {0, -2}, {4, 0}, {-8, 0}, {3, -3}};

    for (unsigned p = 0; p < sizeof(pitches) / sizeof(pitches[0]); ++p)
        for (unsigned z = 0; z < sizeof(zooms) / sizeof(zooms[0]); ++z)
            for (unsigned n = 0; n < sizeof(pans) / sizeof(pans[0]); ++n)
                CheckPan(pitches[p], zooms[z], 0.0f, pans[n][0], pans[n][1]);

    /* The swoop's top is orthographic (ctr_voxel.c, CameraMatrices): 15
     * tiles of ground up the 240-pixel picture, foreshortened by its 45
     * degrees - a pixel is the same ground there as the perspective's. */
    {
        VoxelCamera cam;
        float across, along;

        sPitch = 40;
        sZoom = 100;
        VoxelCamera_Init(&cam);
        VoxelCamera_Snap(&cam, 30.0f, 20.0f);
        VoxelCamera_Swoop(&cam, 1.0f);
        VoxelCamera_PixelGround(&cam, &across, &along);
        Expect("swoop top: across", across, 2.0f * VOXEL_SWOOP_HALF_TILES
               * sinf(VOXEL_SWOOP_PITCH * VOXEL_DEG_TO_RAD) / VOXEL_PICTURE_HEIGHT, 0.0001f);
        Expect("swoop top: along", along, 2.0f * VOXEL_SWOOP_HALF_TILES / VOXEL_PICTURE_HEIGHT, 0.0001f);
    }

    /* A close view: as near with every option, at once on a cut; the same
     * camera as before once out of it. */
    for (unsigned p = 0; p < sizeof(pitches) / sizeof(pitches[0]); ++p)
        for (unsigned z = 0; z < sizeof(zooms) / sizeof(zooms[0]); ++z)
        {
            VoxelCamera cam;
            float pitch, distance;

            sPitch = pitches[p];
            sZoom = zooms[z];
            VoxelCamera_Init(&cam);
            VoxelCamera_Snap(&cam, 30.0f, 20.0f);
            pitch = cam.pitch;
            distance = cam.distance;
            sClose = true;
            VoxelCamera_Snap(&cam, 30.0f, 20.0f);
            Expect("close view: pitch", cam.pitch, CTR_CLOSE_VIEW_PITCH, 0.001f);
            Expect("close view: distance", cam.distance, CTR_CLOSE_VIEW_DISTANCE, 0.001f);
            sClose = false;
            VoxelCamera_Snap(&cam, 30.0f, 20.0f);
            Expect("out of the close view: pitch", cam.pitch, pitch, 0.001f);
            Expect("out of the close view: distance", cam.distance, distance, 0.001f);
        }
    /* A camera nearer than that stays where it is. */
    {
        VoxelCamera cam;

        sPitch = 50;
        sZoom = 300;
        sClose = true;
        VoxelCamera_Init(&cam);
        VoxelCamera_Snap(&cam, 30.0f, 20.0f);
        Expect("already close: pitch", cam.pitch, 50.0f, 0.001f);
        Expect("already close: distance", cam.distance, 13.0f / 3.0f, 0.001f);
        sClose = false;
    }

    if (sFailures)
    {
        printf("voxel camera pan: %d failures\n", sFailures);
        return 1;
    }
    printf("voxel camera pan: ok\n");
    return 0;
}

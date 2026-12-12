/* Vectors from losehu doppler tests/test_sgp4.c (CelesTrak 22312 and 06251). */
#include "../App/apps/olafi_sat/solver.h"
#include "../App/apps/olafi_sat/orbit_math.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint8_t program[ORB_BYTES];
static bool read_ops(uint16_t offset,uint8_t *data,uint8_t length)
{
    if (offset+length>sizeof(program)) return false;
    memcpy(data,program+offset,length); return true;
}
static void check(const float elements[8], const float position[3], float tolerance)
{
    float v[ORB_SLOTS]={0};
    memcpy(v,elements,8*sizeof(float));
    assert(orbit_solve(v,read_ops,orbit_operation));
    for (unsigned i=0;i<3;++i) {
        printf("%.5f ",v[ORB_X+i]);
        assert(fabsf(v[ORB_X+i]-position[i])<tolerance);
    }
    float rx=v[ORB_X]-6378.137f, ry=v[ORB_Y], rz=v[ORB_Z];
    float range=sqrtf(rx*rx+ry*ry+rz*rz);
    /* Account for the Earth rotation since epoch for this observer. */
    float t=v[ORB_MINUTES_SINCE_EPOCH]*0.004375269513f;
    float x=6378.137f*cosf(t), y=6378.137f*sinf(t);
    rx=v[ORB_X]-x; ry=v[ORB_Y]-y;
    range=sqrtf(rx*rx+ry*ry+rz*rz);
    assert(fabsf(range-v[ORB_RANGE])<0.02f);
    float rate=(rx*(v[ORB_DX]+0.00007292115f*y)+ry*(v[ORB_DY]-0.00007292115f*x)+rz*v[ORB_DZ])/range;
    assert(fabsf(rate-v[ORB_RATE])<0.001f);
    assert(fabsf(asinf((cosf(t)*rx+sinf(t)*ry)/range)-v[ORB_ELEVATION])<0.0001f);
    puts("km");
}
int main(int argc,char **argv)
{
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb");
    assert(f && fread(program,1,sizeof(program),f)==sizeof(program));
    fclose(f);
    check((float[]){.00049949f,62.1486f,77.4698f,.0308723f,267.9229f,88.7392f,15.95744531f,1},
          (float[]){1230.54616f,6553.77075f,417.85553f},0.1f);
    check((float[]){.00012808f,58.0579f,54.0425f,.0030035f,139.1568f,221.1854f,15.56387291f,2880},
          (float[]){1159.45733f,5056.67074f,4353.36664f},0.5f);
}

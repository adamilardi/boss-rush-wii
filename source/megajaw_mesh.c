#include <math.h>
#include <stdlib.h>
#include "megajaw_mesh.h"

typedef guVector Vec;
typedef struct { Vec p[3]; u32 color; float depth; } Face;
/* Sixteen hull panels per station, plus the jaw, fins, teeth and markings. */
static Face faces[384];
static int count;

static Vec camera(const SharkPose *p, Vec v) {
    if (v.x < -30) {
        float flex = (-30 - v.x) / 145;
        v.z += p->tail_amp * flex * flex * sinf(p->beat + v.x * .018f);
    }
    float x = v.x * p->yaw_c - v.z * p->yaw_s;
    return (Vec){p->dir * (x * p->roll_c - v.y * p->roll_s),
                 x * p->roll_s + v.y * p->roll_c,
                 v.x * p->yaw_s + v.z * p->yaw_c};
}

static float project(const SharkPose *p, Vec v, Vec *out) {
    float scale = 520 / (p->distance - v.z);
    *out = (Vec){p->x + v.x * scale, p->y + v.y * scale, 10 + 16*scale};
    return scale;
}

static Vec lower(const SharkPose *p, Vec v) {
    float x = v.x - 28, y = v.y - 9;
    float c = cosf(p->gape), s = sinf(p->gape);
    return (Vec){28 + c*x - s*y, 9 + s*x + c*y, v.z};
}

float shark_target(const SharkPose *p, int target, float *x, float *y) {
    Vec v = {64,-10,25};
    if (target == SHARK_GILLS) v = (Vec){16,0,35};
    if (target == SHARK_MOUTH) {
        Vec chin = lower(p, (Vec){86,9,0});
        v = (Vec){(86+chin.x)*.5f,(9+chin.y)*.5f,0};
    }
    Vec pos;
    float sc = project(p, camera(p,v), &pos);
    *x = pos.x; *y = pos.y;
    return sc;
}

static int left_to_right(const void *a, const void *b) {
    const Vec *u = a, *v = b;
    if (u->x != v->x) return u->x < v->x ? -1 : 1;
    return (u->y > v->y) - (u->y < v->y);
}

static float turn(Vec a, Vec b, Vec c) {
    return (b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x);
}

void shark_shadow(const SharkPose *p, float ground) {
    /* Cast the extremities along the light onto the fountain surface.
     * Fill the outline once so overlapping fins cast a single shadow. */
    static const Vec tips[] = {{-176,-52,0},{-165,46,0},{-48,-83,0},
        {-58,48,79},{-58,48,-79},{28,9,36},{28,9,-36},{108,9,0},{90,9,0}};
    enum { N = sizeof tips / sizeof *tips };
    Vec points[N], hull[2*N];
    u32 colors[2*N];
    float altitude = fmaxf(0,ground-p->y);
    float scale = 520 / p->distance;
    for (int i=0;i<N;i++) {
        Vec v = camera(p,i==N-1 ? lower(p,tips[i]) : tips[i]);
        points[i] = (Vec){p->x + .18f*altitude + scale*(v.x-.26f*v.y),
                          ground + scale*(.16f*v.z+.06f*v.y),0};
    }
    qsort(points,N,sizeof *points,left_to_right);
    int n=0;
    for (int i=0;i<N;i++) {
        while (n>=2 && turn(hull[n-2],hull[n-1],points[i])<=0) --n;
        hull[n++]=points[i];
    }
    int lower_count=n;
    for (int i=N-2;i>=0;i--) {
        while (n>lower_count && turn(hull[n-2],hull[n-1],points[i])<=0) --n;
        hull[n++]=points[i];
    }
    --n; /* final vertex repeats the start */
    u32 tint=col_alpha(0x102D4AFF,.4f-fminf(.22f,altitude*.0008f));
    for (int i=0;i<n;i++) colors[i]=tint;
    if (n>=3) GRRLIB_NGoneFilled(hull,colors,n);
}

static void triangle(const SharkPose *p, Vec a, Vec b, Vec c, u32 color) {
    a = camera(p,a); b = camera(p,b); c = camera(p,c);
    Face *f = &faces[count++];
    f->depth = a.z+b.z+c.z;
    Vec ab = {b.x-a.x,b.y-a.y,b.z-a.z}, ac = {c.x-a.x,c.y-a.y,c.z-a.z};
    Vec normal = {ab.y*ac.z-ab.z*ac.y, ab.z*ac.x-ab.x*ac.z, ab.x*ac.y-ab.y*ac.x};
    float length = sqrtf(normal.x*normal.x+normal.y*normal.y+normal.z*normal.z);
    float light = (-.35f*normal.x-.80f*normal.y+.48f*normal.z)/(length+.0001f);
    if (normal.z < 0) light = -light;
    f->color = col_lerp(color,0x192B43FF,.25f*(1-light));
    project(p,a,&f->p[0]); project(p,b,&f->p[1]); project(p,c,&f->p[2]);
}

static void quad(const SharkPose *p, Vec a, Vec b, Vec c, Vec d, u32 color) {
    triangle(p,a,b,c,color);
    triangle(p,a,c,d,color);
}

/* Cross sections split along the lip. The forward lower half rotates around
 * the hinge. Both exposed palates have geometry when the mouth opens. */
typedef struct { float x, width, crown, belly; } Section;
static const Section hull[] = {
    {-140,3,4,4}, {-111,10,10,9}, {-72,22,22,19}, {-28,32,36,25},
    {  5,36,42,28}, {28,36,41,27}, {58,31,33,22}, {82,23,22,14},
    {100,10,12,6}, {108,1,2,1}
};
static Vec hull_point(const SharkPose *p, Section h, int j, int jaw) {
    float a = j * (float)M_PI / 4;
    Vec v = {h.x,9 + sinf(a)*(jaw ? h.belly : h.crown), h.width*cosf(a)};
    return jaw && h.x > 28 ? lower(p,v) : v;
}

static void fin(const SharkPose *p, Vec a, Vec b, Vec tip, Vec crest) {
    triangle(p,a,crest,tip,0x315775FF);
    triangle(p,crest,b,tip,0x547F95FF);
    triangle(p,b,a,tip,0x253F57FF);
}

#ifndef GEKKO
static int depth_order(const void *a, const void *b) {
    float d = ((const Face*)a)->depth - ((const Face*)b)->depth;
    return (d > 0) - (d < 0);
}

#endif

void shark_mesh_draw(const SharkPose *p, int flash) {
    static const u32 skin[8] = {0xD6E7E8FF,0xC4D8DDFF,0xAEC8D1FF,0xE1EEEEFF,
                                0x45728CFF,0x7196ABFF,0x628CA6FF,0x3C6886FF};
    count = 0;
    for (unsigned i = 1; i < sizeof hull / sizeof *hull; ++i) {
        Section a = hull[i-1], b = hull[i];
        for (int j = 0; j < 8; ++j) {
            int jaw = j < 4;
            quad(p,hull_point(p,a,j,jaw),hull_point(p,b,j,jaw),
                   hull_point(p,b,j+1,jaw),hull_point(p,a,j+1,jaw),skin[j]);
        }
        if (a.x >= 28) {
            Vec l = {a.x,9,a.width}, r = {a.x,9,-a.width};
            Vec s = {b.x,9,-b.width}, t = {b.x,9,b.width};
            quad(p,l,r,s,t,0x712A40FF);
            quad(p,lower(p,l),lower(p,r),lower(p,s),lower(p,t),0xAE4E60FF);
            for (int side = -1; side <= 1; side += 2) {
                for (int k = 0; k < 3; ++k) {
                    float u = k/3.f, dx = (b.x-a.x)/3;
                    Vec root = {a.x+u*(b.x-a.x),9,side*(a.width+u*(b.width-a.width))};
                    Vec end = {root.x+dx,9,root.z+side*(b.width-a.width)/3};
                    Vec point = {root.x+.44f*dx,15,root.z*.97f};
                    triangle(p,root,end,point,0xFFFFEAFF);
                    point.y = 4;
                    triangle(p,lower(p,root),lower(p,end),lower(p,point),0xFFF5DAFF);
                }
            }
        }
    }
    /* Dark throat and a raised tongue keep the front-facing bite readable. */
    Vec left = {58,9,29}, right = {58,9,-29};
    quad(p,left,right,lower(p,right),lower(p,left),0x4F1930FF);
    Vec tongue = lower(p,(Vec){75,6,0});
    for (int side=-1; side<=1; side+=2) {
        triangle(p,lower(p,(Vec){57,8,side*18}),lower(p,(Vec){90,8,side*9}),tongue,0xC86475FF);
        triangle(p,(Vec){28,9,side*36},(Vec){64,9,side*29},
                 lower(p,(Vec){55,9,side*30}),0x9E3C51FF);
    }
    fin(p,(Vec){-55,-12,0},(Vec){12,-28,0},(Vec){-48,-83,0},(Vec){-21,-31,8});
    fin(p,(Vec){-112,6,0},(Vec){-138,13,0},(Vec){-176,-52,0},(Vec){-143,-8,5});
    fin(p,(Vec){-137,5,0},(Vec){-113,13,0},(Vec){-165,46,0},(Vec){-142,23,4});
    for (int s = -1; s <= 1; s += 2) {
        fin(p,(Vec){-37,15,25*s},(Vec){9,13,34*s},(Vec){-58,48,79*s},(Vec){-20,20,45*s});
        for (int k = 0; k < 4; ++k) {
            float x = 6 + 5*k;
            triangle(p,(Vec){x,-8,33*s},(Vec){x+2,10,37*s},(Vec){x+4,-5,34*s},0x294859FF);
        }
        Vec eye = {64,-10,25*s};
        for (int k = 0; k < 8; ++k) {
            float a = k*(float)M_PI/4, b = (k+1)*(float)M_PI/4;
            triangle(p,(Vec){eye.x,eye.y,27*s},
                (Vec){64+5*cosf(a),-10+4*sinf(a),25*s},
                (Vec){64+5*cosf(b),-10+4*sinf(b),25*s},k==5 ? 0xFFF7CDFF : 0x102333FF);
        }
    }
#ifndef GEKKO
    qsort(faces,count,sizeof *faces,depth_order);
#else
    GX_SetZMode(GX_TRUE,GX_LEQUAL,GX_TRUE);
    GX_Begin(GX_TRIANGLES,GX_VTXFMT0,3*count);
#endif
    for (int i = 0; i < count; ++i) {
        u32 c = flash ? col_lerp(faces[i].color,WHITE,.65f) : faces[i].color;
#ifdef GEKKO
        for (int j = 0; j < 3; ++j) {
            GX_Position3f32(faces[i].p[j].x,faces[i].p[j].y,faces[i].p[j].z);
            GX_Color1u32(c);
        }
#else
        u32 colors[3] = {c,c,c};
        GRRLIB_NGoneFilled(faces[i].p,colors,3);
#endif
    }
#ifdef GEKKO
    GX_End();
    GX_SetZMode(GX_FALSE,GX_LEQUAL,GX_FALSE);
#endif
}

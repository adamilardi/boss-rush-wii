/* First-person models. Local +Z points down the barrel. Geometry shares
 * a short depth range in front of the arena, with the HUD drawn last. */
#include <math.h>
#include "weapons.h"

static float weapon_origin(const Game *g,int i) {
    int slot=0;
    for (int j=0;j<i;j++) if (g->pl[j].joined) slot++;
    if (g->num_players<=1) return 320;
    return 30+(slot+.5f)*580/g->num_players;
}

typedef guVector V;
#define P(x,y,z) ((V){x,y,z})
typedef struct { float x,y,s,cy,sy,cp,sp,cr,sr; } Pose;

static V project(const Pose *p,V v) {
    float x=p->cr*v.x-p->sr*v.y, y=p->sr*v.x+p->cr*v.y;
    float z=p->sp*y+p->cp*v.z;
    float d=p->cy*z-p->sy*x;
    float k=190/(190+d);
    return P(p->x+1.22f*p->s*k*(p->cy*x+p->sy*z),
             p->y+p->s*k*(p->cp*y-p->sp*v.z),48+24*k);
}

static void quad(const Pose *p,V a,V b,V c,V d,u32 ink) {
    V q[]={project(p,a),project(p,b),project(p,c),project(p,d)};
#ifdef GEKKO
    GX_Begin(GX_QUADS,GX_VTXFMT0,4);
    for (int i=0;i<4;i++) {
        GX_Position3f32(q[i].x,q[i].y,q[i].z);
        GX_Color1u32(ink);
    }
    GX_End();
#else
    u32 colors[]={ink,ink,ink,ink};
    GRRLIB_NGoneFilled(q,colors,4);
#endif
}

static void block(const Pose *p,float x,float y,float z,float width,float height,float length,u32 c) {
    float l=x-width/2,r=x+width/2,t=y-height/2,b=y+height/2,f=z+length;
    quad(p,P(l,t,z),P(l,t,f),P(r,t,f),P(r,t,z),col_lerp(c,WHITE,.25f));
    quad(p,P(l,t,z),P(r,t,z),P(r,b,z),P(l,b,z),c);
    for (int i=0;i<2;i++) {
        float a=i?r:l;
        quad(p,P(a,t,z),P(a,b,z),P(a,b,f),P(a,t,f),col_lerp(c,0x071128FF,i?.42f:.24f));
    }
    quad(p,P(l,b,z),P(r,b,z),P(r,b,f),P(l,b,f),col_lerp(c,BLACK,.48f));
}

static void barrel(const Pose *p,float x,float y,float z,float radius,float length,u32 c) {
    static const float k[]={1,.7071f,0,-.7071f,-1,-.7071f,0,.7071f};
    float f=z+length;
    for (int i=0;i<8;i++) {
        float l=x+radius*k[i],t=y+radius*k[(i+6)%8];
        float r=x+radius*k[(i+1)%8],b=y+radius*k[(i+7)%8];
        u32 shade=col_lerp(c,0x101933FF,.34f+.32f*k[(i+6)%8]);
        quad(p,P(l,t,z),P(r,b,z),P(r,b,f),P(l,t,f),shade);
        quad(p,P(l,t,z),P(r,b,z),P(x,y,z),P(x,y,z),c);
    }
}

static V model(const Pose *p,Weapon w,u32 stripe,float reload,float recoil,float spin,int drum_step) {
    const u32 dark=0x182339FF, steel=0x526783FF, silver=0xB7CAD7FF;
    u32 ink=arsenal[w].accent;
    float width=w==W_DUAL?16:26;
    float tip=80;
    /* Grip, glove, wrist band and removable magazine. */
    /* Keep the cuff joined to the grip even as the gun rolls to reload. */
    block(p,0,34,1,22,10,21,dark);
    block(p,0,39,0,23,4,23,stripe);
    block(p,0,94,0,21,108,22,0x253550FF);
    block(p,0,21,5,13,32,13,dark);
    block(p,0,29,0,20,19,24,0x302D39FF);
    block(p,0,23,-1,21,4,24,stripe);
    if (arsenal[w].capacity) {
        float slide=reload*32;
        block(p,slide,16+reload*8,26,13,26,15,steel);
        block(p,slide,29+reload*8,25,15,4,17,ink);
        for (int i=0;i<3;i++) block(p,slide,13+reload*8+i*4,25,10,1,2,dark);
    }
    block(p,0,1,0,width,19,49,dark);
    block(p,0,-3,-2-recoil*4,width-2,13,49,steel);
    block(p,0,-4,-3-recoil*4,width-5,5,2,stripe);
    block(p,0,2,-1,width-4,2,2,ink);
    for (int j=-1;j<=1;j+=2) {
        block(p,j*(width/2),0,5,2,5,25,stripe);
        block(p,j*5,-12,2,3,5,6,dark);
        block(p,j*5,-13,1,2,2,2,ink);
    }
    switch (w) {
    case W_DUAL:
        block(p,0,-6,14,12,9,39,silver);
        block(p,0,-13,47,2,6,3,ink);
        barrel(p,0,-3,48,6,12,dark);
        tip=60;
        break;
    case W_RIFLE:
        barrel(p,0,-1,40,6,73,steel);
        for (int j=0;j<6;j++) block(p,0,0,46+6*j,20,17,4,dark);
        barrel(p,0,-1,103,8,12,dark);
        block(p,0,-12,14,12,8,18,dark);
        barrel(p,0,-18,9,8,27,dark);
        barrel(p,0,-18,8,5,2,0x36959EFF);
        block(p,0,-18,6,2,3,3,ink);
        tip=115;
        break;
    case W_SHOTGUN:
        for (int j=-1;j<=1;j+=2) {
            barrel(p,8*j,-5,30,8,65,silver);
            barrel(p,8*j,-5,87,8.6f,9,dark);
        }
        for (int j=0;j<5;j++) block(p,0,6,42+6*j-14*recoil,34,12,5,j%2?ink:0xB9572AFF);
        tip=96;
        break;
    case W_GRENADE:
        barrel(p,0,0,25,21,36,steel);
        for (int j=0;j<6;j++) {
            float a=(j+drum_step)*1.0472f+reload*2;
            barrel(p,15*cosf(a),15*sinf(a),23,5,33,dark);
        }
        barrel(p,0,0,57,16,29,dark);
        barrel(p,0,0,78,17,5,ink);
        tip=87;
        break;
    case W_PLASMA: case W_MEGA:
        barrel(p,0,0,11,13,79,ink);
        for (int j=0;j<5;j++) barrel(p,0,0,13+j*14,16,7,j%2?steel:dark);
        for (int j=-1;j<=1;j+=2) {
            float x=j*(w==W_MEGA?20:15);
            block(p,x,-5,30,7,16,68,silver);
            block(p,x,-14,38,4,3,54,ink);
        }
        if (w==W_MEGA) block(p,0,-21,26,8,9,76,dark);
        tip=98;
        break;
    case W_MINIGUN:
        barrel(p,0,0,20,20,26,dark);
        for (int j=0;j<4;j++) block(p,0,-19,21+j*5,19,3,2,ink);
        for (int j=0;j<6;j++) {
            float a=j*1.0472f+spin;
            barrel(p,12*cosf(a),12*sinf(a),41,5,67,silver);
        }
        barrel(p,0,0,61,18,8,steel);
        barrel(p,0,0,92,18,8,dark);
        barrel(p,0,0,96,18.5f,3,ink);
        tip=108;
        break;
    default: break;
    }
    return project(p,P(0,-3,tip));
}

static void effects(const Game *g,const Player *p,V muzzle,float x) {
    const Arsenal *a=&p->guns;
    u32 ink=a->fired_gold ? 0xFFE850FF : arsenal[a->fired].accent;
    if (p->mega_beam_t > 0) { /* mega laser beam, locked to the impact point */
        float u = clampf(p->mega_beam_t / 0.4f, 0, 1);
        float mx=muzzle.x, my=muzzle.y;
        thick_line(mx, my, p->beam_x, p->beam_y, 26 * u + 6, col_alpha(p->color, 0.35f * u));
        thick_line(mx, my, p->beam_x, p->beam_y, 13 * u + 3, col_alpha(0x7FE8FFFF, 0.8f * u));
        thick_line(mx, my, p->beam_x, p->beam_y, 4, col_alpha(WHITE, u));
        glow(p->beam_x, p->beam_y, 44 * u + 12, col_alpha(0x7FE8FFFF, 0.7f * u));
        disc(p->beam_x, p->beam_y, 20 * u + 5, col_alpha(WHITE, u));
        ring(p->beam_x, p->beam_y, MEGA_RADIUS * (1.2f - 0.2f * u), col_alpha(0x7FE8FFFF, 0.5f * u), 3);
    }
    if (p->flash>0 && a->fired!=W_GRENADE && a->fired!=W_MEGA) {
        int width=a->fired==W_PLASMA ? 9 : 3;
        int rays=a->fired==W_SHOTGUN ? 2 : 0;
        for (int j=-rays;j<=rays;j++)
            thick_line(muzzle.x,muzzle.y,a->aim_x+j*17,a->aim_y+(j==0?0:j*j>1?7:-9),
                       width,col_alpha(ink,g->calm_mode?.24f:.62f));
        if (a->fired==W_PLASMA)
            thick_line(muzzle.x,muzzle.y,a->aim_x,a->aim_y,2,WHITE);
    }
    if (p->flash>0) {
        float r=(g->calm_mode?10:24)*a->recoil;
        glow(muzzle.x,muzzle.y,r*1.7f,ink);
        disc(muzzle.x,muzzle.y,r*.35f,WHITE);
        for (int j=0;j<5;j++) {
            float t=j*1.257f+a->recoil;
            thick_line(muzzle.x,muzzle.y,muzzle.x+r*cosf(t),muzzle.y+r*sinf(t),3,ink);
        }
    }
    if (a->plasma>0 || p->charge>0)
        glow(muzzle.x,muzzle.y,32*fmaxf(a->plasma,p->charge),0xBA88FFFF);
    for (int j=0;j<5;j++) {
        float t=a->shells[j].age;
        if (t<=0) continue;
        float sx=x+a->shells[j].side*(a->shells[j].offset+15+190*t),sy=408-340*t+1020*t*t;
        float dx=7*cosf(t*24),dy=7*sinf(t*24);
        thick_line(sx,sy,sx+dx,sy+dy,4,0xAE602AFF);
        thick_line(sx-1,sy-1,sx+dx-1,sy+dy-1,2,0xFFDC72FF);
    }
    if (a->grenade_t>0) {
        float t=1-a->grenade_t/.18f;
        float gx=lerpf(x,a->grenade_x,t),gy=lerpf(400,a->grenade_y,t)-260*t*(1-t);
        ring(a->grenade_x,a->grenade_y,88*(1.0f-0.35f*t),0xFFCC44CC,3);
        disc(gx,gy,10-4*t,0x27353AFF);
        disc(gx-2,gy-2,5-2*t,0xC2FF50FF);
    }
    if (a->blast>0) {
        float u=a->blast/.32f;
        ring(a->grenade_x,a->grenade_y,88*(1-u*u),col_alpha(0xFFC444FF,u),5);
        glow(a->grenade_x,a->grenade_y,112,col_alpha(0xFF7131FF,u*(g->calm_mode?.3f:.8f)));
    }
}

void weapons_draw(Game *g) {
    for (int i=0;i<MAX_PLAYERS;i++) {
        Player *p=&g->pl[i];
        if (!p->joined) continue;
        Arsenal *a=&p->guns;
        Weapon w=p->mega_beam_t>0 ? W_MEGA : a->selected;
        float origin=weapon_origin(g,i);
        float bob=g->calm_mode ? 0 : sinf(g->fight_time*5+i)*1.6f;
        float reload=a->reload[w]>0 ? sinf(3.14159f*a->reload[w]/arsenal[w].reload) : 0;
        float scale=g->num_players<=1?1.46f:g->num_players==2?1.23f:1.03f;
        V muzzle={0};
        int supercharged = a->gold_mag[w] > 0 || g->overdrive_t > 0;
        u32 stripe = supercharged ? col_lerp(p->color, 0xFFE848FF, 0.72f) : p->color;
#ifdef GEKKO
        GX_SetZMode(GX_TRUE,GX_LEQUAL,GX_TRUE);
#endif
        for (int j=0;j<(w==W_DUAL?2:1);j++) {
            int side=j?1:-1;
            float x=origin+(w==W_DUAL?side:1)*weapon_grip_offset(g,w);
            float kick=(w!=W_DUAL || j==a->hand) ? a->recoil : 0;
            float yaw=clampf((p->x-x)*.00155f,-.63f,.63f);
            float pitch=.56f+clampf((280-p->y)*.00075f,-.13f,.19f)+kick*.16f;
            float roll=reload*.85f+(w==W_DUAL?side*.10f:0);
            float duck_y=p->duck_anim * 85.0f;
            Pose pose={x,409+bob+duck_y+reload*6+110*a->switch_t-kick*5,scale,
                       cosf(yaw),sinf(yaw),cosf(pitch),sinf(pitch),cosf(roll),sinf(roll)};
            V tip=model(&pose,w,stripe,reload,kick,a->spin,a->drum_step);
            if (w!=W_DUAL || j==a->hand) muzzle=tip;
        }
#ifdef GEKKO
        GX_SetZMode(GX_FALSE,GX_LEQUAL,GX_FALSE);
#endif
        if (supercharged && !p->ducking)
            glow(muzzle.x,muzzle.y,18,col_alpha(0xFFE848FF,0.34f+0.12f*sinf(g->time*12)));
        if (w==W_MINIGUN && a->heat>.35f)
            glow(muzzle.x,muzzle.y,26,col_alpha(0xFF4A18FF,a->heat*.8f));
        effects(g,p,muzzle,origin);
    }
}

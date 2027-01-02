#pragma once
// The shaders. One text for all: shader_text() puts in front what this card speaks (ATTR, OUT, IN, FRAG, HP, ES2), and
//   GROUND  the terrain: its picture repeats, and a mask says where it is       LAMPS n  the n nearest lamps
//   SHADOW  the sun's shadows, in cascades                                      RICH     light as it is: PBR, reflections
//   RELIEF  (RICH) the depth of cobbles, joints and bark, from their picture    MIRROR   (RICH) what is round one, not only the sky
namespace feditor {
#define LAMPS_GLSL R"(#ifdef LAMPS
uniform vec4 u_at[LAMPS]; uniform vec4 u_to[LAMPS]; uniform vec3 u_rgb[LAMPS];
vec3 lamps(vec3 rel,vec3 m){
  vec3 s=vec3(0.0);
  for(int i=0;i<LAMPS;++i){ // (the ones left over have no colour)
    vec3 d=u_at[i].xyz-rel; float r=length(d); float q=clamp(1.0-r/u_at[i].w,0.0,1.0);
    vec3 e=d/max(r,0.01);
    float k=q*(0.45+0.55*max(dot(m,e),0.0)); if(u_to[i].w<=-1.5) k*=q;
    if(u_to[i].w>-1.5) k*=smoothstep(u_to[i].w,mix(u_to[i].w,1.0,0.75),-dot(e,u_to[i].xyz));
    s+=u_rgb[i]*k;
  }
  return s;
}
#endif
)"
constexpr const char* k_vs = R"(
ATTR(0) vec3 p; ATTR(1) vec2 uv; ATTR(2) vec4 n; ATTR(3) vec4 r0; ATTR(4) vec4 r1; ATTR(5) vec4 r2;
uniform mat4 u_vp; uniform vec3 u_off; uniform vec4 u_sun; uniform vec4 u_fog; uniform vec2 u_slide;
OUT vec2 v_uv; OUT mediump vec3 v_light; OUT mediump float v_fog; OUT vec3 v_rel; OUT mediump vec3 v_n;
#ifdef SHADOW
OUT mediump vec3 v_sun;
#endif
#ifdef GROUND
uniform float u_repeat; uniform float u_size; OUT vec2 v_mask;
#endif
#ifdef PICK
ATTR(6) ivec2 who; flat OUT highp ivec2 v_who;
#endif
#ifdef ES2
)" LAMPS_GLSL R"(
#endif
void main(){
  vec4 q=vec4(p,1.0);
  vec3 w=vec3(dot(r0,q),dot(r1,q),dot(r2,q))+u_off;
  vec3 m=normalize(vec3(dot(r0.xyz,n.xyz),dot(r1.xyz,n.xyz),dot(r2.xyz,n.xyz))+vec3(0.0,0.0,1e-4));
  float d=max(dot(m,u_sun.xyz),0.0);
  float k=u_fog.w+0.10*m.z;
  vec3 sun=vec3(1.02,1.0,0.97)*(u_sun.w*d);
  v_light=vec3(1.02,1.0,0.97)*k+vec3(0.0,0.01,0.03)*(1.0-d);
#ifdef SHADOW
  v_sun=sun;
#else
  v_light+=sun;
#endif
#if defined(ES2) && defined(LAMPS)
  v_light+=lamps(w,m);
#endif
  float f=clamp((length(w)-u_fog.x)*u_fog.y,0.0,1.0);
  v_n=m; v_fog=f*f; v_rel=w;
#ifdef GROUND
  v_uv=uv*u_repeat; v_mask=vec2(uv.x,u_size-uv.y)/u_size;
#else
  v_uv=uv+u_slide;
#endif
#ifdef PICK
  v_who=who;
#endif
  gl_Position=u_vp*vec4(w,1.0);
})";
constexpr const char* k_fs = R"(
IN HP vec2 v_uv; IN vec3 v_light; IN float v_fog; IN HP vec3 v_rel; IN vec3 v_n;
uniform sampler2D u_tex; uniform sampler2D u_mask; uniform vec4 u_color; uniform vec3 u_horizon; uniform vec2 u_cut; uniform float u_map;
#ifdef GROUND
IN HP vec2 v_mask; uniform float u_use_mask;
#endif
#ifndef ES2
out vec4 frag;
)" LAMPS_GLSL R"(
#endif
#ifdef SHADOW
IN vec3 v_sun;
uniform highp sampler2DArrayShadow u_shadow; uniform highp mat4 u_sm[4]; uniform highp vec4 u_sk; // how many, size of a dot, how far
float shade(vec3 m){
  int n=int(u_sk.x);
  for(int i=0;i<n;++i){
    highp vec3 q=(u_sm[i]*vec4(v_rel+m*(0.03+0.05*float(i)),1.0)).xyz*0.5+0.5;
    if(any(lessThan(q,vec3(0.01)))||any(greaterThan(q,vec3(0.99)))) continue;
    highp float l=float(i),e=u_sk.y; float s=0.0;
    s+=texture(u_shadow,vec4(q.xy+vec2(-0.7,-0.3)*e,l,q.z))+texture(u_shadow,vec4(q.xy+vec2(0.3,-0.7)*e,l,q.z));
    s+=texture(u_shadow,vec4(q.xy+vec2(0.7,0.3)*e,l,q.z))+texture(u_shadow,vec4(q.xy+vec2(-0.3,0.7)*e,l,q.z));
    return mix(s*0.25,1.0,smoothstep(0.8,1.0,length(v_rel)/u_sk.z));
  }
  return 1.0;
}
#endif
#ifdef RICH
uniform highp vec4 u_mat;  // roughness, what it mirrors seen straight on, how strong, metres of relief (< 0: only its bumps)
uniform vec4 u_sunl; uniform vec3 u_zenith; uniform vec4 u_gain; // the sun (direction, power), ambient, mirrored, exposure
uniform samplerCube u_env;
vec3 lin(vec3 c){ return c*c; }
vec3 round_one(vec3 d,float rough){
  vec3 sky=mix(u_horizon,u_zenith,smoothstep(0.0,0.55,d.z));
#ifdef MIRROR
  return lin(textureLod(u_env,d,rough*5.0).rgb);
#else
  return lin(mix(vec3(0.30,0.31,0.29)*(u_horizon.g+0.1),sky,smoothstep(-0.15,0.05,d.z)));
#endif
}
float tall(highp vec2 q,float l){ return dot(textureLod(u_tex,q,l).rgb,vec3(0.3,0.5,0.2)); }
#endif
void main(){
  HP vec2 uv=v_uv;
#ifdef RICH
  highp vec3 N=normalize(v_n); highp vec3 E=normalize(v_rel); highp float far=length(v_rel);
  float behind=0.0;
  if(dot(N,E)>0.15&&abs(N.z)<0.9) N=-N,behind=1.0; // (glass and boards from behind: a pane mirrors little of the street to who sits inside)
#ifdef RELIEF
  highp vec2 u1=dFdx(v_uv),u2=dFdy(v_uv);
  float near=1.0-smoothstep(14.0,34.0,far);
  if(u_mat.w!=0.0&&near>0.0){
    highp vec3 p1=dFdx(v_rel),p2=dFdy(v_rel);
    highp vec3 a=cross(p2,N),b=cross(N,p1); highp float det=dot(p1,a);
    if(abs(det)>1e-12){
      highp vec3 gu=(a*u1.x+b*u2.x)/det, gv=(a*u1.y+b*u2.y)/det; // how the picture runs, per metre
      highp vec2 dots=vec2(textureSize(u_tex,0));
      float l=max(0.0,0.5*log2(max(dot(u1*dots,u1*dots),dot(u2*dots,u2*dots))));
      float mid=tall(uv,l+4.0),depth=abs(u_mat.w);
      if(u_mat.w>0.0){
        highp vec2 run=vec2(dot(gu,E),dot(gv,E))*(depth*near/max(-dot(N,E),0.28));
        float at=0.0,was=0.0,low=0.0;
        for(int i=0;i<10;++i){
          low=clamp(0.45-(tall(uv+run*at,l)-mid)*1.6,0.0,1.0);
          if(at>=low) break;
          was=low-at; at+=0.1;
        }
        float over=at-low;
        at-=0.1*clamp(over/max(over+was,1e-3),0.0,1.0);
        uv+=run*(at-0.45);
      }
      highp vec2 e=exp2(l)/dots;
      float h=tall(uv,l),hx=tall(uv+vec2(e.x,0.0),l)-h,hy=tall(uv+vec2(0.0,e.y),l)-h;
      highp vec3 up=(hx/e.x)*gu+(hy/e.y)*gv;
      float most=length(up)*depth; // (a line painted white is no step)
      N=normalize(N-up*(depth*near*min(1.0,0.9/max(most,0.01))));
    }
  }
  vec4 c=textureGrad(u_tex,uv,u1,u2);
#else
  vec4 c=texture(u_tex,uv);
#endif
#else
  vec4 c=texture(u_tex,uv);
#endif
  c*=u_color;
#ifdef GROUND
  c.a=mix(1.0,texture(u_mask,v_mask).r,u_use_mask);
#endif
  vec3 s=vec3(0.0);
#if defined(LAMPS) && !defined(ES2)
#ifdef RICH
  s=lamps(v_rel,N);
#else
  s=lamps(v_rel,v_n);
#endif
#endif
#ifndef GROUND
  if(c.a<u_cut.x) discard;
#endif
#ifdef RICH
  float sun=1.0;
#ifdef SHADOW
  sun=shade(normalize(v_n));
#endif
  vec3 base=lin(c.rgb);
  float rough=u_mat.x,nv=clamp(-dot(N,E),0.02,1.0),nl=max(dot(N,u_sunl.xyz),0.0);
  highp vec3 H=normalize(u_sunl.xyz-E);
  highp float nh=max(dot(N,H),0.0),a2=rough*rough*rough*rough,t=nh*nh*(a2-1.0)+1.0; float lh=max(dot(u_sunl.xyz,H),0.0);
  float spec=min(a2/(3.14*t*t)/(max(0.1,lh*lh)*(rough*4.0+2.0)),24.0);
  vec2 k=vec2(1.0-rough,0.0); { vec4 r=rough*vec4(-1.0,-0.0275,-0.572,0.022)+vec4(1.0,0.0425,1.04,-0.04); float a=min(r.x*r.x,exp2(-9.28*nv))*r.x+r.y; k=vec2(-1.04,1.04)*a+r.zw; }
  float f0=u_mat.y;
  vec3 sunny=vec3(1.05,1.0,0.92)*(u_sunl.w*sun*nl);
  vec3 around=mix(vec3(0.42,0.40,0.36),lin(mix(u_horizon,u_zenith,0.45))*1.5+0.18,N.z*0.5+0.5)*u_gain.x;
  vec3 shine=(round_one(reflect(E,N),rough)*((f0*k.x+k.y)*u_gain.y)+sunny*spec*f0)*(u_mat.z*(1.0-0.72*behind));
  vec3 light=around+sunny+s*s*1.5;
#ifndef GROUND
  light=mix(light,vec3(0.72/u_gain.z),u_cut.y); shine*=1.0-u_cut.y;
  if(u_map>0.0) light+=lin(texture(u_mask,uv).rgb)*u_map*0.8;
#endif
  vec3 o=base*light*u_gain.z; shine*=u_gain.z;
  float sa=clamp(max(shine.r,max(shine.g,shine.b)),0.0,1.0)*(1.0-c.a),al=c.a+sa; // (what a pane mirrors is seen, however clear it is)
  o=al>0.001?(o*c.a+shine)/al:o;
  o=clamp(o*(2.51*o+0.03)/(o*(2.43*o+0.59)+0.14),0.0,1.0);
  FRAG=vec4(mix(sqrt(o),u_horizon,v_fog),al);
#else
  vec3 l=v_light+s;
#ifdef SHADOW
  l+=v_sun*shade(v_n);
#endif
#ifndef GROUND
  l=mix(l,vec3(1.0),u_cut.y);
  if(u_map>0.0) l=min(l+texture(u_mask,v_uv).rgb*u_map,vec3(1.35));
#endif
  FRAG=vec4(mix(c.rgb*l,u_horizon,v_fog),c.a);
#endif
})";
constexpr const char* k_shadow_fs = R"(
IN HP vec2 v_uv; uniform sampler2D u_tex; uniform vec2 u_cut;
void main(){ if(u_cut.x>0.0&&texture(u_tex,v_uv).a<u_cut.x) discard; }
)";
constexpr const char* k_pick_fs = R"(
precision highp float; precision highp int;
in highp vec2 v_uv; in highp vec3 v_rel; flat in highp ivec2 v_who;
uniform sampler2D u_tex; uniform vec2 u_cut; uniform highp ivec3 u_who;
layout(location=0) out highp uvec4 o;
void main(){
  if(u_cut.x>0.0&&texture(u_tex,v_uv).a<u_cut.x) discard;
  ivec2 w=u_who.z!=0?u_who.xy:v_who;
  o=uvec4(uint(w.x),uint(w.y),floatBitsToUint(length(v_rel)),1u);
})";
// without whole numbers: once to see which thing it is, once to see how far
constexpr const char* k_pick2_fs = R"(
IN HP vec2 v_uv; IN HP vec3 v_rel; uniform sampler2D u_tex; uniform vec2 u_cut; uniform vec4 u_color;
void main(){
  if(u_cut.x>0.0&&texture(u_tex,v_uv).a<u_cut.x) discard;
  HP float d=min(length(v_rel/256.0)*64.0,254.9);
  FRAG=u_color.a>0.0?u_color:vec4(floor(d)/255.0,fract(d),0.0,1.0);
})";
constexpr const char* k_sky_vs = R"(
ATTR(0) vec3 p; uniform mat4 u_vp; OUT vec3 v_dir;
void main(){ gl_Position=vec4(p.xy,0.99999,1.0); v_dir=(u_vp*vec4(p.xy,1.0,1.0)).xyz; })";
constexpr const char* k_sky_fs = R"(
IN HP vec3 v_dir; uniform vec3 u_horizon; uniform vec4 u_color; uniform vec4 u_sunl;
#ifndef ES2
out vec4 frag;
#endif
void main(){
  HP vec3 d=normalize(v_dir);
  vec3 c=mix(u_horizon,u_color.rgb,smoothstep(0.0,0.55,d.z));
  HP float s=max(dot(d,u_sunl.xyz),0.0);
  HP float t=s*s; t*=t; t*=t; t*=t; t*=t; // (the glow; its disc)
  c+=vec3(1.0,0.86,0.62)*(u_sunl.w*(t*0.22+smoothstep(0.99955,0.99985,s)));
  FRAG=vec4(min(c,vec3(1.0)),1.0);
})";
constexpr const char* k_copy_vs = R"(
ATTR(0) vec3 p; OUT vec2 v_uv; void main(){ gl_Position=vec4(p.xy,0.0,1.0); v_uv=p.xy*0.5+0.5; })";
constexpr const char* k_copy_fs = R"(
IN HP vec2 v_uv; uniform sampler2D u_tex; out vec4 frag; void main(){ FRAG=vec4(texture(u_tex,v_uv).rgb,1.0); })";
constexpr const char* k_line_vs = R"(
ATTR(0) vec3 p; ATTR(1) vec4 uv; uniform mat4 u_vp; OUT vec4 v_c;
void main(){ gl_Position=u_vp*vec4(p,1.0); v_c=uv; })";
constexpr const char* k_line_fs = R"(
IN vec4 v_c;
#ifndef ES2
out vec4 frag;
#endif
void main(){ FRAG=v_c; })";
// what is seen of a lamp: a round glow, brightest in its middle
constexpr const char* k_glow_vs = R"(
ATTR(0) vec3 p; ATTR(1) vec4 uv; ATTR(2) vec2 n; uniform mat4 u_vp; uniform vec2 u_cut; OUT mediump vec2 v_uv; OUT mediump vec3 v_c;
void main(){ gl_Position=u_vp*vec4(p,1.0); v_uv=n; v_c=uv.rgb*uv.a*u_cut.x; })";
constexpr const char* k_glow_fs = R"(
IN vec2 v_uv; IN vec3 v_c;
#ifndef ES2
out vec4 frag;
#endif
void main(){ float r=1.0-min(length(v_uv),1.0); FRAG=vec4(v_c*(r*r*r*0.8+smoothstep(0.72,0.95,r)),1.0); })";
} // namespace feditor

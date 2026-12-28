// Native table material and lighting programs, by djultra64.
#pragma once

namespace billiards::native::shaders {
inline constexpr char version[] = "#version 330 core\n";

inline constexpr char geometry[] = R"GLSL(#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in vec3 normal;
layout (location = 2) in vec2 uv;
layout (location = 3) in vec4 color;
layout (location = 4) in vec4 limits;
uniform mat4 uWorld;
uniform mat4 uView;
uniform vec4 uLens;  // horizontal and vertical focal lengths, off-axis centre
uniform mat3 uLight, uLightColour;
uniform vec3 uAmbient;
uniform int uLit;
uniform int uLayer;
out vec3 P;
out vec3 N;
out vec2 texel;
out vec3 shade;
flat out vec4 bounds;

void main() {
    P = (uWorld * vec4(position, 1.0)).xyz;
    N = mat3(uWorld) * normal;
    texel = uv;
    shade = color.rgb;
    bounds = limits;
    if (uLayer != 0) {
        gl_Position = vec4((position.xy - vec2(256, 120)) * uLens.xy, 0.0, 1.0);
    } else {
        if (uLit != 0) {
            vec3 diffuse = uLightColour * max(uLight * normal, vec3(0));
            shade *= clamp(uAmbient + diffuse, vec3(0), vec3(8));
        }
        vec3 eye = (uView * vec4(P, 1)).xyz;
        // Positive view Z. Near 5, far 50,000, unlike GTE's saturated division.
        gl_Position = vec4(eye.xy * uLens.xy + eye.z * uLens.zw,
                           1.00020002 * eye.z - 10.0010001, eye.z);
    }
}
)GLSL";

inline constexpr char material[] = R"GLSL(
in vec3 P;
in vec3 N;
in vec2 texel;
in vec3 shade;
flat in vec4 bounds;
out vec4 frag;

uniform vec3 uEye;
uniform vec4 uMaterial; // page, clut, texture (none/modulated/raw), blend (-1..3)
uniform uint uWindow;
uniform int uSurface, uStyle;
uniform vec3 uFabric;
uniform int uLayer;
uniform vec4 uTable; // half-length, half-width, bed height, radius
uniform int uBallCount;
uniform vec4 uBalls[16];

const int CLOTH=1, CUSHION=2, RAIL=3, TRIM=4, POCKET=5, RIM=6, CORNER=7,
          BODY=8, WALL=9, FLOOR=10, CUE=11, RACK=12, CUE_SHADOW=13, GUIDE=14, INLAY=15,
          BOTTLE=20, SHELF=21, LEATHER=22, METAL=23, LACQUER=24, SCREEN=25, WOOD=26, LAMP=27,
          TIP=28, FERRULE=29, JOINT=30, WRAP=31, BUMPER=32, PANEL=34, CARPET=35;

float sq(float x) { return x*x; }
float hash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.11369, 0.13787));
    p3 += dot(p3, p3.yzx + 19.19);
    return fract((p3.x+p3.y)*p3.z);
}

// All frequencies are locked to the material rather than the pixel grid.
// Smooth value noise avoids crawling as the shallow end of the bed recedes.
float fibre(vec2 p) {
    vec2 q = floor(p), a = fract(p);
    a = a*a*(3.0-2.0*a);
    return mix(mix(hash(q),hash(q+vec2(1,0)),a.x),
               mix(hash(q+vec2(0,1)),hash(q+vec2(1,1)),a.x),a.y)-0.5;
}

float nap(vec2 p) {
    vec2 d = fwidth(p);
    vec2 g = mat2(0.80,0.60,-0.60,0.80)*p;
    float footprint = max(d.x,d.y);
    float thread = cos(3.00*g.x)*cos(2.25*g.y);
    return 1.0 + 0.023*fibre(g*0.033)
               + 0.083*fibre(g*vec2(0.35,0.255))*(1.0-smoothstep(2.0,8.5,footprint))
               + (thread*0.035+0.13*(hash(floor(g))-0.5))*(1.0-smoothstep(0.82,2.7,footprint));
}

float luminance(vec3 p) { return dot(p,vec3(0.25,0.65,0.10)); }

// Three broad pools from the shades above the table. A soft overlap and
// cool indirect light along the cushions retain the colours of dark balls.
float tableLight(vec2 p) {
    vec2 q = p / max(uTable.xy,vec2(1));
    vec3 dx = q.x - vec3(-0.60,0.0,0.60);
    vec3 light = exp2(-3.55*dx*dx-0.87*q.y*q.y);
    return dot(light,vec3(0.43,0.365,0.43));
}

vec3 fabric(vec3 base,vec3 n,float facing,float ndl) {
    bool bed = uSurface==CLOTH;
    vec2 q = uTable.xy - abs(P.xz);
    float side = min(q.x,q.y);
    float light = tableLight(P.xz);
    float edge = exp2(-max(side,0.0)*0.046);
    float ao = bed ? 1.0-0.39*edge : (0.63+0.47*ndl);
    float shine = pow(1.0-facing,3.0);
    float dye = clamp(luminance(base)-luminance(uFabric),-0.12,0.12);
    vec3 ink = uFabric*(1.0+0.18*dye);
    vec3 color = ink * vec3(1.015,1.05,1.035) * (0.61 + light*0.98) * nap(P.xz+0.47*P.y);
    color += vec3(0.095,0.112,0.115) * shine * (0.36+light);
    // Recover the head, centre and foot spots in physical units. Do not
    // paint them across the carom tables' different registration marks.
    if (bed && uStyle!=6 && uStyle!=7) {
        float x = abs(P.x);
        float radius = length(vec2(min(x,abs(x-uTable.x*0.5)),P.z));
        float aa = clamp(fwidth(radius)*0.55,0.35,9.0);
        float ring = 1.0-smoothstep(16.5-aa,16.5+aa,radius);
        float core = 1.0-smoothstep(10.0-aa,10.0+aa,radius);
        color = mix(color,ink*0.38,ring*0.90);
        color = mix(color,vec3(0.93,0.86,0.69),core*0.90);
    } else if (bed) color = mix(color,base,0.22);
    return color*ao;
}

float shadows(vec3 p) {
    float occlusion = 1.0;
    for (int i=0; i<uBallCount; ++i) {
        vec4 b = uBalls[i];
        float r = b.w;
        vec2 delta = p.xz-b.xz;
        if (dot(delta, delta) > 14.0*r*r || b.y > uTable.z) continue;
        float height = max(uTable.z-b.y-r,0.0)/r;
        vec2 d = delta / r;
        float contact = exp2(-2.25*dot(d,d)) / (1.0 + 4.0*height);
        vec2 lamp = vec2(990.0*clamp(floor(b.x/990.0+0.5),-1.0,1.0),0.0);
        vec2 penumbra = d-(b.xz-lamp)*(1.0+height)/1500.0;
        float soft = exp2(-1.07*dot(penumbra,penumbra)/(1.0+height))/(1.0+height);
        occlusion *= (1.0 - 0.8 * contact) * (1.0 - 0.54 * soft);
    }
    return max(0.08, occlusion);
}

vec3 finishSurface(vec3 base) {
    vec3 v = normalize(uEye - P);
    vec3 n = normalize(N + vec3(0.0,-1e-7,0.0));
    if (dot(n, v) < 0.0) n = -n;
    vec3 light = normalize(vec3(clamp(P.x,-900.0,900.0)-P.x, -1600.0-P.y, -240.0-P.z));
    float ndl = max(dot(n,light),0.0);
    float facing = clamp(dot(n,v),0.0,1.0);
    vec3 h = normalize(light+v);
    float ndh = max(0.0,dot(n,h));
    if (uSurface == CLOTH || uSurface == CUSHION)
        return fabric(base,n,facing,ndl) * shadows(P);

    vec3 r = reflect(-v,n);
    float fresnel = pow(1.0-facing,4.0);
    vec3 amber = vec3(1.0,0.81,0.54);
    vec3 glow = vec3(1.0,0.965,0.835);
    // Approximate the light strip reflected in polished rails, glass and
    // chrome. Normals on the rounded edges give it a continuous falloff.
    float strip = exp2(-sq((r.y+0.56)*10.0));
    float skylight = smoothstep(0.42,0.82,-r.y);
    float band = exp2(-sq((r.y+0.07)*26.0));
    float grain = 0.0;
    if (uSurface==RAIL || uSurface==TRIM || uSurface==BODY || uSurface==WOOD) {
        vec2 axis = abs(P.z)>uTable.y-50.0 ? P.xz : P.zx;
        grain = fibre(vec2(axis.x*0.009,(axis.y+sin(axis.x*0.009)*2.8+P.y)*0.27));
    }
    if (uSurface==INLAY) return base*glow*(0.83+0.14*ndl)+0.05*glow;
    if (uSurface==RAIL || uSurface==TRIM) {
        // A restrained, warm walnut surround for the club table. The other
        // rooms keep their distinct timber or coloured finish.
        vec3 wood = uStyle==0 ? vec3(0.245,0.113,0.064)*(0.62+0.96*luminance(base)) : base;
        wood *= 0.78+0.26*ndl + 0.18*grain;
        vec3 spec = glow*(0.29*pow(ndh,74.0)+0.087*pow(ndh,9.0)+0.055*strip);
        return wood + spec + vec3(0.61,0.74,0.81)*(0.17*fresnel+0.044*band);
    }
    if (uSurface==METAL || uSurface==CORNER || uSurface==RIM) {
        vec3 metal = uSurface==METAL ? vec3(0.69,0.74,0.78) : vec3(0.90,0.72,0.435);
        float polished = 0.20+0.39*skylight+0.23*strip+0.25*band+0.15*fresnel+0.45*pow(ndh,28.0);
        return metal*polished + 0.22*base;
    }
    if (uSurface==POCKET) {
        float dim = smoothstep(-80.0,80.0,uTable.z-P.y);
        return base*(0.16+0.51*dim)+vec3(0.032,0.024,0.017)*(0.4+pow(ndh,5.0));
    }
    if (uSurface==TIP || uSurface==WRAP || uSurface==BUMPER) {
        float gloss = uSurface==BUMPER ? 0.08 : 0.026;
        return base*(0.69+0.33*ndl) + gloss*pow(ndh,14.0);
    }
    if (uSurface==FERRULE || uSurface==JOINT) {
        float polish = uSurface==JOINT ? 0.4 : 0.23;
        return base*(0.67+0.34*ndl) + polish*pow(ndh,70.0) + fresnel*0.08;
    }
    if (uSurface==CUE || uSurface==RACK) {
        float varnish = pow(ndh,52.0)*0.22+fresnel*0.11;
        return base*(0.59+0.45*ndl) + vec3(1.0,0.92,0.79)*varnish;
    }
    if (uSurface==LAMP) return base*glow;
    if (uSurface==BOTTLE) {
        float rim = smoothstep(0.75,0.97,facing);
        float flash = pow(max(0.0,dot(r,normalize(vec3(1,-0.22,-0.25)))),36.0);
        return base*vec3(1.02,0.87,0.66)*(0.48+0.44*rim+0.20*ndl) +
               vec3(0.42,0.57,0.58)*(0.105*strip+0.14*fresnel)+glow*(0.51*flash+0.25*band);
    }
    if (uSurface==SCREEN) {
        float bloom = exp2(-sq((r.y+0.18)*6.0));
        return base*0.33+vec3(0.021,0.058,0.069)+vec3(0.1,0.15,0.16)*bloom+
               vec3(0.36,0.45,0.58)*fresnel+vec3(0.18,0.185,0.17)*band;
    }
    if (uSurface==LEATHER || uSurface==LACQUER || uSurface==WOOD || uSurface==SHELF) {
        bool stool = uSurface==LEATHER;
        vec3 tint = uSurface==SHELF ? vec3(0.91,0.76,0.55) : vec3(1.03,0.91,0.78);
        vec3 rgb = base*tint*(0.69+0.31*ndl+grain*0.11);
        float gloss = pow(ndh,stool ? 10.0 : 44.0);
        return rgb + amber*(0.085*gloss+0.053*strip)+vec3(0.12)*fresnel+0.018*glow;
    }
    if (uSurface==PANEL) {
        float lateral = dot(P.xz,vec2(1.0,1.0));
        float vein = fibre(vec2(lateral*0.18+sin(P.y*0.007),P.y*0.006));
        return base*(0.92+0.16*vein)+amber*(0.035*strip+0.016*band)*ndl;
    }
    if (uSurface==CARPET) return base*(0.91+0.18*fibre(P.xz*0.36));
    if (uSurface==WALL || uSurface==FLOOR || uSurface==BODY) {
        if (uSurface==FLOOR) {
            vec2 dist = max(vec2(0),abs(P.xz)-uTable.xy);
            float shade = 1.0-0.62*exp2(-dot(dist,dist)/410000.0);
            return base * vec3(0.69,0.59,0.55)*shade + vec3(0.02,0.031,0.04);
        }
        // Warm practical lighting and cool shadows. The wall art and any
        // inscriptions on it still come directly from the correct room.
        float value = luminance(base);
        vec3 grade = mix(vec3(0.61,0.65,0.71),vec3(0.98,0.82,0.62),smoothstep(0.12,0.88,value));
        float pool = exp2(-sq((P.y+1000.0)*0.00065));
        vec3 bounce = vec3(0.015,0.028,0.043)+vec3(0.043,0.022,0.0)*pool;
        if (uSurface==BODY) return base*(0.63+0.20*ndl+0.076*grain)+bounce*0.4;
        return base*grade + bounce*(1.0-value);
    }
    return base;
}

void main() {
    float stp = 1.0;
    vec4 tex = vec4(1);
    if (uMaterial.z > 0.0)
        tex = sampleDisc(texel, uint(uMaterial.x), uint(uMaterial.y), uWindow, bounds, stp);
    if (tex.a < 0.006) discard;
    vec3 rgb = uMaterial.z > 1.5 ? tex.rgb : uMaterial.z > 0.5 ?
               tex.rgb * shade * (255.0/128.0) : shade;
    if (uLayer == 0) rgb = finishSurface(rgb);
    float alpha = tex.a;
    if (uMaterial.w == 0.0) alpha *= (1.0-0.5*stp);
    if (uMaterial.w == 3.0) alpha *= (1.0-0.75*stp);
    if (uSurface == CUE_SHADOW) {
        rgb = vec3(0.012,0.014,0.012);
        float feather = 1.0-smoothstep(0.02,1.0,abs(texel.x));
        float ends = smoothstep(0.0,0.007,min(texel.y,1.0-texel.y));
        alpha = (0.34-0.16*texel.y)*feather*ends;
    }
    frag = vec4(clamp(rgb, 0.0, 1.0), alpha);
}
)GLSL";

inline constexpr char sphere[] = R"GLSL(#version 330 core
layout (location = 0) in vec3 position;
uniform vec4 uSphere;
uniform mat4 uView;
uniform vec4 uLens;
out vec3 P;
out vec3 N;
void main() {
    N = position;
    P = uSphere.xyz + position * uSphere.w;
    vec3 eye = (uView * vec4(P,1)).xyz;
    gl_Position = vec4(eye.xy * uLens.xy + eye.z * uLens.zw,
                       1.00020002 * eye.z - 10.0010001, eye.z);
}
)GLSL";

inline constexpr char enamel[] = R"GLSL(
in vec3 P;
in vec3 N;
out vec4 frag;
uniform vec3 uEye;
uniform vec4 uSphere;
uniform mat3 uLocal;
uniform vec3 uFabric;
uniform vec4 uBody;     // diffuse albedo, 0 for a solid ball or ghost strength
uniform vec4 uMark;     // pattern, diameter cutoff, tpage, CLUT
uniform vec4 uDecal;    // centre and scale in atlas texels
uniform vec4 uLimits;
uniform vec4 uTable;
uniform int uBallCount;
uniform vec4 uBalls[16];

vec3 marking(vec3 n) {
    vec3 q = (uLocal*n)*uSphere.w;
    float edge = uMark.x < 1.5 ? length(q.xy) : abs(q.y);
    float width = max(0.08, fwidth(edge)*0.5);
    vec2 uv = uDecal.xy + vec2(q.z < 0.0 ? q.x : -q.x,q.y)*uDecal.zw;
    float stp;
    vec4 mark = sampleDisc(uv,uint(uMark.z),uint(uMark.w),0u,uLimits,stp);
    float coverage = 1.0 - smoothstep(uMark.y-width,uMark.y+width,edge);
    return mix(uBody.rgb,mark.rgb,mark.a*coverage);
}

// Three overhead diffusers reflected in the phenolic finish, anchored to
// the table. Use the ray footprint to soften the edge on distant balls.
vec3 softboxes(vec3 dir) {
    vec2 hit = P.xz + dir.xz * ((P.y+1560.0) / max(-dir.y,0.08));
    float panel = clamp(floor(hit.x/1010.0+0.5),-1.0,1.0);
    vec2 local = abs(hit - vec2(1010.0*panel,0));
    float d = max(local.x-278.0,local.y-142.0);
    float aa = clamp(fwidth(d)*0.59,20.0,180.0);
    float falloff = exp2(-max(d,0.0)*0.004);
    float surface = 1.0 - smoothstep(-aa,aa,d);
    return vec3(1.0,0.95,0.86) * (surface*0.86+0.09*falloff)*smoothstep(0.08,0.4,-dir.y);
}

void main() {
    vec3 n = normalize(N);
    vec3 view = normalize(uEye-P);
    float front = clamp(dot(n,view),0.0,1.0);
    if (uBody.w > 0.0) {
        float wire = pow(1.0-front,2.3);
        float strength = uBody.w>1.0 ? uBody.w-1.0 : uBody.w*(0.10+1.55*wire);
        frag = vec4(vec3(0.82,0.99,0.96),strength);
        return;
    }
    vec3 pigment = uMark.x > 0.0 ? marking(n) : uBody.rgb;
    vec3 light = normalize(vec3(-0.33,-1.0,-0.38));
    vec3 refl = reflect(-view,n);
    float key = dot(n,light)*0.5+0.5;
    float gloss = pow(1.0-front,4.0);
    float sky = 0.5-0.5*n.y;
    float visibility = 1.0;
    for (int i=0; i<uBallCount; ++i) {
        vec3 d = (uBalls[i].xyz-uSphere.xyz)/uSphere.w;
        float l2 = dot(d,d);
        if (l2 < 1.0 || l2 > 17.0) continue;
        float k = clamp(dot(n,d)*inversesqrt(l2),0.0,1.0);
        visibility *= 1.0 - 0.44*k*k*(1.0-smoothstep(4.0,15.0,l2));
    }
    // Diffuse light is combined in linear space. A low, warm fill reflects
    // from the baize under the ball. Keep contact with the cloth dark.
    vec3 diffuse = vec3(0.068,0.077,0.09) + vec3(0.60,0.60,0.61)*sky
                 + vec3(0.49,0.46,0.43)*key*key
                 + 0.32*uFabric*max(n.y,0.0);
    vec3 spec = softboxes(refl);
    // Fresnel, a soft room horizon and a low reflection from the felt.
    float rim = 0.035 + 0.32*gloss;
    spec += vec3(0.70,0.82,0.98)*rim*smoothstep(-0.69,0.40,-refl.y);
    spec += uFabric*(0.11+0.28*gloss)*smoothstep(0.0,0.55,refl.y);
    // A diffuse bar light along the side of the room. Avoid a repeated
    // line pattern that sparkles on distant, moving balls.
    float side = smoothstep(0.53,0.98,abs(refl.z));
    spec += vec3(0.80,0.85,0.95)*side*0.135*exp2(-30.0*(refl.y+0.24)*(refl.y+0.24));
    spec += vec3(0.24,0.19,0.11)*pow(max(dot(refl,light),0.0),32.0);
    float shade = 1.0-0.65*smoothstep(0.75,1.0,n.y);
    float fall = smoothstep(-uSphere.w*1.25, uSphere.w, uTable.z-uSphere.y);
    vec3 colour = sqrt(max(vec3(0),pigment*pigment*diffuse + spec*spec));
    frag = vec4(colour*visibility*shade*(0.22+0.78*fall),1.0);
}
)GLSL";
} // namespace billiards::native::shaders

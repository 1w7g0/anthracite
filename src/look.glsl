// The shaders, included by look.h. Each part is one C string.
// The game calculates light in display values. Here it is linear (display value to the power 2.2). Full sun and full shade stay
// as bright as in the game, only what lies between changes.
static const char LK_COMMON[] = R"GLSL(
uniform vec4 lkA; // towards the sky, as the camera sees it; w: 1 = better shading, 0 = the game's own
uniform vec4 lkB; // the picture on the screen: x, y, 2 / width, 2 / height
uniform vec4 lkC; // strengths, 0-1: light from sky and ground, shine, light through leaves, relief
uniform vec4 lkD; // strengths, 0-1: contrast of sun and shade, warm sun and cool shade; width of shadow edges 1-3; 1 =
                  // fog in linear light
float lkLuma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}
vec3 lkLin(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(2.2));
}
vec3 lkShow(vec3 c) { // bright parts are rolled off, not cut off
    c = max(c, vec3(0.0));
    return pow(mix(c, 0.6 + 0.4 * (1.0 - exp(-max(c - 0.6, 0.0) / 0.4)), step(vec3(0.6), c)), vec3(1.0 / 2.2));
}
// What a light adds at full angle, matched to the game's brightness at 0.6
vec3 lkPower(vec3 shade, vec3 power) {
    return (lkLin(shade + 0.6 * power) - lkLin(shade)) / 0.6;
}
// Keeps the game's viewing distance: fog in linear light would hide more
float lkClear(float k) {
    return 1.0 - pow(1.0 - k, 2.2);
}
// Shade is lit by the sky from above and the ground from below. The average over all directions is 1
vec3 lkSky(vec3 N, float tint) {
    vec3 up = mix(vec3(1.22), vec3(1.13, 1.22, 1.36), tint), down = mix(vec3(0.70), vec3(0.78, 0.71, 0.60), tint);
    return mix(vec3(1.0), mix(down, up, 0.5 + 0.5 * dot(N, lkA.xyz)), lkC.x);
}
vec3 lkSun(float tint) {
    return mix(vec3(1.0), vec3(1.05, 1.0, 0.90), tint);
}
// Fine relief from the brightness of the texture, close up only
vec3 lkRelief(vec3 N, vec3 P, float h, float depth) {
    vec3 dx = dFdx(P), dy = dFdy(P);
    float size = sqrt(min(dot(dx, dx), dot(dy, dy))), f = depth * lkC.w * (1.0 - smoothstep(0.012, 0.03, size));
    vec3 a = cross(dy, N), b = cross(N, dx);
    float det = dot(dx, a);
    vec3 g = (dFdx(h) * a + dFdy(h) * b) * f / (abs(det) < 1e-12 ? 1e-12 : det);
    return f <= 0.0 ? N : normalize(N - g * (0.6 / max(0.6, length(g))));
}
// Soft shadow edges: a tent filter over 2, 4 or 6 pixels of the shadow map
float lkShadow(sampler2DShadow map, vec3 s) {
    int n = int(lkD.z);
    vec2 size = vec2(textureSize(map, 0)), p = s.xy * size, c = floor(p - 0.5) + 1.5 - float(n);
    float sum = 0.0, all = 0.0, W = float(n);
    if (s.z >= 1.0 || any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0))))
        return 1.0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            vec2 q = c + 2.0 * vec2(float(x), float(y)), k0 = max(vec2(0.0), 1.0 - abs(q - p) / W),
                 k1 = max(vec2(0.0), 1.0 - abs(q + 1.0 - p) / W);
            vec4 k = vec4(k0.x * k1.y, k1.x * k1.y, k1.x * k0.y, k0.x * k0.y);
            sum += dot(k, textureGather(map, (q + 0.5) / size, s.z));
            all += k.x + k.y + k.z + k.w;
        }
    return sum / all;
}
)GLSL";

// Models. Appended to the game's own shader, whose main() is renamed to lkGame(), and uses its variables
static const char LK_MODEL[] = R"GLSL(
uniform int lkLeaf; // the texture has holes: leaves, windows, wire
vec3 lkBump(vec3 N, vec3 P) { // normal map without stored tangents
    vec2 ux = dFdx(texCoord), uy = dFdy(texCoord);
    vec3 px = cross(dFdy(P), N), py = cross(N, dFdx(P)), T = px * ux.x + py * uy.x, B = px * ux.y + py * uy.y;
    float m = max(dot(T, T), dot(B, B));
    vec3 n = texture2D(normalMap, texCoord).xyz * 2.0 - 1.0;
    n.xy *= vec2(1.6, -1.6); // most of the game's maps have green pointing down
    return m < 1e-20 ? N : normalize((T * n.x + B * n.y) * inversesqrt(m) + N * max(n.z, 0.05));
}
void lkModel() {
    vec4 base = texture2D(colorMap, texCoord);
    float w = 1.0 / gl_FragCoord.w;
    vec2 at = (gl_FragCoord.xy - lkB.xy) * lkB.zw - 1.0;
    vec3 P = vec3((at + gl_ProjectionMatrix[2].xy) / vec2(gl_ProjectionMatrix[0].x, gl_ProjectionMatrix[1].y), -1.0) *
             w,
         E = normalize(-P), Ng = normalize(vN);
    if (!gl_FrontFacing && dot(Ng, E) < 0.0)
        Ng = -Ng;
    vec3 N = hasNormalMap == 1 ? lkBump(Ng, P) : Ng;
    N = lkRelief(N, P, lkLuma(base.rgb), 0.010);
    vec3 S = normalize(gl_LightSource[0].position.xyz - P * gl_LightSource[0].position.w);
    float leaf =
        lkLeaf == 0 ? 0.0 : lkC.z * smoothstep(0.0, 0.05, base.g - max(base.r * 0.97, base.b)); // only what is green
    float side = dot(Ng, S), seen = 1.0;
    if (currentlyShadowed == 1 && (side > 0.0 || leaf > 0.0))
        seen = lkShadow(shadowMap, shadowTexCoord.xyz / shadowTexCoord.w);

    vec3 shade = gl_LightModel.ambient.rgb * gl_FrontMaterial.ambient.rgb, shadeLin = lkLin(shade),
         sun = gl_FrontLightProduct[0].diffuse.rgb;
    float day = smoothstep(0.25, 0.6, lkLuma(sun)),
          tint = lkD.y * clamp(lkLuma(sun) * 1.5, 0.0, 1.0); // no extra colour in the dark
    vec3 light = shadeLin * lkSky(N, tint), shine = vec3(0.0), albedo = lkLin(base.rgb);
    float gloss = gl_FrontMaterial.shininess + 2.0;
    vec3 f0 = lkC.y * 0.03 + gl_FrontMaterial.specular.rgb * (8.0 / (gloss + 8.0));
    for (int i = 0; i < LK_LIGHTS; ++i) {
        vec3 power = gl_FrontLightProduct[i].diffuse.rgb;
        if (power.r + power.g + power.b <= 0.0)
            continue;
        vec3 to = gl_LightSource[i].position.xyz - P * gl_LightSource[i].position.w;
        float dist = length(to);
        vec3 l = to / dist;
        if (gl_LightSource[i].position.w != 0.0)
            power /= gl_LightSource[i].constantAttenuation +
                     dist * (gl_LightSource[i].linearAttenuation + dist * gl_LightSource[i].quadraticAttenuation);
        power = lkPower(shade, power);
        if (i == 0)
            power *= seen * lkSun(tint) * (1.0 + 0.15 * lkD.x * day);
        float nl = dot(N, l), front = smoothstep(0.0, 0.12, dot(Ng, l)),
              on = max(nl, 0.0) * front; // none on a face turned away
        // Light through leaves, yellower, strongest when looking towards the sun
        vec3 through =
            leaf * vec3(1.05, 1.0, 0.45) * (0.35 * max(-dot(Ng, l), 0.0) + 0.5 * pow(max(-dot(E, l), 0.0), 4.0) + 0.12);
        light += power * (on * (1.0 - 0.25 * leaf) + through);
        vec3 h = normalize(l + E);
        float f = pow(1.0 - max(dot(h, E), 0.0), 5.0); // Blinn-Phong, normalised
        shine += power * on * (f0 + (1.0 - f0) * f * lkC.y * gloss / (gloss + 30.0)) * (gloss + 8.0) / 8.0 *
                 pow(max(dot(N, h), 0.0), gloss);
    }
    vec3 c = albedo * light * (1.0 - f0) + shine * mix(albedo, vec3(1.0), 0.4);
    if (shouldUseFog == 1) {
        float k = clamp(exp(-gl_Fog.density * gl_Fog.density * w * w), LK_CLEAREST, 1.0);
        if (lkD.w > 0.5)
            c = mix(lkLin(gl_Fog.color.rgb), c, lkClear(k));
        gl_FragColor.rgb = lkShow(c);
        if (lkD.w <= 0.5)
            gl_FragColor.rgb = mix(gl_Fog.color.rgb, gl_FragColor.rgb, k);
    } else
        gl_FragColor.rgb = lkShow(c);
    gl_FragColor.a = base.a * gl_FrontMaterial.diffuse.a * gl_FrontMaterial.specular.a;
}
void main() {
    if (lkA.w > 0.5)
        lkModel();
    else
        lkGame();
}
)GLSL";

// Kinds of ground for the map view. In smaller mip levels the highest kind wins from WATER on, so no line is lost
static const char LK_KIND[] = R"GLSL(
const int OPEN = 0, SCRUB = 1, WOOD = 2, MARSH = 3, ROCK = 4, YARD = 5, HEDGE = 6, WATER = 7, TRACK = 8, GRAVEL = 9,
          ROAD = 10, RAIL = 11, BUILDING = 12;
)GLSL";

// Makes the texture of kinds. Stage 0: where yards are, 1: the final kinds, 2: one mip level.
// Stage 3 to 5: how much of each kind is around a point, four kinds at a time, every 2 m. Borders are drawn from these
static const char LK_BAKE[] = R"GLSL(
uniform sampler2D raw, yards;
uniform int stage, level;
out vec4 result;

int at(sampler2D t, ivec2 p, int l) {
    ivec2 most = max(textureSize(t, 0) >> l, ivec2(1)) - 1;
    return int(texelFetch(t, clamp(p, ivec2(0), most), l).r * 255.0 + 0.5);
}

bool dirt(int k) {
    return k == TRACK || k == GRAVEL;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int k = at(raw, p, 0);
    if (stage == 0) { // 7 x 7 metres of dirt are too wide for a track
        bool all_ = true;
        for (int y = -3; y <= 3 && all_; y++)
            for (int x = -3; x <= 3 && all_; x++)
                all_ = dirt(at(raw, p + ivec2(x, y), 0));
        result = vec4(all_ ? 1.0 : 0.0);
        return;
    }
    if (stage == 1) {
        if (dirt(k)) {
            for (int y = -4; y <= 4; y++)
                for (int x = -4; x <= 4; x++)
                    if (at(yards, p + ivec2(x, y), 0) > 0)
                        k = YARD;
        } else if (k <= SCRUB) { // single trees and gaps do not break up a wood
            int wood = 0;
            for (int y = -6; y <= 6; y += 2)
                for (int x = -6; x <= 6; x += 2)
                    if (at(raw, p + ivec2(x, y), 0) == WOOD)
                        wood++;
            if (wood > 25)
                k = WOOD;
        }
        result = vec4(float(k) / 255.0);
        return;
    }
    if (stage > 2) {
        // roads need to stay where they are, areas may be rounder
        float all_ = 0.0, wide = stage == 3 ? 1.3 : 2.4;
        int first = stage == 3 ? TRACK : stage == 4 ? SCRUB : YARD;
        result = vec4(0.0);
        for (int y = -6; y < 6; y++)
            for (int x = -6; x < 6; x++) {
                vec2 off = vec2(x, y) + 0.5;
                float w = exp(-0.5 * dot(off, off) / (wide * wide));
                int n = at(raw, p * 2 + 1 + ivec2(x, y), 0);
                n = stage < 5 || n < TRACK ? n - first : n == BUILDING ? 3 : -1;
                all_ += w;
                if (n >= 0 && n < 4)
                    result[n] += w;
            }
        result /= all_;
        return;
    }
    int most = 0, votes = 0, q[4];
    for (int n = 0; n < 4; n++)
        q[n] = at(raw, p * 2 + ivec2(n & 1, n >> 1), level);
    for (int n = 0; n < 4; n++) {
        int same = 0;
        for (int m = 0; m < 4; m++)
            if (q[m] == q[n])
                same++;
        if (q[n] >= WATER)
            same = 4 + q[n];
        if (same > votes || same == votes && q[n] > most) {
            votes = same;
            most = q[n];
        }
    }
    result = vec4(float(most) / 255.0);
}
)GLSL";

// Far trees, one shape per kind. The game gives them ambient light only
static const char LK_WOODS_V[] = R"GLSL(#version 430 compatibility
layout(location = 0) in vec3 corner;
layout(location = 1) in vec2 texcoord;
layout(location = 2) in vec3 place;
layout(location = 3) in vec2 turn; // cosine, sine
layout(location = 4) in uint rank;
layout(location = 2) uniform vec3 eye;
layout(location = 3) uniform vec3 ambient;
layout(location = 4) uniform float limit;
layout(location = 5) uniform float reach[27]; // up to here the game draws the tree, squared
out vec2 uv;
out vec3 light;
out float depth;
void main() {
    vec3 away = place - eye;
    // a little less, so that no tree is left out by both
    bool skip = rank > 26u || dot(away, away) < 0.9999 * min(reach[min(rank, 26u)], limit);
    vec3 at = place + vec3(corner.x * turn.x + corner.y * turn.y, corner.y * turn.x - corner.x * turn.y, corner.z);
    vec4 seen = gl_ModelViewMatrix * vec4(at, 1.0);
    gl_Position = skip ? vec4(2.0, 2.0, 2.0, 1.0) : gl_ProjectionMatrix * seen;
    depth = abs(seen.z);
    uv = texcoord;
    light = min(gl_LightModel.ambient.rgb * ambient, 1.0);
}
)GLSL";

static const char LK_WOODS_F[] = R"GLSL(#version 430 compatibility
layout(location = 0) uniform sampler2D leaves;
layout(location = 1) uniform int fog; // 0 none, 1 linear, 2 exp, 3 exp2
in vec2 uv;
in vec3 light;
in float depth;
void main() {
    vec4 c = texture(leaves, uv);
    float k = gl_Fog.density * depth;
    float clear = fog == 0 ? 1.0 : fog == 1 ? (gl_Fog.end - depth) * gl_Fog.scale : fog == 2 ? exp(-k) : exp(-k * k);
    gl_FragColor = vec4(mix(gl_Fog.color.rgb, c.rgb * light, clamp(clear, 0.0, 1.0)), c.a);
}
)GLSL";

// Ground, which the game draws without a shader. GROUND_SHADOW is its second pass near the camera, with the shadow map.
// Locations start high because the game goes on setting uniforms of its own shader by number.
static const char LK_GROUND_V[] = R"GLSL(#version 400 compatibility
#extension GL_ARB_explicit_uniform_location : require
layout(location = 48) uniform int lkMode; // bit 0: vertex colours, bits 2-3: fog, from bit 4: lights that are on
out vec2 t0, t2, t3;
out vec4 t1;
out vec3 gN, gP, gM;
out vec4 gC;
out vec3 gH; // gM, gH: normal and place on the map
out vec2 gT; // in squares of 16 m
void main() {
    gT = gl_MultiTexCoord0.xy;
    vec4 e = gl_ModelViewMatrix * gl_Vertex;
    gP = e.xyz;
    gN = gl_NormalMatrix * gl_Normal;
    gM = gl_Normal;
    gH = gl_Vertex.xyz;
    gC = (lkMode & 1) != 0 ? gl_Color : gl_FrontMaterial.diffuse;
    // Zones have colours of up to 5, which OpenGL clamps after lighting. This is the colour that gives the same
    vec3 sum = gl_LightModel.ambient.rgb * gl_FrontMaterial.ambient.rgb, n = normalize(gN);
    for (int i = 0; i < 8 && lkMode >> 4 + i != 0; i++)
        if ((lkMode >> 4 + i & 1) != 0) {
            vec3 to = gl_LightSource[i].position.xyz - gP * gl_LightSource[i].position.w;
            float d = length(to), at = gl_LightSource[i].position.w != 0.0
                                           ? 1.0 / (gl_LightSource[i].constantAttenuation +
                                                    d * (gl_LightSource[i].linearAttenuation +
                                                         d * gl_LightSource[i].quadraticAttenuation))
                                           : 1.0;
            sum += gl_LightSource[i].diffuse.rgb * max(dot(n, to / d), 0.0) * at;
        }
    gC.rgb = min(gC.rgb * sum, 1.0) / max(sum, vec3(1e-3));
    t0 = (gl_TextureMatrix[0] * gl_MultiTexCoord0).xy;
#ifdef GROUND_SHADOW
    t1 = gl_TextureMatrix[1] *
         vec4(dot(e, gl_EyePlaneS[1]), dot(e, gl_EyePlaneT[1]), dot(e, gl_EyePlaneR[1]), dot(e, gl_EyePlaneQ[1]));
#else
    t1 = gl_TextureMatrix[1] * gl_MultiTexCoord1;
    t2 = (gl_TextureMatrix[2] * gl_MultiTexCoord2).xy;
    t3 = (gl_TextureMatrix[3] * gl_MultiTexCoord3).xy;
#endif
    gl_Position = ftransform();
}
)GLSL";

static const char LK_GROUND_F[] = R"GLSL(
layout(location = 48) uniform int lkMode;
layout(location = 49) uniform sampler2D tex0;
#ifdef GROUND_SHADOW
layout(location = 50) uniform sampler2DShadow tex1;
#else
layout(location = 50) uniform sampler2D tex1;
layout(location = 51) uniform sampler2D tex2;
layout(location = 52) uniform sampler2D tex3;
layout(location = 53) uniform int lkTex; // how they go together, see recipe() in look.h
#endif
#ifdef GROUND_LAYERS // see ground.h
layout(location = 57) uniform usamplerBuffer squares;
layout(location = 58) uniform sampler2DArray masks;
layout(location = 59) uniform sampler2D wholeMap;
layout(location = 60) uniform sampler2D clouds;
layout(location = 61) uniform sampler2DArray kinds[4];
layout(location = 65) uniform vec2 wholeScale; // x is 0 for squares with layers
layout(location = 66) uniform vec4 cloud; // scale, offset; w: sharpness of all textures
layout(location = 67) uniform vec2 mapSize; // in squares
#endif
in vec2 t0, t2, t3;
in vec4 t1;
in vec3 gN, gP, gM;
in vec4 gC;
in vec3 gH;
in vec2 gT;
layout(location = 54)
    uniform vec4 lkView; // x: 1 contour lines, 2 map, +0.25 grid; y: supersampling; z: heights loaded; w: kinds loaded
layout(location = 55) uniform sampler2D lkSurvey; // heights, in squares of 8 m
layout(location = 56) uniform sampler2D lkClass; // the kind of ground of every square metre, from LK_KIND
layout(location = 68) uniform sampler2DArray lkShare; // LK_BAKE: track gravel road rail, scrub wood marsh rock,
                                                      // yard hedge water building

const vec3 lkCasing = vec3(0.24, 0.23, 0.22);

// Smoothed over some 10 metres, or furrows would make ragged lines
float lkHeight() {
    if (lkView.z < 0.5)
        return gH.z;
    vec2 p = gH.xy / 8.0 - 0.5, i = floor(p + 0.5), f = p - i;
    ivec2 most = textureSize(lkSurvey, 0) - 1;
    vec3 x = vec3(0.5 * (0.5 - f.x) * (0.5 - f.x), 0.75 - f.x * f.x, 0.5 * (0.5 + f.x) * (0.5 + f.x));
    vec3 y = vec3(0.5 * (0.5 - f.y) * (0.5 - f.y), 0.75 - f.y * f.y, 0.5 * (0.5 + f.y) * (0.5 + f.y));
    float h = 0.0;
    for (int b = 0; b < 3; b++)
        for (int a = 0; a < 3; a++)
            h += x[a] * y[b] * texelFetch(lkSurvey, clamp(ivec2(i) + ivec2(a, b) - 1, ivec2(0), most), 0).r;
    return h;
}

// How much of a contour line covers this pixel. Lines closer than four pixels fade out.
// 13 mm off, because level ground often lies exactly on a round height
float lkLine(float height, float every, float wide) {
    float h = (height - 0.013) / every, s = max(length(vec2(dFdx(h), dFdy(h))), 1e-6),
          off = abs(fract(h + 0.5) - 0.5) / s;
    return (1.0 - smoothstep(wide * 0.5 - 0.5, wide * 0.5 + 0.5, off)) * (1.0 - smoothstep(0.12, 0.28, s * lkView.y));
}

vec3 lkContours(vec3 c) {
    float h = lkHeight(), a = max(0.45 * lkLine(h, 2.0, 1.1 * lkView.y), 0.75 * lkLine(h, 10.0, 1.7 * lkView.y));
    return mix(c, lkLuma(c) < 0.004 ? c + 0.02 : c * vec3(0.16, 0.11, 0.08),
               a); // light lines where the ground is nearly black
}

float lkDay() {
    return clamp(lkLuma(gl_LightModel.ambient.rgb * gl_FrontMaterial.ambient.rgb + gl_LightSource[0].diffuse.rgb * 0.7),
                 0.4, 1.0);
}

int lkAt(ivec2 p, int level) {
    ivec2 most = max(textureSize(lkClass, 0) >> level, ivec2(1)) - 1;
    return int(texelFetch(lkClass, clamp(p, ivec2(0), most), level).r * 255.0 + 0.5);
}

vec3 lkColour(int k) {
    if (k == SCRUB)
        return vec3(0.878, 0.937, 0.816);
    if (k == WOOD)
        return vec3(0.741, 0.871, 0.631);
    if (k == MARSH)
        return vec3(0.796, 0.894, 0.910);
    if (k == ROCK)
        return vec3(0.902, 0.867, 0.812);
    if (k == YARD)
        return vec3(0.918, 0.890, 0.835);
    if (k == HEDGE)
        return vec3(0.467, 0.678, 0.365);
    if (k == WATER)
        return vec3(0.620, 0.780, 0.949);
    if (k == BUILDING)
        return vec3(0.30, 0.29, 0.28);
    return vec3(1.0);
}

// The ground round a point: a smooth mix of nine squares, sharpened so that borders are curves and not steps
struct Ground {
    vec3 colour; // of what is an area
    float road, gravel, track, rail; // how much of it is one of these
    float solid; // or anything contour lines stop at
};

Ground lkGround(vec2 p, int level, float pixel) {
    float size = float(1 << level), part[BUILDING + 1], all = 0.0, sharp = clamp(2.5 * size / pixel, 1.0, 14.0);
    vec2 q = p / size - 0.5, i = floor(q + 0.5), f = q - i;
    vec3 x = vec3(0.5 * (0.5 - f.x) * (0.5 - f.x), 0.75 - f.x * f.x, 0.5 * (0.5 + f.x) * (0.5 + f.x));
    vec3 y = vec3(0.5 * (0.5 - f.y) * (0.5 - f.y), 0.75 - f.y * f.y, 0.5 * (0.5 + f.y) * (0.5 + f.y));
    for (int k = 0; k <= BUILDING; k++)
        part[k] = 0.0;
    for (int b = 0; b < 3; b++)
        for (int a = 0; a < 3; a++)
            part[min(lkAt(ivec2(i) + ivec2(a, b) - 1, level), BUILDING)] += x[a] * y[b];
    vec3 colour = vec3(0.0);
    for (int k = 0; k <= BUILDING; k++)
        if (part[k] > 0.0) {
            part[k] = pow(part[k], sharp);
            all += part[k];
            colour += part[k] * lkLin(lkColour(k));
        }
    float solid = part[WATER] + part[TRACK] + part[GRAVEL] + part[ROAD] + part[RAIL] + part[BUILDING];
    return Ground(colour / all, part[ROAD] / all, part[GRAVEL] / all, part[TRACK] / all, part[RAIL] / all, solid / all);
}

// Position along a line of this kind: roads run in eight directions, the one with most of it nearby counts
float lkAlong(vec2 p, int kind, int level, float reach) {
    float most = -1.0, t = 0.0;
    for (int n = 0; n < 8; n++) {
        float a = float(n) * 0.3926991;
        vec2 d = vec2(cos(a), sin(a));
        float have = 0.0;
        for (int i = -3; i <= 3; i++)
            if (i != 0 && lkAt(ivec2(floor((p + d * reach * float(i)) / float(1 << level))), level) == kind)
                have += 1.0;
        if (have > most) {
            most = have;
            t = dot(p, d);
        }
    }
    return t;
}

float lkDash(float t, float period, float part, float pixel) {
    float x = abs(fract(t / period) - 0.5) * period, edge = part * period * 0.5;
    return 1.0 - smoothstep(edge - pixel * 0.5, edge + pixel * 0.5, x);
}

)GLSL"
    R"GLSL(
// A smooth curve through the dots (cubic B-spline) out of four lookups
vec4 lkSmooth(vec2 p, float layer) {
    vec2 size = vec2(textureSize(lkShare, 0).xy), q = p * 0.5 - 0.5, i = floor(q), f = q - i, g = 1.0 - f;
    vec2 a = g * g * g / 6.0, d = f * f * f / 6.0, b = 2.0 / 3.0 - 0.5 * f * f * (2.0 - f), c = 1.0 - a - b - d;
    vec2 l = a + b, h = c + d, u = (i - 0.5 + b / l) / size, v = (i + 1.5 + d / h) / size;
    return l.y * (l.x * textureLod(lkShare, vec3(u, layer), 0.0) + h.x * textureLod(lkShare, vec3(v.x, u.y, layer), 0.0)) +
           h.y * (l.x * textureLod(lkShare, vec3(u.x, v.y, layer), 0.0) + h.x * textureLod(lkShare, vec3(v, layer), 0.0));
}

float lkSlope(float x, float y) {
    return max(length(vec2(x, y)), 1e-5);
}

// Ground close enough to see single metres: borders and roads as clean lines. Returns how much stops contour lines
float lkNear(inout vec3 c, vec2 p, float wide) {
    vec4 line = lkSmooth(p, 0.0), part[2] = vec4[2](lkSmooth(p, 1.0), lkSmooth(p, 2.0));
    vec4 dx[2] = vec4[2](dFdx(part[0]), dFdx(part[1])), dy[2] = vec4[2](dFdy(part[0]), dFdy(part[1]));
    float open = 1.0 - dot(line + part[0] + part[1], vec4(1.0)), openx = dFdx(open), openy = dFdy(open);
    // the two kinds with most around here; where they are equal is the border
    vec3 one = vec3(open, openx, openy), two = vec3(-1.0, 0.0, 0.0);
    int first = OPEN, second = OPEN;
    for (int n = 0; n < 8; n++) {
        vec3 k = vec3(part[n >> 2][n & 3], dx[n >> 2][n & 3], dy[n >> 2][n & 3]);
        int kind = n == 7 ? BUILDING : n + SCRUB;
        if (k.x > one.x) {
            two = one;
            second = first;
            one = k;
            first = kind;
        } else if (k.x > two.x) {
            two = k;
            second = kind;
        }
    }
    float mine = clamp(0.5 + (one.x - two.x) / lkSlope(one.y - two.y, one.z - two.z), 0.0, 1.0);
    c = mix(lkLin(lkColour(second)), lkLin(lkColour(first)), mine);
    float solid = mix(second >= WATER ? 1.0 : 0.0, first >= WATER ? 1.0 : 0.0, mine);

    float way = line.x + line.y + line.z, off = (way - 0.4) / lkSlope(dFdx(way), dFdy(way)); // pixels inside the border
    float paved = line.z - line.x - line.y;
    paved = clamp(0.5 + paved / lkSlope(dFdx(paved), dFdy(paved)), 0.0, 1.0);
    float inside = clamp(off + 0.5, 0.0, 1.0), edge = clamp(off + wide + 0.5, 0.0, 1.0) - inside;
    c = mix(c, mix(vec3(1.0), lkLin(vec3(0.80, 0.80, 0.78)), paved), inside);
    c = mix(c, mix(lkLin(vec3(0.47, 0.38, 0.29)), lkLin(lkCasing), paved), max(edge, 0.0));
    float rail = clamp(0.5 + (line.w - 0.4) / lkSlope(dFdx(line.w), dFdy(line.w)), 0.0, 1.0);
    c = mix(c, lkLin(vec3(0.16)), rail);
    return max(solid, max(clamp(off + wide + 0.5, 0.0, 1.0), rail));
}

// Colours after the USGS topographic maps
vec3 lkMap() {
    vec2 dx = dFdx(gH.xy), dy = dFdy(gH.xy);
    float a = length(dx), b = length(dy), pixel = max(max(min(a, b), max(a, b) * 0.35), 1e-3), h = lkHeight();
    vec3 zone = gC.rgb / max(max(gC.r, gC.g), max(gC.b, 1e-3)), c = lkLin(vec3(1.0));
    float hill = dot(normalize(gM), normalize(vec3(-0.5, 0.5, 0.9))), solid = 0.0,
          width = pixel * lkView.y; // of a pixel of the finished picture
    Ground g;
    int level = clamp(int(log2(pixel)), 0, 8);
    float close = lkView.w > 0.5 ? 1.0 - smoothstep(1.1, 1.5, pixel) : 0.0;
    vec3 clean = c;
    float stop = close > 0.0 ? lkNear(clean, gH.xy, clamp(0.12 / pixel, 1.4 * lkView.y, 3.0 * lkView.y)) : 0.0;
    if (lkView.w > 0.5 && close < 1.0) {
        g = lkGround(gH.xy, level, pixel);
        c = g.colour;
        solid = g.solid;
    }
    float far = smoothstep(1.8, 3.2, width), fine = 0.8 * lkLine(h, 2.0, lkView.y) * (1.0 - far),
          five = lkLine(h, 10.0, mix(1.8, 1.0, far) * lkView.y) * mix(1.0, 0.8, far);
    c = mix(c, clean, close);
    solid = mix(solid, stop, close);
    c = mix(c, lkLin(vec3(0.733, 0.561, 0.388)), fine * (1.0 - solid));
    c = mix(c, lkLin(vec3(0.620, 0.392, 0.200)), max(five, far * lkLine(h, 50.0, 1.8 * lkView.y)) * (1.0 - solid));
    if (lkView.w > 0.5 && close < 1.0) {
        vec3 before = c;
        float edge = max(1.1 * width, 0.3), inside = g.road + g.gravel + g.track;
        Ground most = Ground(vec3(0.0), 0.0, 0.0, 0.0, 0.0, 0.0);
        bool near = false; // a smaller size keeps every line
        ivec2 at = ivec2(floor(gH.xy / float(1 << level + 2) - 0.5));
        for (int n = 0; n < 4; n++)
            near = near || lkAt(at + ivec2(n & 1, n >> 1), level + 2) > WATER;
        for (int n = 0; n < 8 && near; n++) {
            float t = float(n) * 0.7853982;
            Ground o = lkGround(gH.xy + edge * vec2(cos(t), sin(t)), level, pixel);
            most.road = max(most.road, o.road);
            most.gravel = max(most.gravel, o.gravel);
            most.track = max(most.track, o.track);
        }
        float dash = 1.0, period = exp2(ceil(log2(12.0 * width)));
        if (most.track + g.track + g.rail > 0.0)
            dash = lkDash(lkAlong(gH.xy, g.rail > g.track ? RAIL : TRACK, level, max(4.0, 3.0 * width)), period, 0.62,
                          pixel);
        // wide enough to be seen as two edges, or one line
        float open = 1.0 - smoothstep(1.4, 2.4, width), narrow = 1.0 - smoothstep(0.5, 0.9, width);
        c = mix(c, vec3(1.0), clamp(g.gravel + g.track, 0.0, 1.0));
        c = mix(c, lkLin(vec3(0.80, 0.80, 0.78)), g.road);
        c = mix(c, lkLin(lkCasing), clamp(most.road - inside, 0.0, 1.0));
        c = mix(c, lkLin(lkCasing), 0.8 * clamp(most.gravel - inside, 0.0, 1.0));
        c = mix(c, lkLin(vec3(0.36, 0.31, 0.26)), dash * clamp(most.track - inside, 0.0, 1.0) * narrow);
        c = mix(c, lkLin(lkCasing), g.road * (1.0 - open));
        c = mix(c, lkLin(vec3(0.36, 0.34, 0.32)), g.gravel * (1.0 - open));
        c = mix(c, lkLin(vec3(0.42, 0.35, 0.28)), dash * g.track * (1.0 - narrow));
        c = mix(c, lkLin(mix(vec3(1.0), vec3(0.12), mix(dash, 1.0, far))), g.rail);
        c = mix(c, before, close);
    }
    float day = clamp(1.7 * lkDay(), 0.5, 1.0);
    return c * lkLin(mix(vec3(1.0), zone, 0.3) * clamp(0.66 + 0.42 * hill, 0.74, 1.0) * day);
}

// Lines every 10 to 1000 metres. Each step fades in when its lines are far enough apart on the screen
vec3 lkGrid(vec3 c) {
    const float every[5] = float[5](10.0, 50.0, 100.0, 500.0, 1000.0);
    vec2 w = max(fwidth(gH.xy), vec2(1e-4));
    float a = 0.0, pixel = max(w.x, w.y) * lkView.y;
    for (int i = 0; i < 5; i++) {
        float seen = smoothstep(45.0, 90.0, every[i] / pixel);
        float strong = 0.22 + 0.13 * float(i), wide = i == 4 ? 1.8 : i > 1 ? 1.2 : 0.9;
        vec2 off = abs(fract(gH.xy / every[i] + 0.5) - 0.5) * every[i] / w,
             on = 1.0 - smoothstep(vec2(wide * 0.5 * lkView.y - 0.5), vec2(wide * 0.5 * lkView.y + 0.5), off);
        a = max(a, seen * strong * max(on.x, on.y));
    }
    return mix(c, lkLin(vec3(0.24, 0.28, 0.58)) * (lkView.x > 1.5 ? 1.0 : 0.25), a);
}

#ifdef GROUND_LAYERS
vec3 lkKindAt(int at, vec2 dx, vec2 dy) {
    uint place = texelFetch(squares, at).r;
    float scale = uintBitsToFloat(texelFetch(squares, at + 1).r);
    vec3 p = vec3(gT * scale, float(place & 255u));
    dx *= scale;
    dy *= scale;
    switch (place >> 8) {
    case 0u:
        return textureGrad(kinds[0], p, dx, dy).rgb;
    case 1u:
        return textureGrad(kinds[1], p, dx, dy).rgb;
    case 2u:
        return textureGrad(kinds[2], p, dx, dy).rgb;
    default:
        return textureGrad(kinds[3], p, dx, dy).rgb;
    }
}

float lkMask(uint n, vec2 p) {
    vec2 corner = vec2(float(n % 256u), float(n / 256u % 256u)) * 16.0;
    return textureLod(masks, vec3((corner + clamp(p * 16.0, 0.5, 15.5)) / 4096.0, float(n / 65536u)), 0.0).r;
}

// Two kinds and the mask between them, then pairs that have a second mask for the pair, and maybe one more alone
vec3 lkLayers() {
    vec2 dx = dFdx(gT) * cloud.w, dy = dFdy(gT) * cloud.w;
    if (wholeScale.x > 0.0)
        return textureGrad(wholeMap, gT * wholeScale, dx * wholeScale, dy * wholeScale).rgb;
    ivec2 square = ivec2(clamp(floor(gT), vec2(0.0), mapSize - 1.0));
    vec2 p = gT - vec2(square);
    int at = (square.y * int(mapSize.x) + square.x) * 2;
    uint list = texelFetch(squares, at).r, mask = texelFetch(squares, at + 1).r;
    int first = int(list >> 8) * 2, n = int(list & 255u);
    vec3 c = lkKindAt(first, dx, dy);
    if (n > 1)
        c = mix(c, lkKindAt(first + 2, dx, dy), lkMask(mask, p));
    for (int i = 2; i < n; i += 2) {
        vec3 next = lkKindAt(first + 2 * i, dx, dy);
        uint over = mask + uint(i) - 1u;
        if (i + 1 < n) {
            next = mix(next, lkKindAt(first + 2 * i + 2, dx, dy), lkMask(over, p));
            over++;
        }
        c = mix(c, next, lkMask(over, p));
    }
    return c;
}
#endif

void main() {
#ifdef GROUND_LAYERS
    vec4 a = vec4(lkLayers(), 1.0);
#else
    vec4 a = texture2D(tex0, t0);
#endif
    vec3 wide = vec3(1.0);
    a.a *= gC.a;
#ifdef GROUND_LAYERS
    if (cloud.x > 0.0)
        wide = textureGrad(clouds, gT * cloud.x + cloud.yz, dFdx(gT) * cloud.x * cloud.w, dFdy(gT) * cloud.x * cloud.w)
                   .rgb;
#elif !defined(GROUND_SHADOW)
    vec4 b = texture2D(tex1, t1.xy), m = texture2D(tex2, t2),
         d = texture2D(tex3, t3); // two kinds of ground, a mask, and a large pattern that hides the repetition
    if ((lkTex & 1) != 0) {
        wide = b.rgb;
        a.a *= b.a;
    }
    if ((lkTex & 2) != 0)
        a.rgb = mix(a.rgb, b.rgb, m.rgb);
    if ((lkTex & 8) != 0)
        a.a = b.a;
    if ((lkTex & 16) != 0)
        a.a = m.a;
    if ((lkTex & 4) != 0) {
        wide = d.rgb;
        a.a *= d.a;
    }
    if ((lkTex & 32) != 0)
        a.a = d.a;
#endif
    vec3 Ng = normalize(gN), N = lkRelief(Ng, gP, lkLuma(a.rgb), 0.022),
         shade = gl_LightModel.ambient.rgb * gl_FrontMaterial.ambient.rgb;
    a.rgb *= wide;
    vec3 flat_ = vec3(0.0);
    float ang = 0.0; // the sun as in the game, and the effect of the relief
    for (int i = 0; i < 8 && lkMode >> 4 + i != 0; i++) {
        vec3 power = gl_LightSource[i].diffuse.rgb;
        if ((lkMode >> 4 + i & 1) == 0)
            continue;
        vec3 to = gl_LightSource[i].position.xyz - gP * gl_LightSource[i].position.w;
        float dist = length(to);
        vec3 l = to / dist;
        if (gl_LightSource[i].position.w != 0.0)
            power /= gl_LightSource[i].constantAttenuation +
                     dist * (gl_LightSource[i].linearAttenuation + dist * gl_LightSource[i].quadraticAttenuation);
        float g = max(dot(Ng, l), 0.0), n = max(dot(N, l), 0.0) * smoothstep(0.0, 0.12, g);
        if (i == 0) {
            flat_ = power * g;
            ang = min(n / max(g, 0.01), 1.6);
        } else
            shade += power * n;
    }
    float day = smoothstep(0.25, 0.6, lkLuma(gl_LightSource[0].diffuse.rgb)),
          tint = lkD.y * clamp(lkLuma(gl_LightSource[0].diffuse.rgb) * 1.5, 0.0, 1.0);
    vec3 col = lkLin(gC.rgb), low = lkLin(shade), sky = lkSky(N, tint), dark = low * sky,
         lit = dark + (lkLin(min(shade + flat_, 1.0)) - low) * ang * lkSun(tint) * (1.0 + 0.08 * lkD.x * day);
#ifdef GROUND_SHADOW
    // Shadows stay as deep as in the game, but are lit by the sky
    vec3 under = min(lkLin(min(shade + flat_, 1.0) * gl_TextureEnvColor[0].rgb) * sky, lit);
    lit = mix(under, lit, lkShadow(tex1, t1.xyz / t1.w));
#endif
    vec3 c = lkLin(a.rgb) * col * lit;
    if (lkView.x > 1.5) {
#ifdef GROUND_SHADOW
        discard; // the same ground once more, near the camera
#endif
        c = lkMap();
    } else if (lkView.x > 0.5)
        c = lkContours(c);
    if (lkView.x > 0.5 && fract(lkView.x) > 0.1)
        c = lkGrid(c);
    int fog = lkView.x > 1.5 ? 0 : lkMode >> 2 & 3;
    float z = abs(gP.z), k = fog == 0 ? 1.0
                                      : clamp(fog == 1   ? (gl_Fog.end - z) * gl_Fog.scale
                                              : fog == 2 ? exp(-gl_Fog.density * z)
                                                         : exp(-gl_Fog.density * gl_Fog.density * z * z),
                                              0.0, 1.0);
    gl_FragColor = vec4(
        lkD.w > 0.5 ? lkShow(mix(lkLin(gl_Fog.color.rgb), c, lkClear(k))) : mix(gl_Fog.color.rgb, lkShow(c), k), a.a);
}
)GLSL";

// Supersampling: the large picture brought down to size
static const char LK_OVER[] = R"GLSL(#version 330 compatibility
uniform sampler2D pic, depth;
uniform vec4 size; // 1 / w, 1 / h, lower left corner
void main() {
    vec2 u = (gl_FragCoord.xy - size.zw) * size.xy, e = 0.25 * size.xy;
    gl_FragColor = vec4(0.25 * (textureLod(pic, u - e, 0.0) + textureLod(pic, u + e, 0.0) +
                                textureLod(pic, u + vec2(e.x, -e.y), 0.0) + textureLod(pic, u + vec2(-e.x, e.y), 0.0))
                                   .rgb,
                        1.0);
    gl_FragDepth = textureLod(depth, u, 0.0).r;
}
)GLSL";

// Everything below works on the finished 3D picture, before labels and panels. One triangle covers it all.
static const char LK_SCREEN_V[] = "#version 330 compatibility\nvoid main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }";
// Ambient occlusion at half size. Red: result, green: distance
static const char LK_AO[] = R"GLSL(#version 330 compatibility
uniform sampler2D depth;
uniform vec4 proj, size;
uniform vec3
    how; // proj: P00 P11 P22 P32; size: 1 / width, 1 / height, height; how: radius in metres, strength, fog density
float Z(vec2 u) {
    return proj.w / (texture2D(depth, u).r * 2.0 - 1.0 + proj.z);
}
vec3 at(vec2 u) {
    float z = Z(u);
    return vec3((u * 2.0 - 1.0) / proj.xy, -1.0) * z;
}
void main() {
    vec2 u = (floor(gl_FragCoord.xy) * 2.0 + 0.5) * size.xy, e = size.xy;
    float z = Z(u), px = how.x * proj.y * size.z * 0.5 / z;
    gl_FragColor = vec4(1.0, z, 0.0, 1.0);
    if (px < 3.0 || texture2D(depth, u).r >= 1.0)
        return;
    vec3 P = at(u), l = P - at(u - vec2(e.x, 0.0)), r = at(u + vec2(e.x, 0.0)) - P, b = P - at(u - vec2(0.0, e.y)),
         t = at(u + vec2(0.0, e.y)) - P; // the flatter side counts
    vec3 N = normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(b.z) < abs(t.z) ? b : t));
    float rad = min(px, 48.0), real = rad / px * how.x, sum = 0.0;
    ivec2 q = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((q.x * 5 + q.y * 7 + (q.x ^ q.y) * 3) & 15) / 16.0; // 4 x 4 directions, evened out in LK_SCREEN
    for (int i = 0; i < 8; i++) {
        float k = (float(i) + turn) / 8.0, a = (float(i) * 2.399963 + turn * 6.2831853);
        vec3 v = at(u + vec2(cos(a), sin(a)) * sqrt(k) * rad * size.xy) - P;
        float d = dot(v, v);
        sum += max(dot(v, N) - 0.02 * real - 0.0015 * z, 0.0) / (d + 0.02 * real * real) *
               max(1.0 - d / (real * real), 0.0) * real;
    }
    gl_FragColor.r =
        mix(1.0, max(1.0 - sum * 0.45, 0.0), how.y * exp(-how.z * how.z * z * z) * smoothstep(3.0, 9.0, px));
}
)GLSL";

// Edge smoothing, sharpening, occlusion and tone in one go.
static const char LK_SCREEN[] = R"GLSL(#version 330 compatibility
uniform sampler2D pic, ao, depth, old;
uniform vec4 size, on, tone, proj, far; /* far: haze colour and strength */
uniform vec2 corner; // size: 1 / w, 1 / h, w, h; on: smoothing, sharpening, occlusion, only what is new; tone: curve,
                     // colour, brightness
float Y(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}
float Yt(vec2 u) {
    return Y(textureLod(pic, u, 0.0).rgb);
}
void main() {
    vec2 u = (gl_FragCoord.xy - corner) * size.xy, e = size.xy;
    float deep = texture2D(depth, u).r;
    if (on.w > 0.0 && deep == texture2D(old, u).r)
        discard;
    vec3 c = textureLod(pic, u, 0.0).rgb;
    if (on.x + on.y > 0.0) {
        vec3 n = textureLodOffset(pic, u, 0.0, ivec2(0, 1)).rgb, s = textureLodOffset(pic, u, 0.0, ivec2(0, -1)).rgb,
             r = textureLodOffset(pic, u, 0.0, ivec2(1, 0)).rgb, l = textureLodOffset(pic, u, 0.0, ivec2(-1, 0)).rgb,
             m = c;
        float M = Y(c), a = Y(n), b = Y(s), f = Y(r), d = Y(l), hi = max(M, max(max(a, b), max(f, d))),
              lo = min(M, min(min(a, b), min(f, d))), range = hi - lo;
        bool edge = false;
        if (on.x > 0.0 &&
            range > max(0.045, hi * 0.13)) { // an edge: find its direction and length, then shift the sample across it
            float ne = Yt(u + e), sw = Yt(u - e), se = Yt(u + vec2(e.x, -e.y)), nw = Yt(u + vec2(-e.x, e.y));
            bool flat_ = abs(nw + sw - 2.0 * d) + 2.0 * abs(a + b - 2.0 * M) + abs(ne + se - 2.0 * f) >=
                         abs(nw + ne - 2.0 * a) + 2.0 * abs(d + f - 2.0 * M) + abs(sw + se - 2.0 * b);
            float p = flat_ ? a : f, q = flat_ ? b : d, gp = abs(p - M), gq = abs(q - M), step_ = flat_ ? e.y : e.x,
                  level;
            if (gq > gp) {
                step_ = -step_;
                level = 0.5 * (q + M);
            } else
                level = 0.5 * (p + M);
            float g = max(gp, gq) * 0.25;
            vec2 along = flat_ ? vec2(e.x, 0.0) : vec2(0.0, e.y), across = flat_ ? vec2(0.0, step_) : vec2(step_, 0.0),
                 h = u + across * 0.5, u1 = h, u2 = h;
            float e1 = 0.0, e2 = 0.0, len[6] = float[6](1.0, 1.0, 1.5, 2.0, 4.0, 8.0);
            for (int i = 0; i < 6; i++)
                if (abs(e1) < g) {
                    u1 -= along * len[i];
                    e1 = Yt(u1) - level;
                }
            for (int i = 0; i < 6; i++)
                if (abs(e2) < g) {
                    u2 += along * len[i];
                    e2 = Yt(u2) - level;
                }
            float d1 = flat_ ? u.x - u1.x : u.y - u1.y, d2 = flat_ ? u2.x - u.x : u2.y - u.y, end = d1 < d2 ? e1 : e2,
                  off = (M - level < 0.0) != (end < 0.0) ? 0.5 - min(d1, d2) / (d1 + d2) : 0.0;
            float w = clamp(abs((2.0 * (a + b + d + f) + ne + nw + se + sw) / 12.0 - M) / range, 0.0, 1.0);
            w = w * w * (3.0 - 2.0 * w);
            off = max(off, w * w * 0.5); // single pixels
            c = textureLod(pic, u + across * off, 0.0).rgb;
            edge = off > 0.05;
        }
        if (on.y > 0.0 && !edge) { // less where contrast is high already
            float room = clamp(min(lo, 1.0 - hi) / max(hi, 0.01), 0.0, 1.0);
            vec3 k = c + (c - 0.25 * (n + s + r + l)) * on.y * (0.6 + 0.8 * sqrt(room)),
                 dark = min(m, min(min(n, s), min(r, l))), light = max(m, max(max(n, s), max(r, l))),
                 give = 0.15 * (light - dark);
            c = clamp(k, max(dark - give, 0.0), min(light + give, 1.0));
        }
    }
    if (on.z > 0.0) { // four samples cover all directions; those at another distance do not count
        float z = proj.w / (texture2D(depth, u).r * 2.0 - 1.0 + proj.z), sum = 0.0, all = 1e-4;
        vec2 h = size.xy * 2.0;
        for (int i = 0; i < 4; i++) {
            vec2 v = textureLod(ao, u + vec2(float(i & 1) * 2.0 - 1.0, float(i >> 1) * 2.0 - 1.0) * h, 0.0).rg;
            float w = exp(-abs(v.y - z) * 24.0 / z) + 1e-4;
            sum += v.x * w;
            all += w;
        }
        float k = sum / all;
        c *= pow(k, 1.0 / 2.2); // in linear light
    }
    if (far.w > 0.0 && deep < 1.0)
        c = mix(c, far.rgb, far.w * 0.6 * (1.0 - exp(-proj.w / (deep * 2.0 - 1.0 + proj.z) / 3500.0)));
    if (tone.x > 0.0 || tone.y != 1.0 || tone.z != 1.0) {
        c = clamp(c * tone.z, 0.0, 1.0);
        float y = Y(c), a = 1.0 + 0.5 * tone.x, p = pow(y, a),
              t = p / max(p + pow(1.0 - y, a) * pow(0.43, a - 1.0), 1e-5);
        c = mix(vec3(t), c * (t / max(y, 1e-3)), tone.y); // an S curve round 0.3, on brightness only
        c += (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    }
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";

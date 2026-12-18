#version 460
// Maps smooth iteration counts to colours with a cosine palette
// (https://iquilezles.org/articles/palettes/):  col(t) = a + b * cos(2pi (c t + d)).
//
// Two image layers are composited:
//   work  - the image currently being computed, tile by tile (texels not done yet hold -2)
//   front - the last finished image, possibly computed for an older camera
// Each layer has an affine map  texel = a * fragCoord + b  that reprojects it onto the current
// camera, so panning/zooming responds instantly while the new image catches up.
out vec4 fragColor;

uniform sampler2D uFront, uWork;
uniform bool uFrontValid, uWorkValid;
uniform vec3 uFrontMap, uWorkMap; // (a, bx, by)

uniform vec3  uPalA, uPalB, uPalC, uPalD;
uniform float uDensity;   // palette cycles per unit of mapped iteration
uniform float uOffset;    // phase shift (animate this for colour cycling)
uniform int   uMapping;   // 0 = linear, 1 = sqrt, 2 = log
uniform vec3  uInterior;
uniform bool  uAutoRange; // colour relative to the smallest iteration count in the image

// Minimum escape iteration of each layer (float bits; 0xFFFFFFFF = none), see iterate.comp.
layout(std430, binding = 4) readonly buffer FrontStats { uint frontMinBits; };
layout(std430, binding = 5) readonly buffer WorkStats { uint workMinBits; };

const vec3 kBackground = vec3(0.08);

vec3 shade(float v, float minIter)
{
    if (v < 0.0) return uInterior;
    float t = uAutoRange ? max(v - minIter, 0.0) : v;
    if (uMapping == 1) t = sqrt(t);
    else if (uMapping == 2) t = log(t + 1.0) * 8.0;
    t = t * uDensity * 0.05 + uOffset;
    return uPalA + uPalB * cos(6.2831853 * (uPalC * t + uPalD));
}

// Returns true and the iteration value if this layer has data for the current fragment.
bool fetchLayer(sampler2D tex, vec3 map, out float v)
{
    ivec2 texel = ivec2(floor(gl_FragCoord.xy * map.x + map.yz));
    if (any(lessThan(texel, ivec2(0))) || any(greaterThanEqual(texel, textureSize(tex, 0)))) return false;
    v = texelFetch(tex, texel, 0).r;
    return v > -1.5; // -2 = not computed yet
}

void main()
{
    // Both layers use the *front* image's minimum when there is one: the work image's minimum
    // keeps changing while its tiles come in, which would make the colours flicker.
    uint bits = (uFrontValid && frontMinBits != 0xFFFFFFFFu) ? frontMinBits : workMinBits;
    float minIter = bits == 0xFFFFFFFFu ? 0.0 : uintBitsToFloat(bits);

    float v;
    if (uWorkValid && fetchLayer(uWork, uWorkMap, v)) fragColor = vec4(shade(v, minIter), 1.0);
    else if (uFrontValid && fetchLayer(uFront, uFrontMap, v)) fragColor = vec4(shade(v, minIter), 1.0);
    else fragColor = vec4(kBackground, 1.0);
}

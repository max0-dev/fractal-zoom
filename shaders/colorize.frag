#version 460
// Maps smooth iteration counts to colours with a cosine palette
// (https://iquilezles.org/articles/palettes/):  col(t) = a + b * cos(2pi (c t + d)).
out vec4 fragColor;

uniform sampler2D uIter;
uniform vec3  uPalA, uPalB, uPalC, uPalD;
uniform float uDensity;   // palette cycles per unit of mapped iteration
uniform float uOffset;    // phase shift (animate this for colour cycling)
uniform int   uMapping;   // 0 = linear, 1 = sqrt, 2 = log
uniform vec3  uInterior;

vec3 shade(float v)
{
    if (v < 0.0) return uInterior;
    float t = v;
    if (uMapping == 1) t = sqrt(v);
    else if (uMapping == 2) t = log(v + 1.0) * 8.0;
    t = t * uDensity * 0.05 + uOffset;
    return uPalA + uPalB * cos(6.2831853 * (uPalC * t + uPalD));
}

void main()
{
    ivec2 size = textureSize(uIter, 0);
    ivec2 texel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), size - 1);
    fragColor = vec4(shade(texelFetch(uIter, texel, 0).r), 1.0);
}

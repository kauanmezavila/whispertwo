#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

out vec4 finalColor;

uniform sampler2D texture0;
uniform float freezeAmount;
uniform float time;

#define PI 3.14159265359

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);

    f = f * f * (3.0 - 2.0 * f);

    float a = hash(i);
    float b = hash(i + vec2(1.0, 0.0));
    float c = hash(i + vec2(0.0, 1.0));
    float d = hash(i + vec2(1.0, 1.0));

    return mix(mix(a, b, f.x),
               mix(c, d, f.x), f.y);
}

void main()
{
    vec2 uv = fragTexCoord;
    vec2 centered = uv - 0.5;

    float amount = clamp(freezeAmount, 0.0, 1.0);

    float edge = length(centered * vec2(1.0, 0.85));
    float frostFront = mix(0.95, 0.25, amount);

    float frostNoise = noise(uv * 13.0) * 0.72
                       + noise(uv * 26.0 + 4.7) * 0.28;
    float frost = smoothstep(
        frostFront - 0.12,
        frostFront + 0.12,
        edge + frostNoise * 0.12
    );

    vec2 crystalUV = uv * 32.0;
    float crystals = noise(crystalUV + time * 0.015);

    float crystalDetail = smoothstep(
        0.58, 0.85,
        crystals + frost * 0.25
    );

    vec2 distortion = (vec2(frostNoise, crystals) - 0.5) * 0.012 * amount;

    vec2 distortedUV = uv + distortion;

    vec3 color = texture(texture0, distortedUV).rgb;

    vec3 coldColor = vec3(
        color.r * 0.65,
        color.g * 0.85,
        color.b * 1.15
    );

    color = mix(color, coldColor, amount * 0.8);

    vec3 iceColor = vec3(0.72, 0.90, 1.0);

    float frostIntensity = frost * amount;
    frostIntensity = clamp(
        frostIntensity + crystalDetail * frost * amount * 0.45,
        0.0, 1.0
    );

    color = mix(color, iceColor, frostIntensity * 0.92);

    color *= 1.0 - amount * 0.12;

    finalColor = vec4(color, 1.0) * fragColor;
}

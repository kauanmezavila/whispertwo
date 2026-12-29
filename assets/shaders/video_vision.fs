#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

out vec4 finalColor;

uniform sampler2D texture0;
uniform float uTime;
uniform float uIntensity;
uniform float uWakeProgress;

void main()
{
    float intensity = clamp(uIntensity, 0.0, 1.0);
    vec2 uv = fragTexCoord;

    float edgeDistance = distance(uv, vec2(0.5));
    float vignette = smoothstep(0.18, 0.76, edgeDistance);
    float wave = sin(uv.y * 24.0 + uTime * 2.1) * 0.0035
               + sin(uv.x * 13.0 - uTime * 1.4) * 0.002;
    uv.x += wave * intensity * (0.35 + vignette);

    vec2 texel = 1.6 / vec2(textureSize(texture0, 0));
    vec3 blurred = texture(texture0, uv).rgb;
    blurred += texture(texture0, uv + vec2(texel.x, 0.0)).rgb;
    blurred += texture(texture0, uv - vec2(texel.x, 0.0)).rgb;
    blurred += texture(texture0, uv + vec2(0.0, texel.y)).rgb;
    blurred += texture(texture0, uv - vec2(0.0, texel.y)).rgb;
    blurred += texture(texture0, uv + texel).rgb;
    blurred += texture(texture0, uv - texel).rgb;
    blurred += texture(texture0, uv + vec2(texel.x, -texel.y)).rgb;
    blurred += texture(texture0, uv + vec2(-texel.x, texel.y)).rgb;
    blurred /= 9.0;

    float split = 0.0045 * intensity;
    float red = texture(texture0, uv + vec2(split, 0.0)).r;
    float green = texture(texture0, uv).g;
    float blue = texture(texture0, uv - vec2(split, 0.0)).b;
    vec3 color = mix(vec3(red, green, blue), blurred, intensity * 0.78);

    float luminance = dot(color, vec3(0.299, 0.587, 0.114));
    vec3 hallucinationColor = vec3(blue * 0.88,
                                   luminance * 0.72,
                                   red * 1.12);
    color = mix(color, hallucinationColor, intensity * 0.28);
    color *= 1.0 - vignette * intensity * 0.92;
    color *= 1.0 - intensity * 0.08;

    float eyeOpening = mix(0.008, 0.60, clamp(uWakeProgress, 0.0, 1.0));
    eyeOpening += sin(uv.x * 8.0 + uTime * 0.45)
                  * 0.006 * (1.0 - uWakeProgress);
    float eyeMask = 1.0 - smoothstep(eyeOpening, eyeOpening + 0.035,
                                    abs(uv.y - 0.5));
    color *= eyeMask;

    float grain = fract(sin(dot(fragTexCoord * (uTime + 17.0),
                                vec2(12.9898, 78.233))) * 43758.5453);
    color += (grain - 0.5) * intensity * vignette * 0.07;

    finalColor = vec4(clamp(color, 0.0, 1.0), 1.0) * fragColor;
}

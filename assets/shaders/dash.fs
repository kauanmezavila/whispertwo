#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

out vec4 finalColor;

uniform sampler2D texture0;

uniform float time;
uniform float dashProgress;
uniform vec2 dashDirection;

void main()
{
    vec2 uv = fragTexCoord;

    float intensity = sin(dashProgress * 3.14159);

    vec2 direction = normalize(dashDirection + vec2(0.0001));

    float chroma = 0.012 * intensity;

    float r = texture(
        texture0,
        uv - direction * chroma
    ).r;

    float g = texture(texture0, uv).g;

    float b = texture(
        texture0,
        uv + direction * chroma
    ).b;

    vec4 original = texture(texture0, uv);

    vec3 color = vec3(r, g, b);

    float wave = sin(
        uv.y * 35.0 + time * 25.0
    ) * 0.003 * intensity;

    vec2 distortedUV = uv + direction * wave;

    vec4 distorted = texture(texture0, distortedUV);

    color = mix(color, distorted.rgb, intensity * 0.5);

    color = mix(
        color,
        color * 0.45,
        intensity
    );

    color += intensity * 0.1;

    color *= 1.0 + intensity * 0.65;
    
    finalColor = vec4(color, original.a) * fragColor;
}

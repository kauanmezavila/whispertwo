#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

out vec4 finalColor;

uniform sampler2D texture0;
uniform float uTime;
uniform float uIntensity;
uniform float uPulse;

float hash(vec2 p)
{
    return fract(
        sin(dot(p, vec2(127.1, 311.7)))
        * 43758.5453
    );
}

float snowFlake(vec2 cell, vec2 local, vec2 offset, float size, float speed)
{
    vec2 id = cell + offset;
    float rnd = hash(id);
    vec2 position = vec2(hash(id + 12.4), hash(id + 54.3)) - 0.5;
    float phase = uTime * speed + rnd * 6.28318;
    position.x += sin(phase) * 0.04;

    vec2 delta = local - offset - position;
    vec2 windDirection = normalize(vec2(-0.85, 0.35));
    vec2 acrossWind = vec2(-windDirection.y, windDirection.x);
    float radius = size * mix(0.65, 1.45, rnd);
    float elongation = mix(1.0, 4.0, rnd);
    vec2 flakePosition = vec2(dot(delta, acrossWind) / radius,
                              dot(delta, windDirection) / (radius * elongation));
    float distanceToFlake = length(flakePosition);
    float core = 1.0 - smoothstep(0.5, 1.0, distanceToFlake);
    float softEdge = 1.0 - smoothstep(1.0, 2.0, distanceToFlake);
    float visibility = step(0.28, rnd);
    return (core * 0.82 + softEdge * 0.18) * visibility;
}

float snowLayer(vec2 uv, float scale, float speed, float size)
{
    vec2 p = uv * scale + vec2(-0.85, 0.35) * uTime * speed;
    vec2 cell = floor(p);
    vec2 local = fract(p) - 0.5;

    float particle = snowFlake(cell, local, vec2(0.0), size, speed);
    particle += snowFlake(cell, local, vec2(1.0, 0.0), size, speed);
    particle += snowFlake(cell, local, vec2(-1.0, 0.0), size, speed);
    particle += snowFlake(cell, local, vec2(0.0, 1.0), size, speed);
    particle += snowFlake(cell, local, vec2(0.0, -1.0), size, speed);
    return clamp(particle, 0.0, 1.0);
}

void main()
{
    vec2 uv = fragTexCoord;

    float intensity = clamp(uIntensity, 0.0, 1.5);

    float aberration = 0.0012 * intensity;

    float r = texture(
        texture0,
        uv + vec2(aberration, 0.0)
    ).r;

    float g = texture(texture0, uv).g;

    float b = texture(
        texture0,
        uv - vec2(aberration, 0.0)
    ).b;

    vec3 color = vec3(r, g, b);

    float luminance = dot(
        color,
        vec3(0.299, 0.587, 0.114)
    );

    vec3 bloodColor = vec3(
        luminance * 1.35,
        luminance * 0.18,
        luminance * 0.15
    );

    color = mix(
        color,
        bloodColor,
        clamp(intensity * 0.48, 0.0, 1.0)
    );

    float pulse = sin(uTime * 5.0) * 0.5 + 0.5;

    color += vec3(0.12, 0.0, 0.0)
        * pulse
        * uPulse
        * intensity;

    float dist = distance(uv, vec2(0.5));

    float vignette = smoothstep(
        0.35,
        0.85,
        dist
    );

    color *= 1.0 - vignette * 0.35 * intensity;

    float storm = clamp(intensity, 0.0, 1.0);

    float snowMid = snowLayer(
        uv,
        75.0,
        0.85,
        0.055
    );

    float snowNear = snowLayer(
        uv,
        110.0,
        1.35,
        0.09
    );

    float snow = snowMid * 0.65 + snowNear;

    color = mix(
        color,
        vec3(0.82, 0.89, 0.98),
        clamp(snow * storm * 0.9, 0.0, 1.0)
    );

    vec2 windUV = uv;

    windUV.x += windUV.y * 0.5;
    windUV += vec2(-uTime * 1.8, uTime * 0.6);

    vec2 windCell = floor(windUV * vec2(18.0, 95.0));
    float windNoise = hash(windCell);

    float streaks = smoothstep(
        0.91,
        0.99,
        windNoise
    );

    color += vec3(0.65, 0.75, 0.9)
        * streaks
        * storm
        * 0.35;


    vec2 fogUV = uv * vec2(5.0, 3.0)
                 + vec2(-uTime * 0.12, uTime * 0.06);
    float fogNoise = 0.5
                     + 0.25 * sin(fogUV.x + fogUV.y * 1.7)
                     + 0.25 * sin(fogUV.y * 2.1 - fogUV.x * 0.6);


    float fogDensity = 0.55 + fogNoise * 0.35;
    float fog = min(fogDensity * storm, 0.92);

    vec3 fogColor = vec3(
        0.78,
        0.85,
        0.91
    );

    color = mix(
        color,
        fogColor,
        fog
    );


    color *= vec3(0.82, 0.9, 1.05);
    
    float grain = fract(
        sin(dot(uv * uTime, vec2(12.9898, 78.233)))
        * 43758.5453
    );

    color += (grain - 0.5)
        * 0.025
        * intensity;

    finalColor = vec4(
        clamp(color, 0.0, 1.0),
        1.0
    ) * fragColor;
}

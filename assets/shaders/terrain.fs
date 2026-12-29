#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragWorldPosition;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 fogCameraPosition;
uniform float fogEnabled;

out vec4 finalColor;

void main()
{
    vec4 texel = texture(texture0, fragTexCoord);
    vec4 color = texel * colDiffuse * fragColor;
    float distanceToCamera = distance(fragWorldPosition, fogCameraPosition);
    float fogAmount = smoothstep(28.0, 76.0, distanceToCamera) * fogEnabled;
    color.rgb = mix(color.rgb, vec3(0.84, 0.89, 0.93), fogAmount);
    finalColor = color;
}

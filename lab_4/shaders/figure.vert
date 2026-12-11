#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec3 normal;
layout(set=0, binding=0, std140) uniform Scene {
    mat4 model; mat4 view; mat4 projection;
    vec4 shadowOptions; vec4 eye; vec4 lightDirection; vec4 lightColor;
    vec4 ambient; vec4 specular;
    mat4 lightViewProjection;
} scene;
layout(location=0) out vec3 worldNormal;
layout(location=1) out vec3 worldPosition;
layout(location=2) out vec2 textureUV;
layout(location=3) out vec4 lightClip;
void main() {
    textureUV = uv;
    vec4 world = scene.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    lightClip = scene.lightViewProjection * world;
    worldNormal = transpose(inverse(mat3(scene.model))) * normal;
    gl_Position = scene.projection * scene.view * world;
}

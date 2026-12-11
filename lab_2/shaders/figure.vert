#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec3 normal;
layout(set=0, binding=0, std140) uniform Scene {
    mat4 model; mat4 view; mat4 projection;
    vec4 albedo; vec4 eye; vec4 lightDirection; vec4 lightColor;
    vec4 ambient; vec4 specular;
} scene;
layout(location=0) out vec3 worldNormal;
layout(location=1) out vec3 worldPosition;
void main() {
    vec4 world = scene.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(scene.model))) * normal;
    gl_Position = scene.projection * scene.view * world;
}

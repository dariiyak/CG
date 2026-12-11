#version 450
layout(location=0) in vec3 position;
layout(binding=0) uniform Scene { mat4 model; mat4 view; mat4 projection; } scene;
layout(location=0) out vec3 worldPosition;
void main() {
    vec4 world = scene.model * vec4(position, 1.0);
    gl_Position = scene.projection * scene.view * world;
    worldPosition = world.xyz;
}

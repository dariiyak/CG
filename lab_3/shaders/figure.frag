#version 450
layout(location=0) in vec3 worldNormal;
layout(location=1) in vec3 worldPosition;
layout(location=0) out vec4 outColor;
layout(set=0, binding=0, std140) uniform Scene {
    mat4 model; mat4 view; mat4 projection;
    vec4 albedo; vec4 eye; vec4 lightDirection; vec4 lightColor;
    vec4 ambient; vec4 specular;
} scene;
vec3 safeNormalize(vec3 v) {
    return v * inversesqrt(max(dot(v, v), 1e-12));
}
layout(location=2) in vec2 textureUV;
layout(set=0, binding=1) uniform sampler2D albedoTexture;
void main() {
    vec3 albedo = texture(albedoTexture, textureUV).rgb;
    vec3 N = safeNormalize(worldNormal);
    // Direction is the direction of light rays, hence the minus sign.
    vec3 L = safeNormalize(-scene.lightDirection.xyz);
    vec3 V = safeNormalize(scene.eye.xyz - worldPosition);
    vec3 H = safeNormalize(L + V);
    float diffuse = max(dot(N, L), 0.0);
    float highlight = diffuse > 0.0 ? pow(max(dot(N, H), 0.0), scene.specular.w) : 0.0;
    vec3 ambient = scene.ambient.rgb * scene.ambient.w * albedo;
    vec3 direct = scene.lightColor.rgb * scene.lightColor.w *
        (albedo * diffuse + scene.specular.rgb * highlight);
    outColor = vec4(ambient + direct, 1.0);
}

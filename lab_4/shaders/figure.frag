#version 450
layout(location=0) in vec3 worldNormal;
layout(location=1) in vec3 worldPosition;
layout(location=0) out vec4 outColor;
layout(set=0, binding=0, std140) uniform Scene {
    mat4 model; mat4 view; mat4 projection;
    vec4 shadowOptions; vec4 eye; vec4 lightDirection; vec4 lightColor;
    vec4 ambient; vec4 specular;
    mat4 lightViewProjection;
} scene;
vec3 safeNormalize(vec3 v) {
    return v * inversesqrt(max(dot(v, v), 1e-12));
}
layout(location=2) in vec2 textureUV;
layout(set=0, binding=1) uniform sampler2D albedoTexture;
layout(location=3) in vec4 lightClip;
layout(set=0, binding=2) uniform sampler2DShadow shadowMap;

float visibility() {
    vec3 ndc = lightClip.xyz / lightClip.w;
    vec2 uv = ndc.xy * 0.5 + 0.5;
    // Vulkan depth is already in [0, 1]. LESS returns 1 for a lit fragment.
    if (ndc.z <= 0.0 || ndc.z >= 1.0 ||
        any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0))))
        return 1.0;
    return texture(shadowMap, vec3(uv, ndc.z));
}
void main() {
    vec3 albedo = texture(albedoTexture, textureUV).rgb;
    if (scene.shadowOptions.y > 0.5) {
        vec2 tile = floor(worldPosition.xz * 1.25);
        float checker = mod(tile.x + tile.y, 2.0);
        albedo = mix(vec3(0.22, 0.26, 0.31), vec3(0.33, 0.37, 0.43), checker);
    }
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
    outColor = vec4(ambient + direct * (scene.shadowOptions.x > 0.5 ? visibility() : 1.0), 1.0);
}

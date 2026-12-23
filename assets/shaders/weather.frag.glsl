#version 450

layout(set = 1, binding = 1) uniform sampler2D rainTex;
layout(set = 1, binding = 2) uniform sampler2D splashTex;
layout(set = 1, binding = 3) uniform sampler2D snowTex;

layout(push_constant) uniform Push {
    float time;
    float intensity;
    int kind;
} push;

layout(location = 0) in vec2 vUv;
layout(location = 1) in float vFade;

layout(location = 0) out vec4 outColor;

void main() {
    // Water is drawn by brightening what is behind it: the blend is twice
    // source times destination, where middle grey changes nothing. So it is
    // dark at night and pale against the sky without being told either.
    if (push.kind == 0) {
        // Its red channel is a hair under grey everywhere.
        vec3 c = texture(rainTex, vUv).ggg;
        outColor = vec4(mix(vec3(0.5), max(c, vec3(0.5)), vFade), 1.0);
    } else if (push.kind == 1) {
        outColor = vec4(mix(vec3(0.5), texture(splashTex, vUv).ggg, vFade), 1.0);
    } else {
        vec4 c = texture(snowTex, vUv);
        outColor = vec4(c.rgb, c.a * vFade);
    }
}

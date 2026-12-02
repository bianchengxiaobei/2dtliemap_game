$input v_texcoord0, v_color0, v_fogrow

#include <bgfx_shader.sh>

uniform vec4 u_fogScreen;
uniform vec4 u_fogNear;
uniform vec4 u_fogShape;
uniform vec4 u_fogWind;

SAMPLER2D(s_fogNoise, 1);

vec2 fogPzCoord(vec2 fragCoord, float scale)
{
    vec2 screen = max(u_fogScreen.xy, vec2(1.0, 1.0));
    float zoom = max(u_fogShape.w, 0.0001);
    vec2 fcoord = vec2(fragCoord.x / (screen.x / zoom),
                       1.0 - fragCoord.y / (screen.y / zoom));
    return (vec2(fcoord.x * screen.x, fcoord.y * screen.y) +
            u_fogNear.xy) * scale;
}

float fogNoisePz(vec2 fragCoord)
{
    vec2 uv = fogPzCoord(fragCoord, 0.0002);
    vec2 wind = u_fogWind.xy;
    vec4 tex = texture2D(s_fogNoise, uv + wind * 0.00035);
    float value = 0.5 * tex.r;
    tex = texture2D(s_fogNoise, uv + wind * 0.00070);
    value += 0.25 * tex.g;
    tex = texture2D(s_fogNoise, (uv + wind * 0.00040) * 3.0);
    value += 0.125 * tex.b;
    return clamp(0.5 + 0.5 * (value / 0.875), 0.0, 1.0);
}

float fogBorderNoise(vec2 uv, float rowOffset)
{
    return texture2D(s_fogNoise, uv + vec2(rowOffset, rowOffset)).a;
}

void main()
{
    float layerAlpha = v_color0.a;
    float localY = clamp(v_texcoord0.y, 0.0, 1.0);
    vec2 screen = max(u_fogScreen.xy, vec2(1.0, 1.0));
    vec2 fragCoord = gl_FragCoord.xy;
    vec2 frag = fragCoord / screen;
    vec2 circleCenter = clamp(u_fogWind.zw, vec2(-2.0, -2.0), vec2(3.0, 3.0));
    float circleBase = smoothstep(0.01, 0.99,
                                  distance(frag, circleCenter) *
                                      max(u_fogNear.w, 0.0) *
                                      max(u_fogShape.w, 0.0));
    float circleFloor = clamp(u_fogNear.z, 0.0, 1.0);
    float nearFade = circleFloor + (1.0 - circleFloor) * circleBase;

    float side = clamp(u_fogShape.x * abs(dFdx(v_texcoord0.x)),
                       0.001, 4.0);
    float edgeX = clamp(min(v_texcoord0.x / side,
                            (1.0 - v_texcoord0.x) / side), 0.0, 1.0);
    float rowOffset = clamp(v_fogrow, 0.0, 1.0);
    vec2 borderUv = fogPzCoord(fragCoord, 0.00035);
    float topNoise = fogBorderNoise(borderUv, rowOffset);
    float bottomNoise =
        fogBorderNoise(borderUv + vec2(0.5, 0.5), rowOffset);
    float topHeight = max(u_fogShape.y * (1.0 - 0.5 * topNoise), 0.001);
    float bottomHeight =
        max(u_fogShape.z * (1.0 - 0.5 * bottomNoise), 0.001);
    float edgeY = clamp(min(localY / topHeight,
                            (1.0 - localY) / bottomHeight), 0.0, 1.0);
    float border = min(edgeX, edgeY);
    vec2 finalUv = fogPzCoord(fragCoord, 0.00085);
    float borderNoise = fogBorderNoise(finalUv, rowOffset);
    border += (1.0 - border) * (borderNoise * border);
    border *= border;

    float n = fogNoisePz(fragCoord);
    float density = clamp((n - 0.5) / 0.5, 0.0, 1.0);
    float alpha = layerAlpha * density * nearFade * border;
    gl_FragColor = vec4(v_color0.rgb * n, clamp(alpha, 0.0, 1.0));
}

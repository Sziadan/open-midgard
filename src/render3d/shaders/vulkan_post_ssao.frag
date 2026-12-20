#version 450
#ifdef QUAD_TAPS
#extension GL_KHR_shader_subgroup_quad : require
#endif
#extension GL_EXT_control_flow_attributes : require

// Resolve the sample count and spiral offsets when creating the pipeline.
layout(constant_id = 0) const uint quality = 1u;

layout(push_constant) uniform DrawConstants {
    float screenWidth;
    float screenHeight;
    float alphaRef;
    float fogStart;
    float fogEnd;
    float fogColorR;
    float fogColorG;
    float fogColorB;
    uint flags;
    float padding0;
    float padding1;
    float padding2;
    uvec4 actorRows[4];
} drawConstants;

layout(set = 0, binding = 0) uniform texture2D sceneTexture;
layout(set = 0, binding = 1) uniform texture2D depthTexture;
layout(set = 0, binding = 2) uniform sampler sceneSampler;

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 scene(vec2 uv) { return textureLod(sampler2D(sceneTexture, sceneSampler), uv, 0.0).rgb; }
float depthAt(vec2 uv) { return textureLod(sampler2D(depthTexture, sceneSampler), uv, 0.0).r; }

// Scene alpha is cleared to one. Depth-writing actor fragments mark zero.
// Sample with the same linear footprint as depth so partially covered taps
// cannot project a sprite silhouette onto nearby scenery.
bool mapSample(vec2 uv) { return textureLod(sampler2D(sceneTexture, sceneSampler), uv, 0.0).a >= 0.999; }

// Invert the client's projected depth (near 10, far 1500). Fixed raw
// depth differences otherwise represent a much larger gap when zoomed out.
float distanceAt(float depth) { return 15000.0 / (1500.0 - 1490.0 * depth); }

// World-only post processing. The Qt layer is composited afterwards.
float mapOcclusion(bool masked, float center, vec2 uv)
{
    float gap = center - distanceAt(depthAt(uv));
    if (gap <= 0.65 || gap >= 30.0) return 0.0;
    if (masked && !mapSample(uv)) return 0.0;
    return smoothstep(0.65, 2.8, gap) * (1.0 - smoothstep(8.0, 30.0, gap));
}

vec3 grade(vec3 c, vec2 uv, vec2 pixel)
{
    uint sharp = (drawConstants.flags >> 4) & 3u;
    uint bloom = (drawConstants.flags >> 6) & 3u;
    if (sharp != 0u) {
#ifdef QUAD_TAPS
        vec3 a, b, d, e;
        // Only the color-only pass guarantees 1:1, unshifted texels.
        // Share the vertical neighbor and preserve the original sum order.
        if (quality == 4u) {
            ivec2 p = ivec2(gl_FragCoord.xy);
            ivec2 last = ivec2(drawConstants.screenWidth, drawConstants.screenHeight) - 1;
            bool oddY = (gl_SubgroupInvocationID & 2u) != 0u;
            a = texelFetch(sampler2D(sceneTexture, sceneSampler), ivec2(min(p.x + 1, last.x), p.y), 0).rgb;
            b = texelFetch(sampler2D(sceneTexture, sceneSampler), ivec2(max(p.x - 1, 0), p.y), 0).rgb;
            vec3 acrossY = subgroupQuadSwapVertical(c);
            vec3 outsideY = texelFetch(sampler2D(sceneTexture, sceneSampler),
                ivec2(p.x, clamp(p.y + (oddY ? 1 : -1), 0, last.y)), 0).rgb;
            d = oddY ? outsideY : acrossY;
            e = oddY ? acrossY : outsideY;
        } else
        {
            a = scene(uv + vec2(pixel.x, 0));
            b = scene(uv - vec2(pixel.x, 0));
            d = scene(uv + vec2(0, pixel.y));
            e = scene(uv - vec2(0, pixel.y));
        }
#else
        vec3 a = scene(uv + vec2(pixel.x, 0)), b = scene(uv - vec2(pixel.x, 0));
        vec3 d = scene(uv + vec2(0, pixel.y)), e = scene(uv - vec2(0, pixel.y));
#endif
        vec3 lo = min(c, min(min(a,b), min(d,e)));
        vec3 hi = max(c, max(max(a,b), max(d,e)));
        float weight = 1.0 - smoothstep(0.10, 0.65, luma(hi-lo));
        vec3 detail = c - (a+b+d+e)*0.25;
        c = clamp(c + detail * (float(sharp) * 0.38 * weight), lo-0.015, hi+0.015);
    }
    if (quality != 4u && bloom != 0u) {
        vec3 glow = vec3(0);
        const vec2 ring[8] = vec2[8](vec2(1,0),vec2(-1,0),vec2(0,1),vec2(0,-1),
            vec2(.707,.707),vec2(-.707,.707),vec2(-.707,-.707),vec2(.707,-.707));
        for (int i=0; i<8; ++i) {
            vec2 delta = ring[i] * pixel * max(1.0, drawConstants.screenHeight / 540.0);
            vec3 nearTap = scene(uv + delta);
            vec3 farTap = scene(uv + delta * 2.5);
            glow += nearTap * smoothstep(.76,1.0,luma(nearTap))
                  + farTap * smoothstep(.76,1.0,luma(farTap)) * 0.5;
        }
        c += (1.0 - c) * glow * (float(bloom) * 0.016);
    }
    if (drawConstants.padding2 > 0.0) {
        float chroma = max(c.r,max(c.g,c.b)) - min(c.r,min(c.g,c.b));
        c += (c - vec3(luma(c))) * (1.0 - chroma) * drawConstants.padding2;
    }
    if (drawConstants.padding1 != 1.0) c = (c-0.5)*drawConstants.padding1+0.5;
    c = clamp(c,0.0,1.0);
    if (drawConstants.padding0 != 1.0) c = pow(c,vec3(drawConstants.padding0));
    return c;
}

vec4 applyOcclusion(vec4 color, vec2 uv, vec2 pixel, float centerDepth, bool masked)
{
    if (quality != 1u) {
        int count = quality == 0u ? 8 : quality == 2u ? 16 : 32;
        float center = distanceAt(centerDepth);
        float sum = 0.0;
        float weight = 0.0;
        // A depth-weighted spiral softens contacts without spreading
        // foreground silhouettes onto distant scenery.
        vec2 dir = vec2(1,0);
        [[unroll]] for (int i = 0; i < count; ++i) {
            float radius = 1.0 + 5.0 * sqrt((float(i)+0.5)/float(count));
            vec2 offset = dir * pixel * radius * drawConstants.fogColorB;
            sum += mapOcclusion(masked, center, uv + offset);
            weight += 1.0;
            // Smooth across nearby receivers only. Skip the cross-edge
            // contribution when the adjacent pixel belongs to another surface.
            if (quality >= 2u && i < 4) {
                vec2 adjacent = uv + dir * pixel;
                float z = distanceAt(depthAt(adjacent));
                float bilateral = 1.0 - smoothstep(0.2, 1.5, abs(center - z));
                if (bilateral > 0.0 && (!masked || mapSample(adjacent))) {
                    sum += bilateral * mapOcclusion(masked, z, adjacent + offset);
                    weight += bilateral;
                }
            }

            dir = mat2(-0.737369,0.67549,-0.67549,-0.737369) * dir;
        }
        color.rgb *= 1.0 - 0.48 * drawConstants.fogColorG * sum / weight;
        return color;
    }
    // Classic retains the original sample positions, depth bias and weights.
    const vec2 directions[12] = vec2[12](
        vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0),
        vec2(0.7071, 0.7071), vec2(-0.7071, 0.7071), vec2(0.7071, -0.7071), vec2(-0.7071, -0.7071),
        vec2(0.9239, 0.3827), vec2(-0.9239, -0.3827), vec2(0.3827, -0.9239), vec2(-0.3827, 0.9239));

    float bias = 0.001 + centerDepth * 0.003;
    float occlusion = 0.0;
    for (int index = 0; index < 12; ++index) {
        float radius = (index < 8) ? 3.0 : 6.0;
        vec2 sampleUv = uv + directions[index] * pixel * radius;
        if (depthAt(sampleUv) + bias < centerDepth && (!masked || mapSample(sampleUv)))
            occlusion += 1.0;
    }

    float ao = 1.0 - min(0.48, occlusion * 0.04) * drawConstants.fogColorG;
    return vec4(color.rgb * ao, color.a);
}

void main()
{
    // Specialization 4 keeps the color-only path free of depth, actor
    // masking and status effects. Bloom uses the general path.
    if (quality == 4u) {
#ifdef QUAD_TAPS
        ivec2 p = ivec2(gl_FragCoord.xy);
        // A helper invocation below an odd-height image can supply the last row.
        p.y = min(p.y, int(drawConstants.screenHeight) - 1);
        vec4 c = texelFetch(sampler2D(sceneTexture, sceneSampler), p, 0);
#else
        vec4 c = texelFetch(sampler2D(sceneTexture, sceneSampler), ivec2(gl_FragCoord.xy), 0);
#endif
        vec2 pixel = 1.0 / vec2(drawConstants.screenWidth, drawConstants.screenHeight);
        outColor = vec4(grade(c.rgb, inUv, pixel), c.a);
        return;
    }
    vec2 uv = inUv;
    if ((drawConstants.flags & 2u) != 0u) {
        // Reference confusion shifts each row by 1% of the screen width.
        // Normalize the 480-line waveform so render scale does not change it.
        uv.x = clamp(uv.x + 0.01 * sin(drawConstants.alphaRef + uv.y * 480.0 * 0.034906585), 0.0, 1.0);
    }
    vec4 color = texture(sampler2D(sceneTexture, sceneSampler), uv);
    vec2 pixel = vec2(
        1.0 / max(drawConstants.screenWidth, 1.0),
        1.0 / max(drawConstants.screenHeight, 1.0));
    if ((drawConstants.flags & 8u) != 0u) color.rgb = grade(color.rgb, uv, pixel);
    if ((drawConstants.flags & 4u) != 0u) {
        vec2 delta = (inUv - vec2(drawConstants.fogStart, drawConstants.fogEnd))
            * vec2(drawConstants.screenWidth, drawConstants.screenHeight);
        float radius = max(drawConstants.fogColorR, 1.0);
        // Preserve the clear center and extend visibility with a broad fade.
        color.rgb *= 1.0 - smoothstep(radius * 0.75, radius * 2.0, length(delta));
    }
    if ((drawConstants.flags & 1u) == 0u) {
        outColor = color;
        return;
    }
    bool actor = color.a < 0.999;
    // SMAA consumes the mask and restores opaque alpha at resolve.
    if ((drawConstants.flags & 0x100u) == 0u) color.a = 1.0;
    if (actor) {
        outColor = color;
        return;
    }
    float centerDepth = depthAt(uv);
    if (centerDepth >= 0.9999) {
        outColor = color;
        return;
    }

    // Use the distorted scene coordinates, including when confusion waves
    // are active. Outside expanded actor bounds every alpha tap is one.
    uvec2 tile = min(uvec2(uv * vec2(32, 16)), uvec2(31, 15));
    uint row = drawConstants.actorRows[tile.y / 4u][tile.y % 4u];
    bool masked = (row & (1u << tile.x)) != 0u;
    if (masked)
        outColor = applyOcclusion(color, uv, pixel, centerDepth, true);
    else
        outColor = applyOcclusion(color, uv, pixel, centerDepth, false);
}

[[vk::constant_id(0)]] const uint resolveMode = 0;

struct DrawConstants
{
    float screenWidth;
    float screenHeight;
    float zoomDetail; // ModernDrawConstants::alphaRef in the edge pass
};

[[vk::push_constant]] ConstantBuffer<DrawConstants> g_drawConstants;
[[vk::binding(0, 0)]] Texture2D g_texture0 : register(t0);
[[vk::binding(1, 0)]] Texture2D g_texture1 : register(t1);
[[vk::binding(2, 0)]] SamplerState g_sampler0 : register(s0);

struct VSOutputPost {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutputPost VSMainPost(uint vertexId : SV_VertexID)
{
    VSOutputPost output;
    float2 clipPos;
    clipPos.x = (vertexId == 2u) ? 3.0f : -1.0f;
    clipPos.y = (vertexId == 1u) ? 3.0f : -1.0f;
    output.pos = float4(clipPos, 0.0f, 1.0f);
    output.uv = float2((clipPos.x + 1.0f) * 0.5f, (clipPos.y + 1.0f) * 0.5f);
    return output;
}

float ComputeSmaaColorDelta(float3 a, float3 b)
{
    const float3 delta = abs(a - b);
    return max(delta.r, max(delta.g, delta.b));
}

float4 PSMainSMAAEdge(VSOutputPost input) : SV_Target
{
    // Edges and the scene always share a pixel grid, including at 150%.
    // Fetch exact texels and replicate the sampler's clamp at the border.
    const int2 p = int2(input.pos.xy);
    const int2 last = int2(g_drawConstants.screenWidth, g_drawConstants.screenHeight) - 1;
#ifdef QUAD_TAPS
    // Fetch the center and the two neighbors outside our 2x2 quad.
    // Share exact RGBA values (including sprite coverage) for the other two.
    // Clamp helper lanes too, for odd-sized targets. Determine the quad's
    // orientation from its fragments rather than assuming an even origin.
    const float4 centerSample = g_texture0.Load(int3(clamp(p, 0, last), 0));
    const bool oddX = QuadReadAcrossX(input.pos.x) < input.pos.x;
    const bool oddY = QuadReadAcrossY(input.pos.y) < input.pos.y;
    const float4 acrossX = QuadReadAcrossX(centerSample);
    const float4 acrossY = QuadReadAcrossY(centerSample);
    const float4 outsideX = g_texture0.Load(int3(clamp(p.x + (oddX ? 1 : -1), 0, last.x), p.y, 0));
    const float4 outsideY = g_texture0.Load(int3(p.x, clamp(p.y + (oddY ? 1 : -1), 0, last.y), 0));
    const float4 leftSample = oddX ? acrossX : outsideX;
    const float4 rightSample = oddX ? outsideX : acrossX;
    const float4 topSample = oddY ? acrossY : outsideY;
    const float4 bottomSample = oddY ? outsideY : acrossY;
#else
    const float4 centerSample = g_texture0.Load(int3(p, 0));
    const float4 leftSample = g_texture0.Load(int3(max(p.x - 1, 0), p.y, 0));
    const float4 topSample = g_texture0.Load(int3(p.x, max(p.y - 1, 0), 0));
    const float4 rightSample = g_texture0.Load(int3(min(p.x + 1, last.x), p.y, 0));
    const float4 bottomSample = g_texture0.Load(int3(p.x, min(p.y + 1, last.y), 0));

#endif
    // Luma is a weighted average of RGB with positive weights summing to
    // one. Its absolute delta cannot exceed the largest channel delta.
    const float topDelta = ComputeSmaaColorDelta(centerSample.rgb, topSample.rgb);
    const float bottomDelta = ComputeSmaaColorDelta(centerSample.rgb, bottomSample.rgb);
    const float leftDelta = ComputeSmaaColorDelta(centerSample.rgb, leftSample.rgb);
    const float rightDelta = ComputeSmaaColorDelta(centerSample.rgb, rightSample.rgb);

    // Soft ramp so a distant edge fades in instead of popping on and off.
    const float edgeFloor = 0.012f;
    const float edgeCeil = 0.045f;
    // A one-sided transition is a likely silhouette. Similar differences
    // on both sides often belong to fine texture or a narrow line. Reduce
    // blending there as the map shrinks, without a hard edge cutoff.
    const float2 positive = float2(bottomDelta, rightDelta);
    const float2 negative = float2(topDelta, leftDelta);
    const float2 peak = max(positive, negative);
    const float2 opposite = min(positive, negative);
    const float2 fine = smoothstep(0.25f * peak + 0.001f, 0.85f * peak + 0.002f, opposite);
    // Scene alpha is zero on visible actors. Reuse the five color taps:
    // keep the normal edge filter across a silhouette, but reduce blending
    // inside sprites as fine lines shrink toward a single output pixel.
    const float mapCoverage = max(centerSample.a,
        max(max(topSample.a, bottomSample.a), max(leftSample.a, rightSample.a)));
    const float interior = 1.0f - mapCoverage;
    const float protect = interior * lerp(0.72f, 0.82f, g_drawConstants.zoomDetail);
    const float2 strength = (1.0f - protect) * smoothstep(edgeFloor, edgeCeil, peak)
        * (1.0f - 0.42f * g_drawConstants.zoomDetail * fine);
    const float towardTop = step(bottomDelta, topDelta);
    const float towardLeft = step(rightDelta, leftDelta);

    return float4(strength, towardTop, towardLeft);
}

float4 ComputeWeights(Texture2D edges, VSOutputPost input)
{
    const float2 invResolution = float2(
        1.0f / max(g_drawConstants.screenWidth, 1.0f),
        1.0f / max(g_drawConstants.screenHeight, 1.0f));

    // This pass always runs on the edge grid, even with supersampling.
    const float4 edgeCenter = edges.Load(int3(input.pos.xy, 0));
    const float horizontalEdge = edgeCenter.r;
    const float verticalEdge = edgeCenter.g;
    const float edgeStrength = max(horizontalEdge, verticalEdge);
    if (edgeStrength < 0.02f) {
        return float4(0.5f, 0.5f, 0.0f, 0.0f);
    }

    // One blend direction for the whole edge. Mixing both axes is what turned
    // a straight line into a row of triangles.
    const bool diagonal = horizontalEdge > 0.08f && verticalEdge > 0.08f
        && horizontalEdge < verticalEdge * 1.45f
        && verticalEdge < horizontalEdge * 1.45f;
    const bool horizontal = horizontalEdge >= verticalEdge;
    const float2 signs = float2(edgeCenter.a > 0.5f ? -0.5f : 0.5f, edgeCenter.b > 0.5f ? -0.5f : 0.5f);
    const float2 offset = diagonal ? signs : (horizontal ? float2(0, signs.y) : float2(signs.x, 0));
    // Select the sampling axis first so adjacent pixels can share the same two
    // texture instructions even when their edges point in different directions.
    const float2 axis = diagonal ? signs : (horizontal ? float2(1, 0) : float2(0, 1));
    const float2 delta = axis * invResolution;
    const float2 back = edges.SampleLevel(g_sampler0, input.uv - delta, 0).rg;
    const float2 forward = edges.SampleLevel(g_sampler0, input.uv + delta, 0).rg;
    const float2 pair = max(back, forward);
    const float continued = diagonal ? max(pair.r, pair.g) : (horizontal ? pair.r : pair.g);

    const float amount = edgeStrength * lerp(0.55f, 0.90f, saturate(continued));
    // The weight target is 8-bit unsigned, so pack the signed half-texel offset into 0..1.
    const float2 encodedOffset = offset * 0.5f + 0.5f;
    return float4(encodedOffset, 0.0f, amount);
}

float4 PSMainSMAABlendWeight(VSOutputPost input) : SV_Target
{
    return ComputeWeights(g_texture0, input);
}

float4 WeightAt(int2 p, float2 invResolution)
{
    VSOutputPost samplePoint;
    samplePoint.pos = float4(p, 0, 1);
    samplePoint.uv = (float2(p) + 0.5f) * invResolution;
    return round(ComputeWeights(g_texture1, samplePoint) * 255.0f) * (1.0f / 255.0f);
}

float4 PSMainSMAANeighborhood(VSOutputPost input) : SV_Target
{
    const float2 invResolution = float2(
        1.0f / max(g_drawConstants.screenWidth, 1.0f),
        1.0f / max(g_drawConstants.screenHeight, 1.0f));

    const float4 centerSample = resolveMode == 1u
        ? g_texture0.Load(int3(input.pos.xy, 0))
        : g_texture0.Sample(g_sampler0, input.uv);
    // At 1:1 each output pixel uses exactly one weight. Preserve the
    // intermediate UNORM8 rounding even when its render target is skipped.
    float4 weights;
    if (resolveMode == 1u)
        weights = round(ComputeWeights(g_texture1, input) * 255.0f) * (1.0f / 255.0f);
    else if (resolveMode == 2u) {
        // Recreate the four UNORM8 texels the linear sampler would use.
        // Computing one weight at the output UV would shift thin edges.
        const float2 texel = input.uv * float2(g_drawConstants.screenWidth, g_drawConstants.screenHeight) - 0.5f;
        const int2 p = int2(floor(texel));
        // Match the eight fractional bits of the GTX 850M linear sampler.
        const float2 f = round(frac(texel) * 256.0f) / 256.0f;
        const int2 last = int2(g_drawConstants.screenWidth, g_drawConstants.screenHeight) - 1;
        const int2 a = clamp(p, 0, last);
        const int2 b = clamp(p + 1, 0, last);
        weights = lerp(lerp(WeightAt(a, invResolution), WeightAt(int2(b.x, a.y), invResolution), f.x),
                       lerp(WeightAt(int2(a.x, b.y), invResolution), WeightAt(b, invResolution), f.x), f.y);
    } else
        weights = g_texture1.Sample(g_sampler0, input.uv);
    if (weights.a < 0.02f) {
        return float4(centerSample.rgb, 1.0f);
    }

    const float2 offset = weights.xy * 2.0f - 1.0f;
    const float3 otherSample = g_texture0.SampleLevel(g_sampler0, input.uv + offset * invResolution, 0).rgb;
    return float4(lerp(centerSample.rgb, otherSample, saturate(weights.a)), 1.0f);
}

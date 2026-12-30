struct Quad {
    @location(0) top_left: vec2<f32>,
    @location(1) bottom_right: vec2<f32>,
    @location(2) texels: vec4<u32>,
    @location(3) color: vec4<f32>,
}

struct Corner {
    @builtin(position) position: vec4<f32>,
    // Where this is on the page, in texels.
    @location(0) texel: vec2<f32>,
    @location(1) @interpolate(flat, either) first: vec2<u32>,
    @location(2) @interpolate(flat, either) last: vec2<u32>,
    @location(3) @interpolate(flat, either) color: vec4<f32>,
}

@group(0) @binding(0) var page: texture_2d<f32>;

@vertex
fn vertex(quad: Quad, @builtin(vertex_index) index: u32) -> Corner {
    let is_right_or_bottom = vec2<bool>((index & 1u) != 0u, (index & 2u) != 0u);
    let position = select(quad.top_left, quad.bottom_right, is_right_or_bottom);
    let start = quad.texels.xy;
    let end = start + quad.texels.zw;
    let texel = vec2<f32>(select(start, end, is_right_or_bottom));
    return Corner(vec4<f32>(position, 0.0, 1.0), texel, start, end - 1u, quad.color);
}

@fragment
fn fragment(corner: Corner) -> @location(0) vec4<f32> {
    // Pixels can lie exactly between two texels. This small offset makes sure that GPUs with
    // different rounding errors pick the same one.
    let texel = vec2<u32>(corner.texel + 1.0 / 256.0);
    // Other sprites are right next to this one, so never read outside of it.
    return textureLoad(page, clamp(texel, corner.first, corner.last), 0) * corner.color;
}

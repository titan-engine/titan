struct Rect {
    @location(0) top_left: vec2<f32>,
    @location(1) bottom_right: vec2<f32>,
    @location(2) color: vec4<f32>,
}

struct Corner {
    @builtin(position) position: vec4<f32>,
    @location(0) @interpolate(flat) color: vec4<f32>,
}

@vertex
fn vertex(rect: Rect, @builtin(vertex_index) index: u32) -> Corner {
    let is_right_or_bottom = vec2<bool>((index & 1u) != 0u, (index & 2u) != 0u);
    let position = select(rect.top_left, rect.bottom_right, is_right_or_bottom);
    return Corner(vec4<f32>(position, 0.0, 1.0), rect.color);
}

@fragment
fn fragment(corner: Corner) -> @location(0) vec4<f32> {
    return corner.color;
}

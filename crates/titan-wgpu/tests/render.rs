//! Compares what the GPU renders with the software-rendered [`Frame`].

use std::env;

use pollster::block_on;
use titan_core::{Canvas, Color, Frame, Viewport, math::Vec2};
use titan_wgpu::{
    Renderer,
    wgpu::{
        BufferDescriptor, BufferUsages, CommandEncoderDescriptor, Device, DeviceDescriptor,
        Extent3d, Instance, InstanceDescriptor, Limits, MapMode, PollType, Queue,
        RequestAdapterOptions, TexelCopyBufferInfo, TexelCopyBufferLayout, TextureDescriptor,
        TextureDimension, TextureFormat, TextureUsages, TextureViewDescriptor,
    },
};

const FORMAT: TextureFormat = TextureFormat::Rgba8Unorm;

/// Returns a GPU to test with, or `None` if there is none.
///
/// If `TITAN_REQUIRE_GPU` is set, as in CI, a missing GPU is an error instead. Variables such
/// as `WGPU_BACKEND=vulkan` select what to test.
fn gpu() -> Option<(Device, Queue)> {
    let instance = Instance::new(InstanceDescriptor::new_without_display_handle_from_env());
    let adapter = block_on(instance.request_adapter(&RequestAdapterOptions::default()));
    let adapter = match adapter {
        Ok(adapter) => adapter,
        Err(error) if env::var_os("TITAN_REQUIRE_GPU").is_some() => panic!("no GPU: {error}"),
        Err(error) => {
            eprintln!("skipping the test, because there is no GPU: {error}");
            return None;
        }
    };
    eprintln!("testing with {:?}", adapter.get_info());
    let device = block_on(adapter.request_device(&DeviceDescriptor {
        // The least that is available everywhere, including browsers without WebGPU.
        required_limits: Limits::downlevel_webgl2_defaults(),
        ..DeviceDescriptor::default()
    }));
    Some(device.expect("the GPU should be usable"))
}

/// Renders to an image of the given size, and returns its `0x00RRGGBB` pixels.
fn render(
    (device, queue): (Device, Queue),
    resolution: (u32, u32),
    (width, height): (u32, u32),
    draw: impl FnOnce(&mut titan_wgpu::WgpuCanvas),
) -> Vec<u32> {
    let size = Extent3d {
        width,
        height,
        depth_or_array_layers: 1,
    };
    let texture = device.create_texture(&TextureDescriptor {
        label: None,
        size,
        mip_level_count: 1,
        sample_count: 1,
        dimension: TextureDimension::D2,
        format: FORMAT,
        usage: TextureUsages::RENDER_ATTACHMENT | TextureUsages::COPY_SRC,
        view_formats: &[],
        texture_binding_view_dimension: None,
    });
    let view = texture.create_view(&TextureViewDescriptor::default());
    Renderer::new(device.clone(), queue.clone(), FORMAT, resolution).render(
        &view,
        (width, height),
        draw,
    );

    // Rows in the buffer have to be aligned to 256 bytes.
    let bytes_per_row = (width * 4).next_multiple_of(256);
    let buffer = device.create_buffer(&BufferDescriptor {
        label: None,
        size: u64::from(bytes_per_row * height),
        usage: BufferUsages::COPY_DST | BufferUsages::MAP_READ,
        mapped_at_creation: false,
    });
    let mut encoder = device.create_command_encoder(&CommandEncoderDescriptor::default());
    encoder.copy_texture_to_buffer(
        texture.as_image_copy(),
        TexelCopyBufferInfo {
            buffer: &buffer,
            layout: TexelCopyBufferLayout {
                offset: 0,
                bytes_per_row: Some(bytes_per_row),
                rows_per_image: None,
            },
        },
        size,
    );
    queue.submit([encoder.finish()]);
    buffer.map_async(MapMode::Read, .., |result| result.unwrap());
    device.poll(PollType::wait_indefinitely()).unwrap();

    let bytes = buffer.get_mapped_range(..).unwrap();
    bytes
        .chunks(bytes_per_row as usize)
        .flat_map(|row| row[..width as usize * 4].chunks(4))
        .map(|pixel| u32::from_be_bytes([0, pixel[0], pixel[1], pixel[2]]))
        .collect()
}

/// Draws the same thing with a [`Frame`].
fn render_in_software((width, height): (u32, u32), draw: impl FnOnce(&mut Frame<'_>)) -> Vec<u32> {
    let mut pixels = vec![0; (width * height) as usize];
    draw(&mut Frame::new(&mut pixels, width, height));
    pixels
}

#[track_caller]
fn assert_same_image(actual: &[u32], expected: &[u32], width: u32) {
    assert_eq!(actual.len(), expected.len());
    let mut different = (0..actual.len()).filter(|&i| actual[i] != expected[i]);
    if let Some(i) = different.next() {
        panic!(
            "{} pixels differ, first at ({}, {}): {:06x} instead of {:06x}",
            different.count() + 1,
            i % width as usize,
            i / width as usize,
            actual[i],
            expected[i],
        );
    }
}

/// Draws many overlapping rectangles and some text.
///
/// The positions are multiples of `step`, which must be at least 1/256. GPUs aren't required
/// to be more precise than that.
fn draw_scene(canvas: &mut impl Canvas, step: f32) {
    let mut state = 1_u32;
    let mut random = |limit: f32| {
        // A linear congruential generator, whose high bits are the most random ones.
        state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        (state >> 16) as f32 / 65_536.0 * limit
    };
    canvas.clear(Color::rgb(24, 26, 38));
    for _ in 0..2000 {
        let mut vector = |start: f32, end: f32| {
            let mut next = || ((start + random(end - start)) / step).round() * step;
            Vec2::new(next(), next())
        };
        let (position, size) = (vector(-30.0, 330.0), vector(-2.0, 40.0));
        let mut channel = || random(256.0) as u8;
        let color = Color::rgb(channel(), channel(), channel());
        canvas.fill_rect(position, size, color);
    }
    let center = canvas.size() / 2.0;
    canvas.draw_text_centered(center, "The quick\nbrown fox!", 3, Color::WHITE);
}

#[test]
fn matches_the_software_renderer() {
    let Some(gpu) = gpu() else { return };
    let size = (320, 180);
    let actual = render(gpu, size, size, |canvas| draw_scene(canvas, 1.0 / 64.0));
    let expected = render_in_software(size, |frame| draw_scene(frame, 1.0 / 64.0));
    assert_same_image(&actual, &expected, 320);
}

#[test]
fn scales_with_bars_like_the_software_renderer() {
    let Some(gpu) = gpu() else { return };
    let (frame, screen) = ((320, 180), (1000, 700));
    let actual = render(gpu, frame, screen, |canvas| draw_scene(canvas, 1.0));

    let pixels = render_in_software(frame, |frame| draw_scene(frame, 1.0));
    let viewport = Viewport::fit(frame, screen);
    assert_eq!((viewport.x, viewport.y, viewport.width), (20, 80, 960));
    let expected: Vec<_> = (0..screen.0 * screen.1)
        .map(|i| {
            let x = (i % screen.0).checked_sub(viewport.x)? / 3;
            let y = (i / screen.0).checked_sub(viewport.y)? / 3;
            (x < frame.0 && y < frame.1).then(|| pixels[(y * frame.0 + x) as usize])
        })
        .map(|pixel| pixel.unwrap_or(0))
        .collect();
    assert_same_image(&actual, &expected, screen.0);
}

#[test]
fn uses_the_full_resolution_of_the_screen() {
    let Some(gpu) = gpu() else { return };
    let actual = render(gpu, (4, 1), (16, 4), |canvas| {
        canvas.fill_rect(Vec2::new(1.25, 0.0), Vec2::new(1.0, 1.0), Color::WHITE);
    });
    let row = [0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0].map(|lit| lit * 0xFF_FF_FF);
    assert_same_image(&actual, &row.repeat(4), 16);
}

#[test]
fn draws_nothing_without_a_visible_canvas() {
    let Some(gpu) = gpu() else { return };
    let actual = render(gpu.clone(), (4, 4), (2, 2), |_| {});
    assert_eq!(actual, [0; 4]);
    let actual = render(gpu, (0, 0), (2, 2), |canvas| canvas.clear(Color::WHITE));
    assert_eq!(actual, [0; 4]);
}

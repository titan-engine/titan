use titan_core::{Audio, Draw, Frame, Game, Runner, Viewport};
use wasm_bindgen::{Clamped, JsCast, JsValue};
use web_sys::{CanvasRenderingContext2d, ImageData, Window};

use crate::{Renderer, WebClock, page::Canvas};

/// Draws games on the CPU.
///
/// The canvas has the size of the game's frame, and the browser scales it.
pub struct Software {
    canvas: Canvas,
    context: CanvasRenderingContext2d,
    size: (u32, u32),
    pixels: Vec<u32>,
    /// The same pixels in the format that browsers use.
    rgba: Vec<u8>,
}

impl Software {
    pub fn new(window: &Window, (width, height): (u32, u32)) -> Result<Self, JsValue> {
        let canvas = Canvas::new(window)?;
        canvas.element().set_width(width);
        canvas.element().set_height(height);
        canvas
            .element()
            .style()
            .set_property("image-rendering", "pixelated")?;
        let context = canvas
            .element()
            .get_context("2d")?
            .ok_or("the canvas has no 2d context")?
            .dyn_into()?;
        let pixel_count = width as usize * height as usize;
        Ok(Self {
            canvas,
            context,
            size: (width, height),
            pixels: vec![0; pixel_count],
            rgba: vec![0; pixel_count * 4],
        })
    }
}

impl<G> Renderer<G> for Software
where
    G: Game + for<'a> Draw<Frame<'a>>,
{
    fn render(
        &mut self,
        runner: &mut Runner<G, WebClock>,
        audio: &mut dyn Audio,
    ) -> Result<(), JsValue> {
        let page = self.canvas.page_size()?;
        self.canvas.place(Viewport::fit(self.size, page))?;

        let (width, height) = self.size;
        runner.update(audio);
        runner.draw(&mut Frame::new(&mut self.pixels, width, height));
        for (rgba, pixel) in self.rgba.as_chunks_mut().0.iter_mut().zip(&self.pixels) {
            let [_, r, g, b] = pixel.to_be_bytes();
            *rgba = [r, g, b, 255];
        }
        let image =
            ImageData::new_with_u8_clamped_array_and_sh(Clamped(&self.rgba), width, height)?;
        self.context.put_image_data(&image, 0.0, 0.0)
    }
}

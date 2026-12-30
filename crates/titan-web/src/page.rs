use titan_core::Viewport;
use wasm_bindgen::{JsCast, JsValue};
use web_sys::{HtmlCanvasElement, Window};

/// A canvas on the page, which is removed again when this is dropped.
pub struct Canvas {
    window: Window,
    element: HtmlCanvasElement,
    /// Where the canvas is on the page, and the pixel ratio used for that.
    placement: Option<(Viewport, f64)>,
}

impl Canvas {
    pub fn new(window: &Window) -> Result<Self, JsValue> {
        let document = window.document().ok_or("there is no document")?;
        let element: HtmlCanvasElement = document.create_element("canvas")?.dyn_into()?;
        element.style().set_property("position", "fixed")?;
        document
            .body()
            .ok_or("the page has no body")?
            .append_child(&element)?;
        Ok(Self {
            window: window.clone(),
            element,
            placement: None,
        })
    }

    pub fn element(&self) -> &HtmlCanvasElement {
        &self.element
    }

    /// The size of the visible part of the page, in physical pixels.
    pub fn page_size(&self) -> Result<(u32, u32), JsValue> {
        // The page is measured in CSS pixels, which can each cover several physical ones.
        let ratio = self.window.device_pixel_ratio();
        let physical = |length: JsValue| (length.as_f64().unwrap_or(0.0) * ratio).round() as u32;
        Ok((
            physical(self.window.inner_width()?),
            physical(self.window.inner_height()?),
        ))
    }

    /// Moves and scales the canvas, if that is necessary.
    pub fn place(&mut self, viewport: Viewport) -> Result<(), JsValue> {
        let ratio = self.window.device_pixel_ratio();
        if self.placement == Some((viewport, ratio)) {
            return Ok(());
        }
        self.placement = Some((viewport, ratio));

        let style = self.element.style();
        for (property, length) in [
            ("left", viewport.x),
            ("top", viewport.y),
            ("width", viewport.width),
            ("height", viewport.height),
        ] {
            style.set_property(property, &format!("{}px", f64::from(length) / ratio))?;
        }
        Ok(())
    }
}

impl Drop for Canvas {
    fn drop(&mut self) {
        self.element.remove();
    }
}

use std::{
    cell::{Cell, RefCell},
    error::Error,
    rc::Rc,
};

use titan_core::{Audio, Draw, Game, Runner, Viewport};
use titan_wgpu::{
    Lost, Screen, WgpuCanvas,
    wgpu::{InstanceDescriptor, SurfaceTarget, util::new_instance_with_webgpu_detection},
};
use wasm_bindgen::{JsCast, JsValue, prelude::Closure};
use wasm_bindgen_futures::spawn_local;
use web_sys::{Window, console};

use crate::{Renderer, WebClock, page::Canvas};

/// Draws games on the GPU, with WebGPU or, if that feature is enabled, WebGL.
///
/// The canvas covers the whole page, so that games can use all of its pixels.
pub struct Gpu {
    window: Window,
    resolution: (u32, u32),
    /// This is `None` while a lost connection is being replaced.
    connection: Rc<RefCell<Option<Connection>>>,
}

struct Connection {
    screen: Screen,
    canvas: Canvas,
    /// The browser reports this on the canvas, and `wgpu` doesn't notice it.
    is_webgl_lost: Rc<Cell<bool>>,
    _on_webgl_lost: Closure<dyn FnMut()>,
}

impl Gpu {
    /// Returns an error if there is no usable GPU.
    pub async fn new(window: Window, resolution: (u32, u32)) -> Result<Self, Box<dyn Error>> {
        let connection = Connection::new(&window, resolution).await?;
        Ok(Self {
            window,
            resolution,
            connection: Rc::new(RefCell::new(Some(connection))),
        })
    }

    /// Replaces the connection as soon as possible. Until then, nothing is shown.
    fn reconnect(&self) {
        // The canvas can't be used again either, so remove both.
        self.connection.take();
        let (window, resolution) = (self.window.clone(), self.resolution);
        let connection = self.connection.clone();
        spawn_local(async move {
            match Connection::new(&window, resolution).await {
                Ok(new) => *connection.borrow_mut() = Some(new),
                Err(error) => console::error_1(&error.to_string().into()),
            }
        });
    }
}

impl Connection {
    async fn new(window: &Window, resolution: (u32, u32)) -> Result<Self, Box<dyn Error>> {
        let describe = |error| format!("{error:?}");
        let canvas = Canvas::new(window).map_err(describe)?;
        let is_webgl_lost = Rc::new(Cell::new(false));
        let on_webgl_lost = Closure::<dyn FnMut()>::new({
            let is_webgl_lost = is_webgl_lost.clone();
            move || is_webgl_lost.set(true)
        });
        canvas
            .element()
            .add_event_listener_with_callback(
                "webglcontextlost",
                on_webgl_lost.as_ref().unchecked_ref(),
            )
            .map_err(describe)?;

        let instance =
            new_instance_with_webgpu_detection(InstanceDescriptor::new_without_display_handle())
                .await;
        let screen = Screen::new(&instance, surface_target(&canvas), resolution).await?;
        Ok(Self {
            screen,
            canvas,
            is_webgl_lost,
            _on_webgl_lost: on_webgl_lost,
        })
    }
}

#[cfg(target_family = "wasm")]
fn surface_target(canvas: &Canvas) -> SurfaceTarget<'static> {
    SurfaceTarget::Canvas(canvas.element().clone())
}

/// Only exists so that this crate can be checked together with all others, because `wgpu`
/// doesn't support canvases here.
#[cfg(not(target_family = "wasm"))]
fn surface_target(_: &Canvas) -> SurfaceTarget<'static> {
    unreachable!("browsers only run WebAssembly")
}

impl<G> Renderer<G> for Gpu
where
    G: Game + Draw<WgpuCanvas>,
{
    fn render(
        &mut self,
        runner: &mut Runner<G, WebClock>,
        audio: &mut dyn Audio,
    ) -> Result<(), JsValue> {
        runner.update(audio);
        let mut connection = self.connection.borrow_mut();
        let Some(Connection {
            screen,
            canvas,
            is_webgl_lost,
            ..
        }) = &mut *connection
        else {
            return Ok(());
        };

        let (width, height) = canvas.page_size()?;
        canvas.place(Viewport {
            x: 0,
            y: 0,
            width,
            height,
        })?;
        let next = if is_webgl_lost.get() {
            Err(Lost)
        } else {
            screen.next_frame((width, height))
        };
        match next {
            Ok(Some(frame)) => screen.show(frame, |canvas| runner.draw(canvas)),
            Ok(None) => {}
            Err(Lost) => {
                drop(connection);
                self.reconnect();
            }
        }
        Ok(())
    }
}

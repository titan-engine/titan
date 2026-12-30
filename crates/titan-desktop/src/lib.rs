//! Desktop backend for the Titan game engine, for Linux, macOS and Windows.
//!
//! [`run`] opens a window and runs a game in it.

mod keyboard;

use std::{
    error::Error,
    num::NonZeroU32,
    rc::Rc,
    time::{Duration, Instant},
};

use softbuffer::{Context, Surface};
use titan_core::{Draw, Frame, Game, Runner};
use titan_std::StdClock;
use winit::{
    application::ApplicationHandler,
    event::{ElementState, KeyEvent, WindowEvent},
    event_loop::{ActiveEventLoop, ControlFlow, EventLoop, OwnedDisplayHandle},
    raw_window_handle::{HasWindowHandle, RawWindowHandle},
    window::{Window, WindowId},
};

/// Opens a window and runs `game` until the window is closed.
///
/// The game is updated and drawn once per screen refresh. Its [`Frame`] is as large as the
/// window in physical pixels, and can change size at any time.
///
/// This must be called on the main thread, and only once per program.
///
/// # Errors
///
/// Returns an error if the window can't be created or drawn to.
pub fn run<G>(title: &str, game: G) -> Result<(), Box<dyn Error>>
where
    G: Game + for<'a> Draw<Frame<'a>>,
{
    let event_loop = EventLoop::new()?;
    let mut app = App {
        title,
        context: Context::new(event_loop.owned_display_handle())?,
        runner: Runner::new(game, StdClock::new()),
        view: None,
        result: Ok(()),
    };
    event_loop.run_app(&mut app)?;
    app.result
}

struct App<'a, G> {
    title: &'a str,
    context: Context<OwnedDisplayHandle>,
    runner: Runner<G, StdClock>,
    /// Created once the event loop is running.
    view: Option<View>,
    /// Why the event loop was stopped.
    result: Result<(), Box<dyn Error>>,
}

impl<G> App<'_, G> {
    /// Stops the event loop if `result` is an error, so that [`run`] can return it.
    fn check(&mut self, event_loop: &ActiveEventLoop, result: Result<(), Box<dyn Error>>) {
        if result.is_err() {
            self.result = result;
            event_loop.exit();
        }
    }
}

impl<G> ApplicationHandler for App<'_, G>
where
    G: Game + for<'a> Draw<Frame<'a>>,
{
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.view.is_none() {
            let result =
                View::new(event_loop, &self.context, self.title).map(|view| self.view = Some(view));
            self.check(event_loop, result);
        }
    }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _: WindowId, event: WindowEvent) {
        match event {
            WindowEvent::CloseRequested => event_loop.exit(),
            WindowEvent::KeyboardInput {
                event:
                    KeyEvent {
                        physical_key,
                        state,
                        ..
                    },
                is_synthetic,
                ..
            } => {
                let Some(key) = keyboard::convert(physical_key) else {
                    return;
                };
                match state {
                    // Synthetic presses are for keys that were already held when the window
                    // got focus, such as Tab after switching windows.
                    ElementState::Pressed if is_synthetic => {}
                    ElementState::Pressed => self.runner.input_mut().press(key),
                    ElementState::Released => self.runner.input_mut().release(key),
                }
            }
            WindowEvent::Focused(false) => self.runner.input_mut().release_all(),
            WindowEvent::RedrawRequested => {
                if let Some(view) = &mut self.view {
                    view.schedule_next_frame();
                    self.runner.update();
                    let result = view.present(|frame| self.runner.draw(frame));
                    self.check(event_loop, result);
                }
            }
            _ => {}
        }
    }

    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        if let Some(view) = &mut self.view {
            event_loop.set_control_flow(view.request_due_frame());
        }
    }
}

/// A window and the pixels shown in it.
struct View {
    window: Rc<Window>,
    surface: Surface<OwnedDisplayHandle, Rc<Window>>,
    /// When to request the next frame, if that hasn't happened yet.
    next_frame: Option<Instant>,
}

impl View {
    fn new(
        event_loop: &ActiveEventLoop,
        context: &Context<OwnedDisplayHandle>,
        title: &str,
    ) -> Result<Self, Box<dyn Error>> {
        let attributes = Window::default_attributes().with_title(title);
        let window = Rc::new(event_loop.create_window(attributes)?);
        let surface = Surface::new(context, window.clone())?;
        window.request_redraw();
        Ok(Self {
            window,
            surface,
            next_frame: None,
        })
    }

    /// Plans the frame after the one that is starting now.
    fn schedule_next_frame(&mut self) {
        self.next_frame = Some(Instant::now() + self.frame_interval());
    }

    /// Requests the next frame if it's due, and returns how long to wait for events.
    fn request_due_frame(&mut self) -> ControlFlow {
        match self.next_frame {
            Some(time) if time > Instant::now() => ControlFlow::WaitUntil(time),
            Some(_) => {
                self.next_frame = None;
                self.window.request_redraw();
                ControlFlow::Wait
            }
            None => ControlFlow::Wait,
        }
    }

    /// The minimum time between the starts of two frames.
    fn frame_interval(&self) -> Duration {
        // On Wayland, winit already holds back redraws until the compositor wants a new
        // frame. A timer on top of that would only make some frames miss their slot.
        if let Ok(handle) = self.window.window_handle()
            && let RawWindowHandle::Wayland(_) = handle.as_raw()
        {
            return Duration::ZERO;
        }
        // Elsewhere nothing limits the frame rate, so match the monitor.
        let millihertz = self
            .window
            .current_monitor()
            .and_then(|monitor| monitor.refresh_rate_millihertz())
            .filter(|&rate| rate > 0)
            .unwrap_or(60_000);
        Duration::from_secs(1000) / millihertz
    }

    /// Shows what `draw` puts in the frame.
    fn present(&mut self, draw: impl FnOnce(&mut Frame<'_>)) -> Result<(), Box<dyn Error>> {
        let size = self.window.inner_size();
        let (Some(width), Some(height)) =
            (NonZeroU32::new(size.width), NonZeroU32::new(size.height))
        else {
            // There's nothing to draw to, for example because the window is minimized.
            return Ok(());
        };

        self.surface.resize(width, height)?;
        let mut buffer = self.surface.buffer_mut()?;
        draw(&mut Frame::new(&mut buffer, size.width, size.height));
        self.window.pre_present_notify();
        buffer.present()?;
        Ok(())
    }
}

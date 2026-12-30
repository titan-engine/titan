use std::{thread, time::Duration};

use titan_core::Clock;
use titan_std::StdClock;

fn main() {
    let clock = StdClock::new();
    let mut previous = clock.now();

    for frame in 0..5 {
        thread::sleep(Duration::from_millis(16));
        let now = clock.now();
        println!("frame {frame}: {:?}", now - previous);
        previous = now;
    }
}

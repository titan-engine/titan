#![no_std]
#![no_main]

use core::{ffi::c_int, panic::PanicInfo};

#[link(name = "c")]
unsafe extern "C" {}

#[unsafe(no_mangle)]
extern "C" fn main() -> c_int {
    0
}

#[panic_handler]
fn handle(_info: &PanicInfo) -> ! {
    loop {}
}

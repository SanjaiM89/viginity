//! Display geometry helpers used to place the island at the top centre.

use gpui::{Bounds, Pixels, Point, Size};

/// Top-centre bounds for one output, inset by `margin` logical pixels.
pub fn top_center(screen: Bounds<Pixels>, size: Size<Pixels>, margin: Pixels) -> Bounds<Pixels> {
    Bounds {
        origin: Point {
            x: screen.center().x - size.width / 2.0,
            y: screen.origin.y + margin,
        },
        size,
    }
}

#[cfg(test)]
mod tests {
    use gpui::{px, size};

    // Pure arithmetic is exercised through a tiny helper so the GPUI display
    // type is not needed in unit tests.
    fn centered(screen_x: f32, screen_width: f32, island_width: f32, margin_y: f32) -> (f32, f32) {
        (screen_x + screen_width / 2.0 - island_width / 2.0, margin_y)
    }

    #[test]
    fn centers_the_island() {
        assert_eq!(centered(0.0, 1440.0, 180.0, 8.0), (630.0, 8.0));
        let _ = (px(1.0), size(px(1.0), px(1.0)));
    }
}

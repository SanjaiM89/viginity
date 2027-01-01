//! Spring-damped animation primitives for smooth macOS Dynamic Island
//! morphing (width, height, corner radius, opacity, and live equalizer motion).

use std::time::Duration;

pub const EXPAND_MS: u64 = 240;
pub const COLLAPSE_MS: u64 = 190;
pub const BOUNCE_MS: u64 = 280;
pub const FADE_MS: u64 = 140;

pub fn expand() -> Duration { Duration::from_millis(EXPAND_MS) }
pub fn collapse() -> Duration { Duration::from_millis(COLLAPSE_MS) }
pub fn bounce() -> Duration { Duration::from_millis(BOUNCE_MS) }
pub fn fade() -> Duration { Duration::from_millis(FADE_MS) }

/// Smoothstep, used to ease geometry transitions without overshoot on a pill.
pub fn smoothstep(t: f32) -> f32 {
    let t = t.clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// A critically/slightly-underdamped harmonic spring for fluid Apple-like motion.
#[derive(Clone, Copy, Debug)]
pub struct Spring {
    pub value: f32,
    pub velocity: f32,
    pub target: f32,
    pub stiffness: f32,
    pub damping: f32,
}

impl Spring {
    pub fn new(initial: f32, stiffness: f32, damping: f32) -> Self {
        Self {
            value: initial,
            velocity: 0.0,
            target: initial,
            stiffness,
            damping,
        }
    }

    pub fn set_target(&mut self, target: f32, stiffness: f32, damping: f32) {
        self.target = target;
        self.stiffness = stiffness;
        self.damping = damping;
    }

    pub fn is_settled(&self) -> bool {
        (self.value - self.target).abs() < 0.35 && self.velocity.abs() < 0.8
    }

    /// Advance the spring by `dt` seconds using small fixed substeps so motion
    /// remains unconditionally stable across varying frame rates.
    pub fn step(&mut self, dt: f32) -> bool {
        if self.is_settled() {
            self.value = self.target;
            self.velocity = 0.0;
            return false;
        }
        let mut remaining = dt.clamp(0.001, 0.05);
        let substep = 1.0 / 240.0;
        while remaining > 0.0 {
            let h = remaining.min(substep);
            let force = -self.stiffness * (self.value - self.target) - self.damping * self.velocity;
            self.velocity += force * h;
            self.value += self.velocity * h;
            remaining -= h;
        }
        if self.is_settled() {
            self.value = self.target;
            self.velocity = 0.0;
        }
        true
    }
}

/// Coordinated springs for the Dynamic Island shell geometry.
#[derive(Clone, Copy, Debug)]
pub struct IslandSprings {
    pub width: Spring,
    pub height: Spring,
    pub radius: Spring,
    pub content_opacity: Spring,
    pub eq_phase: f32,
}

impl IslandSprings {
    pub fn new(width: f32, height: f32, radius: f32) -> Self {
        Self {
            width: Spring::new(width, 380.0, 27.0),
            height: Spring::new(height, 360.0, 26.0),
            radius: Spring::new(radius, 380.0, 28.0),
            content_opacity: Spring::new(1.0, 420.0, 34.0),
            eq_phase: 0.0,
        }
    }

    pub fn set_geometry(&mut self, width: f32, height: f32, radius: f32, expanding: bool) {
        // Slight underdamping when expanding gives the signature Dynamic Island pop;
        // slightly firmer damping on collapse settles cleanly without wobble.
        let (stiffness, damping) = if expanding { (390.0, 25.0) } else { (440.0, 33.0) };
        self.width.set_target(width, stiffness, damping);
        self.height.set_target(height, stiffness * 0.94, damping);
        self.radius.set_target(radius, stiffness, damping + 2.0);
    }

    pub fn is_animating(&self) -> bool {
        !self.width.is_settled()
            || !self.height.is_settled()
            || !self.radius.is_settled()
            || !self.content_opacity.is_settled()
    }

    pub fn step(&mut self, dt: f32, playing_audio: bool) -> bool {
        let mut active = false;
        active |= self.width.step(dt);
        active |= self.height.step(dt);
        active |= self.radius.step(dt);
        active |= self.content_opacity.step(dt);
        if playing_audio {
            self.eq_phase = (self.eq_phase + dt * 6.5) % std::f32::consts::TAU;
            active = true;
        }
        active
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn smoothstep_is_bounded() {
        assert_eq!(smoothstep(-1.0), 0.0);
        assert_eq!(smoothstep(0.5), 0.5);
        assert_eq!(smoothstep(2.0), 1.0);
    }

    #[test]
    fn spring_converges_to_target() {
        let mut s = Spring::new(132.0, 380.0, 26.0);
        s.set_target(368.0, 380.0, 26.0);
        for _ in 0..120 {
            s.step(1.0 / 60.0);
        }
        assert!((s.value - 368.0).abs() < 0.5);
        assert!(s.is_settled());
    }
}

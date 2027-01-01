//! UI-facing view of the island state machine.

pub use crate::backend::state_manager::IslandState;

/// Details a card can show. A card grows as sections are enabled.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct CardSections {
    pub actions: bool,
    pub reply: bool,
    pub media: bool,
    pub history: bool,
}

impl CardSections {
    pub fn none() -> Self { Self::default() }
    pub fn all() -> Self { Self { actions: true, reply: false, media: true, history: true } }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn states_have_stable_names() {
        assert_eq!(IslandState::Idle.label(), "idle");
        assert_eq!(IslandState::Preview.label(), "preview");
        assert_eq!(IslandState::Expanded.label(), "expanded");
    }
}

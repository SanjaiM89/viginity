//! UI-facing view of the island state machine.

pub use crate::backend::state_manager::IslandState;

/// Whether the island draws nothing: idle, not hovered, no live media peek,
/// and the idle pill not forced on.
pub fn pill_hidden(
    state: IslandState,
    hovered: bool,
    show_idle_pill: bool,
    media_peek_active: bool,
) -> bool {
    state == IslandState::Idle && !show_idle_pill && !hovered && !media_peek_active
}

/// Whether a notification preview has reached its auto-collapse deadline.
/// Hovering pauses it when `pause_on_hover` is set.
pub fn preview_should_collapse(
    state: IslandState,
    hovered: bool,
    pause_on_hover: bool,
    deadline_passed: bool,
) -> bool {
    state == IslandState::Preview && !(pause_on_hover && hovered) && deadline_passed
}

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

    #[test]
    fn idle_pill_is_hidden_until_hover_or_peek() {
        assert!(pill_hidden(IslandState::Idle, false, false, false));
        assert!(!pill_hidden(IslandState::Idle, true, false, false));
        assert!(!pill_hidden(IslandState::Idle, false, false, true));
        assert!(!pill_hidden(IslandState::Idle, false, true, false));
        assert!(!pill_hidden(IslandState::Preview, false, false, false));
        assert!(!pill_hidden(IslandState::Expanded, false, false, false));
    }

    #[test]
    fn previews_collapse_after_deadline_unless_hovered() {
        assert!(preview_should_collapse(IslandState::Preview, false, true, true));
        assert!(!preview_should_collapse(IslandState::Preview, true, true, true));
        assert!(preview_should_collapse(IslandState::Preview, true, false, true));
        assert!(!preview_should_collapse(IslandState::Preview, false, true, false));
        assert!(!preview_should_collapse(IslandState::Idle, false, true, true));
    }
}

//! Backend plumbing: event queue, state machine and external event sources.

pub mod event_manager;
pub mod event_queue;
pub mod state_manager;

pub use crate::notifications::notification::CloseReason;

/// Commands sent from the GPUI UI thread to the D-Bus / MPRIS backend thread.
#[derive(Clone, Debug)]
pub enum BackendCommand {
    InvokeAction { id: u32, key: String },
    ActivateApp { desktop_entry: String, app_name: String },
    Close { id: u32, reason: CloseReason },
    Reply { id: u32, key: String, text: String },
    Toggle,
    ClearHistory,
    SetDoNotDisturb(bool),
    SetInputRegion { x: i32, y: i32, width: i32, height: i32 },
    ClearInputRegion,
    SetExpanded(bool),
    Media(crate::media::MediaCommand),
    Quit,
}

pub type EventSender = futures::channel::mpsc::Sender<event_queue::BackendEvent>;
pub type CommandSender = futures::channel::mpsc::Sender<BackendCommand>;
pub type CommandReceiver = futures::channel::mpsc::Receiver<BackendCommand>;

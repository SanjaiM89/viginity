//! MPRIS D-Bus client.
//!
//! Metadata and playback status arrive through the MPRIS2
//! `org.freedesktop.DBus.Properties` interface. Position advances between
//! property changes, so a short tick is used only while a player is active;
//! with no player the watcher sleeps on a slow tick and does no work.

use std::collections::HashMap;
use std::time::Duration;

use futures::channel::mpsc::Sender;
use futures::StreamExt;
use zbus::fdo::PropertiesProxy;
use zvariant::OwnedValue;

use super::{MediaCommand, MediaState};
use crate::backend::event_queue::BackendEvent;

const MPRIS_INTERFACE: &str = "org.mpris.MediaPlayer2.Player";
const MPRIS_PATH: &str = "/org/mpris/MediaPlayer2";

/// Watches the session bus for an MPRIS player and forwards its state.
pub struct MprisWatcher {
    events: Sender<BackendEvent>,
    commands: futures::channel::mpsc::Receiver<MediaCommand>,
}

impl MprisWatcher {
    pub fn new(events: Sender<BackendEvent>, commands: futures::channel::mpsc::Receiver<MediaCommand>) -> Self {
        Self { events, commands }
    }

    pub async fn run(mut self) -> zbus::Result<()> {
        let connection = zbus::Connection::session().await?;
        let mut tick = tokio::time::interval(Duration::from_millis(500));
        tick.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Skip);
        let mut last = MediaState::default();

        loop {
            tokio::select! {
                command = self.commands.next() => {
                    if let Some(command) = command {
                        let _ = self.control(&connection, &last.service, command).await;
                    }
                }
                _ = tick.tick() => {
                    if let Some(state) = read_players(&connection).await {
                        if state.differs_meaningfully(&last) {
                            let _ = self.events.clone().try_send(BackendEvent::Media(state.clone()));
                        }
                        last = state;
                    } else if !last.service.is_empty() {
                        last = MediaState::default();
                        let _ = self.events.clone().try_send(BackendEvent::Media(last.clone()));
                    }
                }
            }
        }
    }

    async fn control(&self, connection: &zbus::Connection, service: &str, command: MediaCommand) -> zbus::Result<()> {
        if service.is_empty() {
            return Ok(());
        }
        let method = match command {
            MediaCommand::PlayPause => "PlayPause",
            MediaCommand::Next => "Next",
            MediaCommand::Previous => "Previous",
        };
        connection.call_method(Some(service), MPRIS_PATH, Some(MPRIS_INTERFACE), method, &()).await?;
        Ok(())
    }
}

async fn read_players(connection: &zbus::Connection) -> Option<MediaState> {
    let dbus = zbus::fdo::DBusProxy::new(connection).await.ok()?;
    let names = dbus.list_names().await.ok()?;
    let service = names.iter()
        .find(|name| name.as_str().starts_with("org.mpris.MediaPlayer2."))
        .map(|name| name.to_string())?;

    let properties = PropertiesProxy::builder(connection)
        .destination(service.clone()).ok()?
        .path(MPRIS_PATH).ok()?
        .build().await.ok()?;
    let interface: zbus::names::InterfaceName<'static> = MPRIS_INTERFACE.try_into().ok()?;

    let get = |key: &'static str| {
        let properties = properties.clone();
        let interface = interface.clone();
        async move { properties.get(interface, key).await.ok() }
    };

    let metadata = get("Metadata").await;
    let status = get("PlaybackStatus").await;
    let position = get("Position").await;
    let can_control = get("CanControl").await;

    let mut state = MediaState::default();
    state.service = service;
    state.identity = state.service.trim_start_matches("org.mpris.MediaPlayer2.").to_string();
    state.sampled_at_ms = crate::notifications::notification::now_ms();

    if let Some(status) = status.and_then(|v| v.downcast_ref::<&str>().ok().map(str::to_string)) {
        state.playback_status = status;
    }
    if let Some(position) = position.and_then(|v| v.downcast_ref::<i64>().ok()) {
        state.position_micros = position;
    }
    if let Some(can) = can_control.and_then(|v| v.downcast_ref::<bool>().ok()) {
        state.can_play = can;
        state.can_pause = can;
    }

    if let Some(metadata) = metadata {
        if let Ok(dict) = metadata.downcast_ref::<zvariant::Dict<'_, '_>>() {
            if let Ok(map) = HashMap::<String, OwnedValue>::try_from(dict) {
                for (key, value) in map {
                    match key.as_str() {
                        "xesam:title" => state.title = unquote(&value.to_string()),
                        "xesam:artist" => state.artist = first_string(&value),
                        "xesam:album" => state.album = unquote(&value.to_string()),
                        "mpris:artUrl" => state.art_url = unquote(&value.to_string()),
                        "mpris:length" => {
                            if let Ok(length) = value.downcast_ref::<i64>() {
                                state.length_micros = length;
                            }
                        }
                        _ => {}
                    }
                }
            }
        }
    }

    state.can_next = state.can_play;
    state.can_previous = state.can_play;
    Some(state)
}

fn unquote(value: &str) -> String {
    value.trim().trim_matches('"').to_string()
}

fn first_string(value: &OwnedValue) -> String {
    let displayed = value.to_string();
    let displayed = displayed.trim().trim_start_matches('[').trim_end_matches(']');
    unquote(displayed.split(',').next().unwrap_or(displayed))
}

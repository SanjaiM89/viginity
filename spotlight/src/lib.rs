//! Viginity Spotlight - complete Rust implementation of the C++/Qt6 original.
//!
//! Provides the search engine, providers, async search coordinator, D-Bus
//! service/client, launcher integration and an egui-based Spotlight window.

pub mod application;
pub mod core;
pub mod dbus;
pub mod providers;
pub mod ui;

pub use application::application::Application;
pub use core::provider::SearchProvider;
pub use core::search_engine::SearchEngine;
pub use core::search_result::{ResultType, SearchResult};
pub use dbus::UiCommand;
pub use providers::application_provider::{application_dirs, ApplicationProvider};
pub use providers::file_provider::FileProvider;
pub use providers::settings_provider::SettingsProvider;
pub use ui::gui::SpotlightApp;
pub use ui::results_model::ResultsModel;

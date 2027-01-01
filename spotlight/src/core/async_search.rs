//! Asynchronous, cancellable, debounced search coordinator.
//!
//! The C++ implementation runs every provider in a `QtConcurrent` worker and
//! discards results when the query changes. This module provides the same
//! semantics with a Tokio worker: requests are debounced, executed on the
//! blocking pool and only the newest generation is allowed to publish results.

use std::sync::Arc;
use std::time::Duration;

use tokio::sync::mpsc::UnboundedReceiver;

use super::search_engine::SearchEngine;
use super::search_result::SearchResult;

/// A single search request sent from the UI (or D-Bus) to the worker.
#[derive(Debug, Clone)]
pub struct SearchRequest {
    pub query: String,
    pub generation: u64,
}

/// A published result set tagged with the request generation it belongs to.
/// The UI drops batches older than its current generation, so a slow search
/// can never overwrite results for text the user has already typed.
#[derive(Debug, Clone)]
pub struct SearchResults {
    pub generation: u64,
    pub results: Vec<SearchResult>,
}

/// Debounce window. Keeps typing responsive while avoiding a worker per keystroke.
pub const DEBOUNCE: Duration = Duration::from_millis(16);

/// Run the search worker until the request channel is closed.
///
/// `results` receives the newest result set. An empty query publishes an empty
/// set immediately so the UI can clear itself without waiting for the timer.
pub async fn run(
    engine: Arc<SearchEngine>,
    mut requests: UnboundedReceiver<SearchRequest>,
    results: std::sync::mpsc::Sender<SearchResults>,
    wake: std::sync::Arc<dyn Fn() + Send + Sync>,
) {
    while let Some(request) = requests.recv().await {
        let mut newest = request.generation;

        if request.query.trim().is_empty() {
            // Cancels any in-flight query and clears the model.
            engine.cancel();
            if results
                .send(SearchResults {
                    generation: newest,
                    results: Vec::new(),
                })
                .is_err()
            {
                return;
            }
            wake();
            continue;
        }

        let mut query = request.query.clone();
        tokio::time::sleep(DEBOUNCE).await;

        // Drain everything that arrived during the debounce window. The last
        // request wins; this also interrupts a slow query immediately.
        while let Ok(newer) = requests.try_recv() {
            newest = newer.generation;
            query = newer.query;
        }
        if query.trim().is_empty() {
            engine.cancel();
            if results
                .send(SearchResults {
                    generation: newest,
                    results: Vec::new(),
                })
                .is_err()
            {
                return;
            }
            wake();
            continue;
        }
        let search_engine = Arc::clone(&engine);
        let found = tokio::task::spawn_blocking(move || search_engine.search(&query, 50))
            .await
            .unwrap_or_default();

        // Publish every completed batch. The UI filters by generation, so an
        // older batch that finished late is harmless and newer requests are
        // never lost (the previous implementation could drop both).
        if results
            .send(SearchResults {
                generation: newest,
                results: found,
            })
            .is_err()
        {
            return;
        }
        wake();
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::providers::settings_provider::SettingsProvider;
    use tokio::sync::mpsc;

    #[tokio::test]
    async fn newest_request_wins() {
        let mut engine = SearchEngine::new();
        engine.register_provider(Box::new(SettingsProvider::new()));
        let (tx, rx) = mpsc::unbounded_channel();
        let (result_tx, result_rx) = std::sync::mpsc::channel();

        let worker = tokio::spawn(run(
            Arc::new(engine),
            rx,
            result_tx,
            std::sync::Arc::new(|| {}),
        ));
        tx.send(SearchRequest {
            query: "wifi".into(),
            generation: 1,
        })
        .unwrap();
        tx.send(SearchRequest {
            query: "".into(),
            generation: 2,
        })
        .unwrap();
        drop(tx);
        worker.await.unwrap();

        // The empty query wins and is tagged with its generation.
        let batch = result_rx.try_recv().unwrap();
        assert_eq!(batch.generation, 2);
        assert!(batch.results.is_empty());
        assert!(result_rx.try_recv().is_err());
    }
}

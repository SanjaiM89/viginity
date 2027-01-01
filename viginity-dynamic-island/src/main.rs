use anyhow::Result;
use clap::{Parser, ValueEnum};
use viginity_dynamic_island::{app, compositor, config, notifications};

#[derive(Clone, Copy, Debug, ValueEnum)]
enum Mode {
    Auto,
    Server,
    Bridge,
}

#[derive(Clone, Debug, Parser)]
#[command(name = "viginity-dynamic-island", version, about)]
struct Args {
    #[arg(long, value_enum, default_value_t = Mode::Auto)]
    mode: Mode,
    #[arg(long)]
    demo: bool,
    #[arg(long)]
    config: Option<std::path::PathBuf>,
}

fn main() -> Result<()> {
    let args = Args::parse();
    if args.demo {
        return futures::executor::block_on(notifications::dbus::send_demo_notification());
    }

    let settings_path = args.config.clone().unwrap_or_else(config::settings::config_path);
    let settings = config::settings::load(&settings_path);
    let history_path = config::persistence_path();
    let history = config::persistence::load_history(&history_path, settings.history_limit);

    let mode = match args.mode {
        Mode::Server => "server",
        Mode::Bridge => "bridge",
        Mode::Auto => if compositor::integration::bridge_available() { "bridge" } else { "server" },
    };

    app::run(settings, history, settings_path, history_path, mode.to_string())
}

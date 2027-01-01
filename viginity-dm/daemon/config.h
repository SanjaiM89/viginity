#pragma once

#include <string>
#include <vector>

namespace dm {

struct Config {
    // Separate VTs keep a session's end off the screen; VT1 has the boot splash.
    int greeterVt = 1;
    int sessionVt = 2;
    std::string greeterUser = "viginity-greeter";
    std::vector<std::string> greeterCommand = {"/usr/bin/viginity-compositor", "--login"};
    std::string greeterService = "viginity-dm-greeter";
    std::string sessionService = "viginity-dm";
    std::vector<std::string> sessionDirectories = {"/usr/local/share/wayland-sessions", "/usr/share/wayland-sessions"};
    std::string defaultSession = "viginity-wayland";
    // Logged in without a password once per boot, to `autologinSession` or the
    // default; nobody when empty.
    std::string autologinUser;
    std::string autologinSession;
    // The automatic login again whenever its session ends, rather than the
    // login screen; for the live medium, whose user knows no password.
    bool autologinRelogin = false;
    std::string statePath = "/var/lib/viginity-dm/state.conf";
    std::string backgroundDirectory = "/var/lib/viginity-dm/backgrounds";
    std::string runtimeDirectory = "/run/viginity-dm";

    // Defaults, overridden by whatever `path` sets.
    static Config load(const std::string &path = "/etc/viginity-dm.conf");
};

// Splits a command line at white space; double quotes group, and three in a
// row stand for a quote character.
std::vector<std::string> splitCommand(const std::string &command);

} // namespace dm

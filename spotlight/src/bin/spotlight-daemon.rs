//! spotlight-daemon - Rust port of the C `src/platform/keyboard-daemon.c`.
//!
//! Reads `/dev/input`, detects a standalone Super tap (Super + any other key
//! cancels it) and asks the running Spotlight instance to toggle via D-Bus.
//! It is started as root to read the input devices, then drops to the logged-in
//! user so it can reach that user's session bus.

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int, c_void};

const EV_KEY: u16 = 0x01;
const KEY_SPACE: u16 = 0x39;
const KEY_LEFTMETA: u16 = 0x7e;
const KEY_RIGHTMETA: u16 = 0x7f;
const KEY_MAX: usize = 0x2ff;
const MAX_DEVS: usize = 32;
const O_RDONLY_NONBLOCK: c_int = 0x800;
const SIGPIPE: c_int = 13;
const SIG_IGN: usize = 1;
const POLLIN: i16 = 0x001;
const EINTR: i32 = 4;

#[repr(C)]
struct InputEvent {
    tv_sec: i64,
    tv_usec: i64,
    type_: u16,
    code: u16,
    value: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct PollFd {
    fd: i32,
    events: i16,
    revents: i16,
}

#[repr(C)]
struct Passwd {
    pw_name: *const c_char,
    pw_passwd: *const c_char,
    pw_uid: u32,
    pw_gid: u32,
    pw_gecos: *const c_char,
    pw_dir: *const c_char,
    pw_shell: *const c_char,
}

#[link(name = "c")]
extern "C" {
    fn close(fd: c_int) -> c_int;
    fn poll(fds: *mut PollFd, nfds: usize, timeout: c_int) -> c_int;
    fn read(fd: c_int, buf: *mut c_void, count: usize) -> isize;
    fn open(path: *const c_char, flags: c_int, ...) -> c_int;
    fn getuid() -> u32;
    fn setgid(gid: u32) -> c_int;
    fn setuid(uid: u32) -> c_int;
    fn initgroups(user: *const c_char, gid: u32) -> c_int;
    fn getpwnam(name: *const c_char) -> *mut Passwd;
    fn getpwuid(uid: u32) -> *mut Passwd;
    fn signal(signum: c_int, handler: usize) -> usize;
    fn ioctl(fd: c_int, request: u64, ...) -> c_int;
}

/// `EVIOCGBIT(ev, len)` from `<linux/input.h>`: `_IOC(0x45, 0x20 + ev, len)`
/// with the read-direction bit set.
fn eviocgbit(ev: u16, len: usize) -> u64 {
    (0x8000_0000u64) | (0x45u64 << 8) | ((0x20u64 + ev as u64) << 0) | ((len as u64) << 16)
}

fn bit_is_set(bits: &[u64], bit: u16) -> bool {
    let index = bit as usize / 64;
    index < bits.len() && (bits[index] & (1u64 << (bit % 64))) != 0
}

fn is_keyboard(fd: c_int) -> bool {
    let mut evbit = [0u64; 4];
    let mut keybit = [0u64; 32];

    if unsafe {
        ioctl(
            fd,
            eviocgbit(0, std::mem::size_of_val(&evbit)),
            evbit.as_mut_ptr(),
        )
    } < 0
    {
        return false;
    }
    if !bit_is_set(&evbit, EV_KEY) {
        return false;
    }
    if unsafe {
        ioctl(
            fd,
            eviocgbit(EV_KEY, std::mem::size_of_val(&keybit)),
            keybit.as_mut_ptr(),
        )
    } < 0
    {
        return false;
    }
    bit_is_set(&keybit, KEY_SPACE) && bit_is_set(&keybit, KEY_LEFTMETA)
}

fn toggle_spotlight() {
    let status = std::process::Command::new("dbus-send")
        .args([
            "--session",
            "--print-reply",
            "--dest=org.viginity.Spotlight",
            "/Spotlight",
            "org.viginity.Spotlight.ToggleLauncher",
        ])
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .status();
    eprintln!("spotlight-daemon: dbus-send rc={:?}", status);
}

fn scan(fds: &mut Vec<c_int>) {
    for fd in fds.drain(..) {
        unsafe { close(fd) };
    }
    let entries = match std::fs::read_dir("/dev/input") {
        Ok(entries) => entries,
        Err(_) => return,
    };
    for entry in entries.flatten() {
        let name = entry.file_name().to_string_lossy().to_string();
        if !name.starts_with("event") {
            continue;
        }
        let path = format!("/dev/input/{name}");
        let cpath = match CString::new(path.as_bytes()) {
            Ok(path) => path,
            Err(_) => continue,
        };
        let fd = unsafe { open(cpath.as_ptr(), O_RDONLY_NONBLOCK) };
        if fd < 0 {
            continue;
        }
        if is_keyboard(fd) {
            fds.push(fd);
            if fds.len() >= MAX_DEVS {
                break;
            }
        } else {
            unsafe { close(fd) };
        }
    }
}

fn passwd_fields(pw: *const Passwd) -> (u32, u32, String, String) {
    unsafe {
        let name = if (*pw).pw_name.is_null() {
            String::new()
        } else {
            CStr::from_ptr((*pw).pw_name).to_string_lossy().into_owned()
        };
        let home = if (*pw).pw_dir.is_null() {
            String::new()
        } else {
            CStr::from_ptr((*pw).pw_dir).to_string_lossy().into_owned()
        };
        ((*pw).pw_uid, (*pw).pw_gid, name, home)
    }
}

/// Find the user whose session bus is available, preferring `$SPOTLIGHT_USER`.
fn detect_user() -> Option<String> {
    if let Ok(user) = std::env::var("SPOTLIGHT_USER") {
        if !user.is_empty() {
            return Some(user);
        }
    }

    if unsafe { getuid() } != 0 {
        let pw = unsafe { getpwuid(getuid()) };
        if !pw.is_null() {
            return Some(passwd_fields(pw).2);
        }
    }

    // Running as root: pick the first live user session.
    if let Ok(entries) = std::fs::read_dir("/run/user") {
        for entry in entries.flatten() {
            let name = entry.file_name().to_string_lossy().to_string();
            let uid: u32 = match name.parse() {
                Ok(uid) if uid > 0 => uid,
                _ => continue,
            };
            let bus = format!("/run/user/{uid}/bus");
            if std::path::Path::new(&bus).exists() {
                let pw = unsafe { getpwuid(uid) };
                if !pw.is_null() {
                    return Some(passwd_fields(pw).2);
                }
                return Some(name);
            }
        }
    }
    None
}

fn drop_privileges(user: &str) -> bool {
    let cuser = match CString::new(user.as_bytes()) {
        Ok(user) => user,
        Err(_) => return false,
    };
    let pw = unsafe { getpwnam(cuser.as_ptr()) };
    if pw.is_null() {
        eprintln!("spotlight-daemon: unknown user {user}");
        return false;
    }

    let (uid, gid, name, home) = passwd_fields(pw);
    std::env::set_var(
        "DBUS_SESSION_BUS_ADDRESS",
        format!("unix:path=/run/user/{uid}/bus"),
    );
    std::env::set_var("XDG_RUNTIME_DIR", format!("/run/user/{uid}"));
    if !home.is_empty() {
        std::env::set_var("HOME", &home);
    }
    if !name.is_empty() {
        std::env::set_var("USER", &name);
    }

    unsafe {
        if setgid(gid) != 0 {
            perror("setgid");
        }
        if initgroups(cuser.as_ptr(), gid) != 0 {
            perror("initgroups");
        }
        if setuid(uid) != 0 {
            perror("setuid");
        }
    }
    eprintln!("spotlight-daemon: dropped privileges to {user} (uid={uid})");
    true
}

fn perror(message: &str) {
    eprintln!(
        "spotlight-daemon: {message}: {}",
        std::io::Error::last_os_error()
    );
}

fn any_other_held(held: &[bool], except: usize) -> bool {
    held.iter()
        .enumerate()
        .any(|(index, &is_held)| index != except && is_held)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ioctl_request_encoding() {
        // EVIOCGBIT(0, 32) = _IOC(READ, 0x45, 0x20, 32)
        assert_eq!(eviocgbit(0, 32), 0x8000_4520 | (32 << 16));
        assert_eq!(eviocgbit(EV_KEY, 256), 0x8000_4521 | (256 << 16));
    }

    #[test]
    fn bit_lookup() {
        let bits = [1u64 << EV_KEY, 1u64 << (KEY_SPACE % 64), 0, 0];
        assert!(bit_is_set(&bits, EV_KEY));
        assert!(!bit_is_set(&bits, KEY_LEFTMETA));
    }

    #[test]
    fn super_combo_detection() {
        let mut held = vec![false; KEY_MAX + 1];
        held[KEY_SPACE as usize] = true;
        assert!(any_other_held(&held, KEY_LEFTMETA as usize));
        held[KEY_SPACE as usize] = false;
        assert!(!any_other_held(&held, KEY_LEFTMETA as usize));
    }
}

fn main() {
    unsafe { signal(SIGPIPE, SIG_IGN) };

    let mut fds: Vec<c_int> = Vec::new();
    scan(&mut fds);
    if fds.is_empty() {
        eprintln!("spotlight-daemon: no keyboard devices found");
        return;
    }
    eprintln!(
        "spotlight-daemon: monitoring {} keyboard device(s)",
        fds.len()
    );

    match detect_user() {
        Some(user) if !user.is_empty() => {
            drop_privileges(&user);
        }
        _ => eprintln!("spotlight-daemon: could not determine logged-in user"),
    }

    let mut held = vec![false; KEY_MAX + 1];
    let mut super_down = false;
    let mut super_used = false;
    let mut pfds = vec![
        PollFd {
            fd: -1,
            events: POLLIN,
            revents: 0,
        };
        fds.len()
    ];

    loop {
        for (slot, fd) in pfds.iter_mut().zip(fds.iter()) {
            slot.fd = *fd;
            slot.events = POLLIN;
            slot.revents = 0;
        }

        let ready = unsafe { poll(pfds.as_mut_ptr(), pfds.len(), -1) };
        if ready < 0 {
            if std::io::Error::last_os_error().raw_os_error() == Some(EINTR) {
                continue;
            }
            perror("poll");
            break;
        }

        for slot in &pfds {
            if slot.revents & POLLIN == 0 {
                continue;
            }
            let mut buffer = [0u8; std::mem::size_of::<InputEvent>()];
            loop {
                let count =
                    unsafe { read(slot.fd, buffer.as_mut_ptr() as *mut c_void, buffer.len()) };
                if count != buffer.len() as isize {
                    break;
                }
                let event =
                    unsafe { std::ptr::read_unaligned(buffer.as_ptr() as *const InputEvent) };
                if event.type_ != EV_KEY {
                    continue;
                }
                let code = event.code as usize;
                if code >= held.len() || event.value == 2 {
                    continue; // key repeat
                }
                held[code] = event.value == 1;

                let is_super = event.code == KEY_LEFTMETA || event.code == KEY_RIGHTMETA;
                if is_super {
                    if event.value == 1 {
                        super_down = true;
                        super_used = any_other_held(&held, code);
                    } else if event.value == 0 {
                        if super_down && !super_used {
                            eprintln!("spotlight-daemon: standalone Super detected");
                            toggle_spotlight();
                        }
                        super_down = false;
                    }
                } else if event.value == 1 && super_down {
                    super_used = true;
                }
            }
        }
    }
}

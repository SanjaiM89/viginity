

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Clutter from 'gi://Clutter';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const SPOTLIGHT_SERVICE = 'org.viginity.Spotlight';
const SPOTLIGHT_PATH = '/Spotlight';

let _superPressed = false;
let _superUsed = false;
let _dbusProxy = null;

function getProxy() {
    if (_dbusProxy) return _dbusProxy;
    try {
        _dbusProxy = new Gio.DBusProxy({
            g_connection: Gio.DBus.session,
            g_name: SPOTLIGHT_SERVICE,
            g_object_path: SPOTLIGHT_PATH,
            g_interface_name: SPOTLIGHT_SERVICE,
        });
    } catch (e) {
        _dbusProxy = null;
    }
    return _dbusProxy;
}

function toggleSpotlight() {
    const proxy = getProxy();
    if (proxy) {
        try { proxy.ToggleLauncherRemote(); } catch (e) {
            try { proxy.call_sync('ToggleLauncher', null, Gio.DBusCallFlags.NONE, -1, null); } catch (e2) {}
        }
    }
}

export default class ViginitySpotlightExtension {
    constructor() {
        this._grabbed = false;
    }

    enable() {

        Main.wm.addKeybinding('toggle-application-view', ...);

        this._keyPressId = global.display.connect('accelerator-activated', (display, action, device, timestamp) => {

        });

        this._grabOp = global.stage.connect('key-press-event', (actor, event) => {
            const key = event.get_key_symbol();
            if (key === Clutter.KEY_Super_L || key === Clutter.KEY_Super_R) {
                _superPressed = true;
                _superUsed = false;
                return Clutter.EVENT_STOP;
            }
            if (_superPressed) {
                _superUsed = true;
            }
            return Clutter.EVENT_PROPAGATE;
        });
        this._grabRel = global.stage.connect('key-release-event', (actor, event) => {
            const key = event.get_key_symbol();
            if (key === Clutter.KEY_Super_L || key === Clutter.KEY_Super_R) {
                if (_superPressed && !_superUsed) {
                    toggleSpotlight();
                }
                _superPressed = false;
                _superUsed = false;
                return Clutter.EVENT_STOP;
            }
            return Clutter.EVENT_PROPAGATE;
        });
    }

    disable() {
        if (this._grabOp) { global.stage.disconnect(this._grabOp); this._grabOp = null; }
        if (this._grabRel) { global.stage.disconnect(this._grabRel); this._grabRel = null; }
        _superPressed = false;
        _superUsed = false;
        _dbusProxy = null;
    }
}
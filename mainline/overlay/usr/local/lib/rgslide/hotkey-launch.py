#!/usr/bin/env python3
"""In-game session supervisor for RG Slide on mainline Linux 6.18 LTS.

Usage:
  hotkey-launch.py <core_libretro.so> <rom>
  hotkey-launch.py -- <cmd> [args...]

For RetroArch:
  - Launches /usr/local/bin/rgslide-mainline-retroarch (which execs RetroArch
    directly with stdin_cmd_enable=true) and watches /run/rgslide/:
      * settings-request (Select+Home): sends SHOW_MSG + graceful SIGTERM so
        RetroArch saves <rom>.state.auto (savestate_auto_save=true) and releases
        DRM master, opens the RG Slide Control Panel (rgslide-ui panel.menu),
        and on B resumes right back into the game (savestate_auto_load=true).
      * exit-request (Start+Back): sends graceful SIGTERM so RetroArch saves
        <rom>.state.auto and returns directly to ES-DE (no panel).

For generic ports/emulators (`-- CMD...`):
  - On exit-request (Start+Back): cleanly terminates the port + helpers and
    returns directly to ES-DE.
  - On settings-request (Select+Home): terminates the port + helpers, opens
    the Control Panel, and returns to ES-DE.
"""
import os
import shlex
import signal
import subprocess
import sys
import time

RUN_DIR = os.environ.get("RGSLIDE_RUN", "/run/rgslide")
RA_BIN = os.environ.get("RGSLIDE_RA_BIN", "/usr/local/bin/rgslide-mainline-retroarch")
PANEL_CMD = os.environ.get("RGSLIDE_PANEL_CMD", "/usr/local/bin/rgslide-ui /usr/share/rgslide/ui/panel.menu")
REFRESH_BIN = "/usr/local/sbin/rgslide-mainline-refresh"
RUMBLE_BIN = "/usr/local/sbin/rgslide-rumble"
QUIT_TIMEOUT = float(os.environ.get("RGSLIDE_QUIT_TIMEOUT", "6"))

REQ_FILE = os.path.join(RUN_DIR, "settings-request")
EXIT_FILE = os.path.join(RUN_DIR, "exit-request")
KILL_FILE = os.path.join(RUN_DIR, "kill-game")
SESSION_FILE = os.path.join(RUN_DIR, "session")


def log(*args):
    print("hotkey-launch:", *args, file=sys.stderr, flush=True)


def set_session(val):
    try:
        os.makedirs(RUN_DIR, exist_ok=True)
        with open(SESSION_FILE, "w") as f:
            f.write(val + "\n")
    except OSError:
        pass


def take_flag(path):
    if not os.path.exists(path):
        return False
    try:
        os.unlink(path)
        return True
    except OSError as e:
        log(f"unlink({path}) failed ({e}), trying sudo rm -f")
        subprocess.run(
            ["sudo", "-n", "rm", "-f", path],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        return not os.path.exists(path)


def clear_all_flags():
    for p in (REQ_FILE, EXIT_FILE, KILL_FILE):
        take_flag(p)


def buzz(count=1, ms=100):
    if os.path.exists(RUMBLE_BIN):
        try:
            subprocess.Popen(
                [RUMBLE_BIN, "-d", str(ms), "-n", str(count), "-p", "100"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass


def set_refresh(mode):
    if os.path.exists(REFRESH_BIN):
        try:
            subprocess.run(
                [REFRESH_BIN, mode],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=3,
            )
        except (OSError, subprocess.TimeoutExpired):
            pass


class RetroArchRun:
    def __init__(self, core, rom):
        self.core = core
        self.rom = rom
        r, w = os.pipe()
        os.set_blocking(r, False)
        self.w = w
        env = os.environ.copy()
        env["RGSLIDE_IN_SUPERVISOR"] = "1"
        env["RGSLIDE_STDIN_CMD"] = "1"
        self.p = subprocess.Popen(
            [RA_BIN, "-L", core, rom],
            stdin=r,
            env=env,
            close_fds=True,
        )
        os.close(r)

    def send(self, cmd):
        try:
            os.write(self.w, (cmd + "\n").encode())
            return True
        except OSError:
            return False

    def alive(self):
        return self.p.poll() is None

    def quit_cleanly(self, msg=None):
        if self.alive():
            if msg:
                self.send("SHOW_MSG " + msg)
                time.sleep(0.12)
            # Graceful SIGTERM triggers RetroArch's savestate_auto_save + SRAM flush
            # and releases DRM master in ~0.3 s.
            self.p.terminate()
            try:
                self.p.wait(QUIT_TIMEOUT)
                return self.p.returncode
            except subprocess.TimeoutExpired:
                log("RetroArch did not exit on SIGTERM; sending SIGKILL")
                self.p.kill()
                self.p.wait()
        return self.p.returncode

    def close(self):
        try:
            os.close(self.w)
        except OSError:
            pass


def run_panel():
    set_session("panel")
    set_refresh("es")
    try:
        return subprocess.call(shlex.split(PANEL_CMD))
    except OSError as e:
        log("failed to open panel:", e)
        return 127


def run_retroarch(core, rom):
    clear_all_flags()
    while True:
        g = RetroArchRun(core, rom)
        set_session("game")
        started = time.monotonic()
        action = None
        try:
            while g.alive():
                if os.path.exists(EXIT_FILE):
                    take_flag(EXIT_FILE)
                    if (time.monotonic() - started) < 1.2:
                        continue
                    action = "exit"
                    g.quit_cleanly("Guardando y saliendo...")
                    break
                if os.path.exists(REQ_FILE):
                    take_flag(REQ_FILE)
                    if (time.monotonic() - started) < 1.5:
                        continue
                    buzz(1, 90)
                    action = "panel"
                    g.quit_cleanly("Guardando y abriendo Panel...")
                    break
                time.sleep(0.10)
            if action is None:
                return g.p.returncode
            if action == "exit":
                log("exit-request (Start+Back); auto-saved and returning to ES-DE")
                return 0
        finally:
            if g.alive():
                g.p.terminate()
                try:
                    g.p.wait(3)
                except subprocess.TimeoutExpired:
                    g.p.kill()
                    g.p.wait()
            g.close()

        run_panel()
        if take_flag(KILL_FILE):
            log("exit game requested from panel; returning to ES-DE")
            clear_all_flags()
            return 0
        # Discard any queued hotkeys pressed while exiting the panel before resuming
        clear_all_flags()


def _kill_group(p, sig):
    try:
        os.killpg(p.pid, sig)
    except OSError:
        try:
            p.send_signal(sig)
        except OSError:
            pass


def _cleanup_port_helpers():
    for proc in ("gptokeyb2", "gptokeyb", "weston"):
        try:
            subprocess.run(
                ["sudo", "-n", "pkill", "-9", "-x", proc],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=2,
            )
        except (OSError, subprocess.TimeoutExpired):
            pass
    try:
        with open("/proc/mounts") as f:
            mounts = [
                line.split()[1]
                for line in f
                if len(line.split()) >= 3
                and line.split()[2] == "fuse.squashfuse"
                and line.split()[1].startswith("/tmp/")
            ]
        for m in reversed(mounts):
            subprocess.run(
                ["sudo", "-n", "umount", "-l", m],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=2,
            )
    except (OSError, subprocess.TimeoutExpired):
        pass


def run_generic(cmd):
    clear_all_flags()
    set_session("game")
    p = subprocess.Popen(cmd, start_new_session=True)
    started = time.monotonic()
    try:
        while p.poll() is None:
            if os.path.exists(EXIT_FILE):
                take_flag(EXIT_FILE)
                if (time.monotonic() - started) < 1.2:
                    continue
                _kill_group(p, signal.SIGTERM)
                try:
                    p.wait(QUIT_TIMEOUT)
                except subprocess.TimeoutExpired:
                    _kill_group(p, signal.SIGKILL)
                    p.wait()
                _cleanup_port_helpers()
                return 0
            if os.path.exists(REQ_FILE):
                take_flag(REQ_FILE)
                if (time.monotonic() - started) < 1.5:
                    continue
                buzz(1, 90)
                _kill_group(p, signal.SIGTERM)
                try:
                    p.wait(QUIT_TIMEOUT)
                except subprocess.TimeoutExpired:
                    _kill_group(p, signal.SIGKILL)
                    p.wait()
                _cleanup_port_helpers()
                run_panel()
                clear_all_flags()
                return 0
            time.sleep(0.12)
        return p.returncode
    finally:
        if p.poll() is None:
            _kill_group(p, signal.SIGKILL)
            try:
                p.wait(3)
            except subprocess.TimeoutExpired:
                pass
        _cleanup_port_helpers()


def main(argv):
    if len(argv) >= 2 and argv[0] == "--":
        runner = lambda: run_generic(argv[1:])
    elif len(argv) == 2 and argv[0].endswith(".so"):
        runner = lambda: run_retroarch(argv[0], argv[1])
    else:
        log("usage: hotkey-launch.py <core.so> <rom> | -- <cmd...>")
        return 2

    clear_all_flags()
    try:
        return runner()
    except Exception as e:
        log("unexpected error:", repr(e))
        return 1
    finally:
        clear_all_flags()
        set_refresh("es")
        set_session("menu")


if __name__ == "__main__":
    signal.signal(signal.SIGHUP, signal.SIG_IGN)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    sys.exit(main(sys.argv[1:]))

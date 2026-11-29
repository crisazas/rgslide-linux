#!/usr/bin/env python3
"""Fullscreen Wayland loading and status overlay for Droidloom on RG Slide.

Usage:
  droidloom-splash.py --title "Android 17" --message "Starting Android..." \
      [--status-file /tmp/rgslide-droidloom-status.txt] [--duration 0]

When --status-file is provided, the overlay watches the file every 150 ms:
  - Line 1 (if non-empty) updates the status message.
  - A line equal to "QUIT" closes the overlay cleanly.
When --duration > 0, the overlay auto-closes after that many seconds (or on
screen tap / key press).
"""
import argparse
import os
import signal
import sys
import time

os.environ.setdefault("GDK_BACKEND", "wayland")

import gi  # noqa: E402

gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, GLib, Gtk  # noqa: E402

CSS = b"""
window {
    background-color: #0e131f;
}
.card {
    background-color: #161d2e;
    border: 2px solid #2b3a59;
    border-radius: 18px;
    padding: 40px 56px;
}
.title {
    color: #f0f4ff;
    font-family: "Noto Sans", sans-serif;
    font-size: 32px;
    font-weight: 700;
}
.subtitle {
    color: #9bb4e0;
    font-family: "Noto Sans", sans-serif;
    font-size: 20px;
    font-weight: 400;
}
.hint {
    color: #6d7f9f;
    font-family: "Noto Sans", sans-serif;
    font-size: 16px;
}
progressbar trough {
    background-color: #24304a;
    min-height: 10px;
    border-radius: 5px;
}
progressbar progress {
    background-color: #3d82f6;
    min-height: 10px;
    border-radius: 5px;
}
"""


class SplashWindow(Gtk.Window):
    def __init__(self, title, message, hint, status_file, duration, show_progress):
        super().__init__(title="RG Slide Droidloom")
        self.status_file = status_file
        self.duration = duration
        self.start_time = time.monotonic()
        self.last_mtime = 0.0

        self.set_decorated(False)
        self.set_default_size(1280, 960)
        self.fullscreen()
        self.connect("destroy", Gtk.main_quit)

        if duration > 0:
            self.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.KEY_PRESS_MASK)
            self.connect("button-press-event", lambda *_: Gtk.main_quit())
            self.connect("key-press-event", lambda *_: Gtk.main_quit())

        provider = Gtk.CssProvider()
        provider.load_from_data(CSS)
        Gtk.StyleContext.add_provider_for_screen(
            Gdk.Screen.get_default(),
            provider,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
        )

        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        outer.set_halign(Gtk.Align.CENTER)
        outer.set_valign(Gtk.Align.CENTER)

        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=20)
        card.get_style_context().add_class("card")
        card.set_size_request(760, -1)

        title_lbl = Gtk.Label(label=title)
        title_lbl.get_style_context().add_class("title")
        title_lbl.set_halign(Gtk.Align.CENTER)
        card.pack_start(title_lbl, False, False, 0)

        self.msg_lbl = Gtk.Label(label=message)
        self.msg_lbl.get_style_context().add_class("subtitle")
        self.msg_lbl.set_halign(Gtk.Align.CENTER)
        self.msg_lbl.set_justify(Gtk.Justification.CENTER)
        self.msg_lbl.set_line_wrap(True)
        self.msg_lbl.set_max_width_chars(54)
        card.pack_start(self.msg_lbl, False, False, 4)

        self.bar = None
        if show_progress:
            self.bar = Gtk.ProgressBar()
            self.bar.set_pulse_step(0.08)
            card.pack_start(self.bar, False, False, 10)

        if hint:
            hint_lbl = Gtk.Label(label=hint)
            hint_lbl.get_style_context().add_class("hint")
            hint_lbl.set_halign(Gtk.Align.CENTER)
            card.pack_start(hint_lbl, False, False, 8)

        outer.pack_start(card, True, False, 0)
        self.add(outer)

        GLib.timeout_add(120, self._tick)

    def _tick(self):
        if self.bar is not None:
            self.bar.pulse()

        if self.status_file and os.path.exists(self.status_file):
            try:
                st = os.stat(self.status_file)
                if st.st_mtime != self.last_mtime:
                    self.last_mtime = st.st_mtime
                    txt = open(self.status_file, encoding="utf-8", errors="replace").read().strip()
                    if txt == "QUIT":
                        Gtk.main_quit()
                        return False
                    if txt:
                        self.msg_lbl.set_text(txt)
            except OSError:
                pass

        if self.duration > 0 and (time.monotonic() - self.start_time) >= self.duration:
            Gtk.main_quit()
            return False

        return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--title", default="Android 17 (Droidloom)")
    ap.add_argument("--message", default="Starting Android runtime...")
    ap.add_argument(
        "--hint",
        default="Select + Home: Control Panel   |   Start + Back: Exit to ES-DE",
    )
    ap.add_argument("--status-file", default="")
    ap.add_argument("--duration", type=float, default=0.0)
    ap.add_argument("--no-progress", action="store_true")
    args = ap.parse_args()

    signal.signal(signal.SIGTERM, lambda *_: GLib.idle_add(Gtk.main_quit))
    signal.signal(signal.SIGINT, lambda *_: GLib.idle_add(Gtk.main_quit))

    win = SplashWindow(
        title=args.title,
        message=args.message,
        hint=args.hint,
        status_file=args.status_file,
        duration=args.duration,
        show_progress=not args.no_progress,
    )
    win.show_all()
    Gtk.main()
    return 0


if __name__ == "__main__":
    sys.exit(main())

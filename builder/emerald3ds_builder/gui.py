"""The builder's window: pick the ROM (and the game language when the ROM
makes more than one), pick the SD card, Install."""

from __future__ import annotations

import queue
import sys
import tempfile
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from . import __version__, update
from .build import LANGUAGE_NAMES, Payload, build_pack, default_payload
from .errors import BuilderError
from .install import APP_DIR, find_sd_cards, install
from .rom import load_rom

TITLE = "Emerald 3DS Builder"


class App:
    def __init__(self, root: tk.Tk, payload: Payload):
        self.root = root
        self.payload = payload
        self.events: queue.Queue = queue.Queue()
        self.warnings: list[str] = []   # non-fatal, shown with the result (main thread only)
        self.busy = False
        root.title("%s %s" % (TITLE, __version__))
        root.resizable(False, False)
        frame = ttk.Frame(root, padding=16)
        frame.grid(sticky="nsew")

        ttk.Label(frame, text="Pokemon Emerald ROM (your own cartridge dump)").grid(
            row=0, column=0, columnspan=2, sticky="w")
        self.rom = tk.StringVar()
        ttk.Entry(frame, textvariable=self.rom, width=56).grid(row=1, column=0, sticky="we")
        ttk.Button(frame, text="Browse...", command=self.pick_rom).grid(row=1, column=1, padx=(8, 0))
        self.rom_status = ttk.Label(frame, text="")
        self.rom_status.grid(row=2, column=0, columnspan=2, sticky="w", pady=(2, 10))

        # The English ROM makes the English game and the Portuguese
        # translation: the player picks which (hidden for other ROMs).
        self.language_label = ttk.Label(frame, text="Game language")
        self.language_label.grid(row=3, column=0, sticky="w", pady=(0, 10))
        self.language = tk.StringVar()
        self.language_box = ttk.Combobox(frame, textvariable=self.language, state="readonly", width=30)
        self.language_box.grid(row=3, column=0, sticky="e", pady=(0, 10))
        self.language_codes: list[str] = []
        self.show_languages([])

        ttk.Label(frame, text="Install to (the root of your 3DS SD card)").grid(
            row=4, column=0, columnspan=2, sticky="w")
        self.sd = tk.StringVar()
        self.sd_box = ttk.Combobox(frame, textvariable=self.sd, width=53)
        self.sd_box.grid(row=5, column=0, sticky="we")
        ttk.Button(frame, text="Browse...", command=self.pick_sd).grid(row=5, column=1, padx=(8, 0))
        self.sd_status = ttk.Label(frame, text="")
        self.sd_status.grid(row=6, column=0, columnspan=2, sticky="w", pady=(2, 10))

        self.bar = ttk.Progressbar(frame, length=420, maximum=1000)
        self.bar.grid(row=7, column=0, columnspan=2, sticky="we")
        self.step = ttk.Label(frame, text="")
        self.step.grid(row=8, column=0, columnspan=2, sticky="w", pady=(2, 10))

        self.button = ttk.Button(frame, text="Install", command=self.start)
        self.button.grid(row=9, column=0, columnspan=2)
        ttk.Label(frame, text="The ROM never leaves this computer and is not copied; only the "
                              "generated data pack is written.", foreground="#555",
                  wraplength=460).grid(row=10, column=0, columnspan=2, pady=(12, 0))

        self.rom.trace_add("write", lambda *a: self.check_rom())
        self.sd.trace_add("write", lambda *a: self.check_sd())
        self.refresh_cards()
        root.after(100, self.poll)

    # -- inputs -------------------------------------------------------------
    def pick_rom(self):
        path = filedialog.askopenfilename(title="Pokemon Emerald ROM",
                                          filetypes=[("GBA ROM", "*.gba *.zip"), ("All files", "*.*")])
        if path:
            self.rom.set(path)

    def pick_sd(self):
        path = filedialog.askdirectory(title="SD card or output folder")
        if path:
            self.sd.set(path)

    def refresh_cards(self):
        cards = [str(c) for c in find_sd_cards()]
        self.sd_box["values"] = cards
        if cards and not self.sd.get():
            self.sd.set(cards[0])

    def check_rom(self):
        path = self.rom.get().strip()
        if not path:
            self.rom_status.config(text="", foreground="")
            return
        try:
            rom = load_rom(Path(path))
        except BuilderError as exc:
            self.rom_status.config(text="X  " + exc.message, foreground="#b00020")
            self.show_languages([])
            return
        self.rom_status.config(text="OK  %s - SHA-1 verified" % rom.title, foreground="#1b7a1b")
        self.show_languages(self.payload.languages(rom.sha1))

    def show_languages(self, codes: list[str]):
        """The game language choice, shown only when the ROM makes more than one."""
        self.language_codes = codes
        if len(codes) < 2:
            self.language.set("")
            self.language_label.grid_remove()
            self.language_box.grid_remove()
            return
        self.language_box["values"] = [LANGUAGE_NAMES.get(code, code) for code in codes]
        self.language_box.current(0)
        self.language_label.grid()
        self.language_box.grid()

    def chosen_language(self) -> str | None:
        index = self.language_box.current() if len(self.language_codes) > 1 else -1
        return self.language_codes[index] if index >= 0 else None

    def check_sd(self):
        path = Path(self.sd.get().strip()) if self.sd.get().strip() else None
        if path is None:
            self.sd_status.config(text="")
        elif (path / "Nintendo 3DS").is_dir():
            self.sd_status.config(text="OK  Nintendo 3DS SD card detected", foreground="#1b7a1b")
        elif path.is_dir():
            self.sd_status.config(text="This folder is not a 3DS SD card; the files will be written "
                                       "into it for you to copy.", foreground="#8a6d00")
        else:
            self.sd_status.config(text="X  Folder not found", foreground="#b00020")

    # -- work -----------------------------------------------------------------
    def start(self):
        if self.busy:
            return
        rom, sd = self.rom.get().strip(), self.sd.get().strip()
        if not rom or not sd:
            messagebox.showwarning(TITLE, "Choose the ROM and the destination first.")
            return
        dest = Path(sd) / APP_DIR
        if not messagebox.askokcancel(TITLE, "Emerald 3DS will be installed to:\n\n%s\n\nContinue?" % dest):
            return
        self.busy = True
        self.warnings = []
        self.button.state(["disabled"])
        threading.Thread(target=self.work, args=(Path(rom), Path(sd), self.chosen_language()),
                         daemon=True).start()

    def work(self, rom: Path, sd: Path, language: str | None):
        def progress(fraction, message):
            self.events.put(("progress", fraction, message))
        try:
            self.payload.check()
            with tempfile.TemporaryDirectory(prefix="emerald3ds-") as tmp:
                pak_path = Path(tmp) / "emerald3ds.pak"
                info = build_pack(rom, self.payload, pak_path, lambda f, m: progress(f * 0.9, m),
                                  need_executables=True, language=language)
                files = {exe.name: exe for exe in info["payload"].executables()}
                files["emerald3ds.pak"] = pak_path
                dest = install(sd, files, lambda f: progress(0.9 + 0.1 * f, "Copying to the SD card"),
                               warn=lambda message: self.events.put(("warning", message)))
            self.events.put(("done", str(dest)))
        except BuilderError as exc:
            self.events.put(("error", str(exc)))
        except Exception as exc:  # the player gets a message, never a traceback
            self.events.put(("error", "Unexpected error: %s" % exc))

    def poll(self):
        try:
            while True:
                event = self.events.get_nowait()
                if event[0] == "progress":
                    self.bar["value"] = int(event[1] * 1000)
                    self.step.config(text=event[2])
                elif event[0] == "warning":
                    self.warnings.append(event[1])
                elif event[0] == "done":
                    self.finish()
                    text = ("Done. Emerald 3DS is installed in\n%s\n\n"
                            "Start it from the Homebrew Launcher." % event[1])
                    if self.warnings:
                        messagebox.showwarning(TITLE, text + "\n\nWarning:\n" + "\n\n".join(self.warnings))
                    else:
                        messagebox.showinfo(TITLE, text)
                    self.warnings = []
                elif event[0] == "error":
                    self.finish()
                    messagebox.showerror(TITLE, event[1])
        except queue.Empty:
            pass
        self.root.after(100, self.poll)

    def finish(self):
        self.busy = False
        self.button.state(["!disabled"])
        self.step.config(text="")
        self.bar["value"] = 0


class StartupUpdate:
    """Look for a newer builder before collecting ROM/SD inputs, and ask.

    Without a click on Update nothing is downloaded, started or replaced.
    Tk is never used by a worker."""

    def __init__(self, root: tk.Tk, payload: Payload):
        self.root, self.payload = root, payload
        self.events: queue.Queue = queue.Queue()
        self.cancel = threading.Event()
        self.active = True
        self.restarting = False
        root.title(f"{TITLE} {__version__}")
        root.resizable(False, False)
        self.frame = ttk.Frame(root, padding=16)
        self.frame.grid(sticky="nsew")
        self.status = ttk.Label(self.frame, text="Checking for a newer builder…", wraplength=440)
        self.status.grid(row=0, column=0, pady=(0, 8), sticky="w")
        self.bar = ttk.Progressbar(self.frame, length=420, maximum=1000, mode="indeterminate")
        self.bar.grid(row=1, column=0, pady=(0, 12))
        self.bar.start()
        buttons = ttk.Frame(self.frame)
        buttons.grid(row=2, column=0)
        self.agree = ttk.Button(buttons, text="Update", command=self.accept)
        self.agree.grid(row=0, column=0, padx=(0, 8))
        self.agree.grid_remove()     # only once there is something to agree to
        self.skip = ttk.Button(buttons, text="Continue with this version", command=self.continue_current)
        self.skip.grid(row=0, column=1)
        self.offer: update.Offer | None = None
        ttk.Label(self.frame, text="An internet connection is optional. No ROM or SD card is needed to update.",
                  wraplength=440).grid(row=3, column=0, pady=(8, 0))
        root.protocol("WM_DELETE_WINDOW", self.close)
        threading.Thread(target=self.check, daemon=True).start()
        root.after(100, self.poll)

    def progress(self, message, fraction):
        self.events.put(("progress", message, fraction))

    def check(self):
        self.events.put(("found", *update.find_update(
            __version__, update.native_platform(), self.progress, cancel=self.cancel)))

    def ask(self, offer: update.Offer):
        """Show what would be installed and wait for the player's choice."""
        self.offer = offer
        self.bar.stop()
        self.bar.grid_remove()
        source = ("It was already downloaded and verified." if offer.from_cache else
                  "Download: %.0f MB from GitHub." % (offer.asset.size / 1e6))
        self.status.configure(text=(
            "Emerald 3DS Builder %s is available (this is %s).\n\n%s The new builder then opens by "
            "itself and replaces this one; this version is kept in a folder beside it."
            % (offer.asset.tag.removeprefix("v"), __version__, source)))
        self.skip.configure(text="Not now")
        self.agree.grid()

    def accept(self):
        """The only way into the download: the player pressed Update."""
        offer, self.offer = self.offer, None
        if not self.active or offer is None:
            return
        self.agree.grid_remove()
        self.skip.configure(text="Continue with this version")
        self.bar.grid()
        self.bar.start()
        threading.Thread(target=self.fetch, args=(offer,), daemon=True).start()

    def fetch(self, offer: update.Offer):
        self.events.put(("ready", *update.prepare(offer, self.progress, cancel=self.cancel)))

    def close(self):
        self.cancel.set()
        self.active = False
        self.root.destroy()

    def continue_current(self, status="Using the current builder"):
        if not self.active or self.restarting:
            return
        self.cancel.set()
        self.active = False
        self.bar.stop()
        self.frame.destroy()
        self.root.protocol("WM_DELETE_WINDOW", self.root.destroy)
        app = App(self.root, self.payload)
        # Avoid expanding the window on verbose network or filesystem errors.
        app.step.configure(text=status, wraplength=440)

    def restart(self, exe, tag):
        try:
            ok = update.handoff(exe, tag)
        except Exception:
            ok = False
        self.events.put(("restarted", ok))

    def poll(self):
        if not self.active:
            return
        try:
            while self.active:
                event = self.events.get_nowait()
                if event[0] == "progress":
                    _, msg, fraction = event
                    self.status.configure(text=msg)
                    if fraction is not None:
                        if str(self.bar["mode"]) != "determinate":
                            self.bar.stop()
                            self.bar.configure(mode="determinate")
                        self.bar["value"] = int(1000 * fraction)
                    elif str(self.bar["mode"]) != "indeterminate":
                        self.bar.configure(mode="indeterminate")
                        self.bar.start()
                elif event[0] == "found":
                    _, offer, status = event
                    if offer is None:
                        self.continue_current(status)
                    else:
                        self.ask(offer)
                elif event[0] == "ready":
                    _, exe, tag, status = event
                    if exe is None:
                        self.continue_current(status)
                    else:
                        self.restarting = True
                        self.skip.state(["disabled"])
                        self.status.configure(text=f"Starting the verified {tag} builder…")
                        threading.Thread(target=self.restart, args=(exe, tag), daemon=True).start()
                elif event[0] == "restarted":
                    self.restarting = False
                    if event[1]:
                        self.close()
                    else:
                        self.continue_current("Could not start the updated builder; using the current version.")
        except queue.Empty:
            pass
        if self.active:
            self.root.after(100, self.poll)


def clean_up_updates():
    update.clean_up(Path(sys.executable), __version__, update.cache_root())


def main(payload: Path | None = None) -> int:
    if update.enabled():
        try:
            update.hold_slot(Path(sys.executable), update.cache_root())
        except OSError:
            pass
    root = tk.Tk()
    bundled = Payload(payload or default_payload())
    marker = update.handoff_marker() if update.enabled() else None
    if marker is not None:
        app = App(root, bundled)
        request = update.take_replacement_request()
        # A restarted process acknowledges only after the GUI exists and the
        # event loop is ready. It must not recursively check for updates.
        def ready():
            try:
                update.signal_ready(marker, __version__)
                if request is not None:
                    outcomes = queue.Queue()
                    def promote():
                        try:
                            message = update.promote_original(
                                request, Path(sys.executable), __version__,
                                update.native_platform(), update.cache_root())
                        except Exception:
                            message = "Updated builder is running from the cache; see the original folder for rollback."
                        outcomes.put(message)
                        clean_up_updates()
                    # Do not interrupt a directory transaction when the GUI closes.
                    threading.Thread(target=promote, daemon=False).start()
                    def show_outcome():
                        try:
                            message = outcomes.get_nowait()
                        except queue.Empty:
                            root.after(200, show_outcome)
                            return
                        if not app.busy:
                            app.step.configure(text=message, wraplength=440)
                    root.after(200, show_outcome)
                else:
                    threading.Thread(target=clean_up_updates, daemon=True).start()
            except OSError:
                root.destroy()
        root.after_idle(ready)
    elif payload is None and update.enabled():
        threading.Thread(target=clean_up_updates, daemon=True).start()
        StartupUpdate(root, bundled)
    else:
        App(root, bundled)
    root.mainloop()
    return 0

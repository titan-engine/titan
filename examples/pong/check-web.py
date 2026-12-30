#!/usr/bin/env python3
"""Plays Pong in a headless browser, to check that it works there.

The menu has to appear, the space key has to start a match, and there must be no errors in the
console. To run this locally, with Trunk and either Chrome or Chromium installed:

    cd examples/pong && trunk build --release && python3 check-web.py

It checks `dist`, or the folder given as an argument. It only needs Python's standard library, so
there is nothing to install in CI.
"""

import contextlib
import functools
import http.server
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

# In seconds, for everything together. Only failures take this long.
TIMEOUT = 60

# The same as in src/lib.rs. Both the menu and a match use all of them.
COLORS = {
    "BACKGROUND": [24, 26, 38],
    "FOREGROUND": [236, 238, 246],
    "DIMMED": [78, 84, 112],
    "ACCENT": [255, 176, 59],
}

FIND_CANVAS = """() => {
    const canvas = document.querySelector("canvas");
    if (!canvas) return null;
    const { x, y, width, height } = canvas.getBoundingClientRect();
    return width && height ? { x, y, width, height, scale: 1 } : null;
}"""

# The browser decodes its own screenshots, because Python can't do that without a library.
FIND_MISSING_COLORS = """async (png, colors) => {
    const response = await fetch("data:image/png;base64," + png);
    const image = await createImageBitmap(await response.blob());
    const context = new OffscreenCanvas(image.width, image.height).getContext("2d");
    context.drawImage(image, 0, 0);
    const { data } = context.getImageData(0, 0, image.width, image.height);
    const found = new Set();
    for (let i = 0; i < data.length; i += 4) found.add(data.slice(i, i + 3).join());
    return Object.keys(colors).filter((name) => !found.has(colors[name].join()));
}"""


class Browser:
    """A headless browser with one page, controlled through the Chrome DevTools Protocol."""

    def __init__(self, profile, log):
        # GitHub's runners have both, but Ubuntu only lets the packaged Chrome use its sandbox.
        program = shutil.which("google-chrome") or shutil.which("chromium")
        if not program:
            sys.exit("Install Chrome or Chromium first.")
        self.errors = []
        self.session = {}
        self.last_id = 0
        self.unread = b""

        # The browser reads commands from file descriptor 3, and answers on 4.
        commands, self.commands = os.pipe()
        self.messages, messages = os.pipe()
        self.process = subprocess.Popen(
            ["bash", "-c", f'exec "$@" 3<&{commands} 4>&{messages}', "bash", program]
            + ["--headless", "--remote-debugging-pipe", f"--user-data-dir={profile}"]
            + ["--disable-background-networking", "--disable-component-update"]
            # Never use a GPU, so that this does the same everywhere, and don't convert colors.
            + ["--disable-gpu", "--force-color-profile=srgb", "about:blank"],
            pass_fds=(commands, messages),
            stdout=log,
            stderr=log,
            # Being killed leaves temporary files behind, so keep them in the profile.
            env={**os.environ, "TMPDIR": profile},
            start_new_session=True,
        )
        os.close(commands)
        os.close(messages)

    def close(self):
        # The profile gets deleted anyway, so the browser doesn't have to exit cleanly.
        os.killpg(self.process.pid, signal.SIGKILL)
        self.process.wait()

    def open(self, url):
        targets = self.send("Target.getTargets")["targetInfos"]
        page = next(target["targetId"] for target in targets if target["type"] == "page")
        self.session = self.send("Target.attachToTarget", targetId=page, flatten=True)
        self.send("Runtime.enable")
        self.send("Log.enable")
        self.send("Page.navigate", url=url)

    def send(self, method, **params):
        """Sends a command and returns its result, while collecting errors from the console."""
        self.last_id += 1
        command = {"id": self.last_id, "method": method, "params": params, **self.session}
        # If the browser is gone, reading its answer fails with a better message.
        with contextlib.suppress(BrokenPipeError):
            os.write(self.commands, json.dumps(command).encode() + b"\0")
        while True:
            message = self.receive()
            if "method" in message:
                self.collect_error(message["method"], message["params"])
            elif message["id"] == self.last_id:
                if "error" in message:
                    raise RuntimeError(f"{method} failed: {message['error']}")
                return message["result"]

    def receive(self):
        while b"\0" not in self.unread:
            data = os.read(self.messages, 1 << 20)
            if not data:
                raise RuntimeError("The browser quit.")
            self.unread += data
        message, self.unread = self.unread.split(b"\0", 1)
        return json.loads(message)

    def collect_error(self, event, params):
        if event == "Runtime.exceptionThrown":
            details = params["exceptionDetails"]
            self.errors.append(details.get("exception", {}).get("description", details["text"]))
        elif event == "Runtime.consoleAPICalled" and params["type"] in ("error", "assert"):
            values = [arg.get("value", arg.get("description")) for arg in params["args"]]
            self.errors.append(" ".join(map(str, values)))
        elif event == "Log.entryAdded" and params["entry"]["level"] == "error":
            text, url = params["entry"]["text"], params["entry"].get("url", "")
            # Browsers ask for this icon on their own, and Pong doesn't have one.
            if not url.endswith("/favicon.ico"):
                self.errors.append(f"{text} {url}")

    def call(self, function, *args):
        """Calls a JavaScript function on the page."""
        code = f"({function})({', '.join(map(json.dumps, args))})"
        options = {"awaitPromise": True, "returnByValue": True}
        reply = self.send("Runtime.evaluate", expression=code, **options)
        if "exceptionDetails" in reply:
            raise RuntimeError(f"The check itself failed: {reply['exceptionDetails']}")
        return reply["result"].get("value")


def look(browser, menu):
    """Returns a picture of the canvas, and what is wrong with it."""
    canvas = browser.call(FIND_CANVAS)
    if not canvas:
        return None, "There is no visible canvas."
    picture = browser.send("Page.captureScreenshot", clip=canvas)["data"]
    if missing := browser.call(FIND_MISSING_COLORS, picture, COLORS):
        return picture, f"The canvas doesn't show these colors: {', '.join(missing)}."
    if picture == menu:
        return picture, "The space key doesn't change the picture."
    return picture, None


def wait_for_game(browser, menu=None):
    """Waits until the canvas shows the game, and something else than `menu`."""
    while True:
        picture, browser.problem = look(browser, menu)
        if browser.errors:
            raise RuntimeError("There are errors in the console.")
        if not browser.problem:
            return picture
        time.sleep(0.05)


def play(browser, url):
    browser.problem = "The browser didn't open the page."
    browser.open(url)
    menu = wait_for_game(browser)
    # The key stays down, so that the game can't miss it.
    browser.send("Input.dispatchKeyEvent", type="keyDown", code="Space", windowsVirtualKeyCode=32)
    wait_for_game(browser, menu)


def time_out(*_):
    raise TimeoutError(f"Gave up after {TIMEOUT} seconds.")


class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass


def main():
    dist = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).with_name("dist")
    if not (dist / "index.html").exists():
        sys.exit(f"There is no page in {dist}, build it with Trunk first.")
    handler = functools.partial(Handler, directory=dist)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()

    with (
        tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile,
        tempfile.TemporaryFile("w+") as log,
    ):
        browser = Browser(profile, log)
        signal.signal(signal.SIGALRM, time_out)
        signal.alarm(TIMEOUT)
        try:
            play(browser, f"http://127.0.0.1:{server.server_port}/")
        except (RuntimeError, TimeoutError) as error:
            log.seek(0)
            details = [browser.problem, *browser.errors, "Output of the browser:", log.read()]
            sys.exit("\n".join([f"Pong doesn't work. {error}", *filter(None, details)]))
        finally:
            signal.alarm(0)
            browser.close()
    print("Pong works.")


if __name__ == "__main__":
    main()

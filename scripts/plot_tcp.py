#!/usr/bin/env python3
"""Plot newline-delimited floating point values read from a TCP server.

The plot behaves like an oscilloscope: it only shows the last ``--window``
seconds, with time always advancing towards the present on the x-axis.

Example:
    python3 scripts/plot_tcp.py 4001
    python3 scripts/plot_tcp.py 4001 --host 127.0.0.1 --window 5
"""

from __future__ import annotations

import argparse
import math
import socket
import sys
import threading
import time
from collections import deque
from dataclasses import dataclass
from datetime import datetime

import matplotlib.animation as animation
import matplotlib.dates as mdates
import matplotlib.pyplot as plt


@dataclass(frozen=True)
class Sample:
    timestamp: float  # seconds since the Unix epoch, when the value arrived
    value: float


class TcpSampleReader:
    """Reads values from a TCP server in a background thread.

    Received samples are stored in a time-bounded deque so memory usage stays
    constant regardless of how long the program runs.
    """

    def __init__(
        self,
        host: str,
        port: int,
        window: float,
        reconnect: bool = True,
    ) -> None:
        self._host = host
        self._port = port
        self._window = window
        self._reconnect = reconnect
        self._stop = threading.Event()
        self._lock = threading.Lock()
        self._samples: deque[Sample] = deque()
        self._connected = False
        self._thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._thread.join(timeout=2.0)

    def snapshot(self) -> list[Sample]:
        cutoff = time.time() - self._window
        with self._lock:
            while self._samples and self._samples[0].timestamp < cutoff:
                self._samples.popleft()
            return list(self._samples)

    @property
    def connected(self) -> bool:
        with self._lock:
            return self._connected

    def _run(self) -> None:
        while not self._stop.is_set():
            try:
                self._read_once()
            except (OSError, ConnectionError) as exc:
                if not self._stop.is_set():
                    print(f"connection error: {exc}", file=sys.stderr)
            finally:
                with self._lock:
                    self._connected = False

            if not self._reconnect or self._stop.is_set():
                break
            self._stop.wait(1.0)

    def _read_once(self) -> None:
        with socket.create_connection(
            (self._host, self._port), timeout=5.0
        ) as sock:
            sock.settimeout(1.0)
            with self._lock:
                self._connected = True

            buffer = b""
            while not self._stop.is_set():
                try:
                    chunk = sock.recv(4096)
                except TimeoutError:
                    continue

                if not chunk:
                    return

                buffer += chunk
                *lines, buffer = buffer.split(b"\n")
                for line in lines:
                    self._handle_line(line)

    def _handle_line(self, raw: bytes) -> None:
        text = raw.strip()
        if not text:
            return
        try:
            value = float(text)
        except ValueError:
            print(f"ignoring non-numeric value: {text!r}", file=sys.stderr)
            return
        if not math.isfinite(value):
            return

        # Timestamp as soon as the complete line has been received.
        sample = Sample(timestamp=time.time(), value=value)
        with self._lock:
            self._samples.append(sample)


def _percentile(sorted_values: list[float], fraction: float) -> float:
    """Linear-interpolated percentile of an already sorted list."""
    if len(sorted_values) == 1:
        return sorted_values[0]
    position = fraction * (len(sorted_values) - 1)
    lower = math.floor(position)
    upper = math.ceil(position)
    if lower == upper:
        return sorted_values[lower]
    weight = position - lower
    return sorted_values[lower] * (1.0 - weight) + sorted_values[upper] * weight


def estimate_frequency(samples: list[Sample], max_edges: int = 6) -> float | None:
    """Estimate the frequency of a periodic signal from its rising edges.

    Works for sine, triangle and square waves: the threshold is the midpoint
    between the signal's low and high levels, and a hysteresis band avoids
    counting noise as extra edges. The newest ``max_edges`` rising edges are
    used, so a slowly drifting frequency is tracked rather than averaged over
    the whole visible window.
    """
    if len(samples) < 4:
        return None
    if samples[-1].timestamp - samples[0].timestamp < 0.1:
        return None

    values = sorted(s.value for s in samples)
    low = _percentile(values, 0.05)
    high = _percentile(values, 0.95)
    span = high - low
    if span <= 0.0:
        return None

    threshold = (low + high) / 2.0
    hysteresis = span * 0.1

    crossings: list[float] = []
    previous = samples[0]
    is_high = previous.value >= threshold
    for current in samples[1:]:
        if not is_high and current.value >= threshold + hysteresis:
            # Interpolate the time at which the signal crossed the midpoint.
            delta = current.value - previous.value
            if delta > 0.0:
                ratio = (threshold - previous.value) / delta
                ratio = min(max(ratio, 0.0), 1.0)
                crossings.append(
                    previous.timestamp
                    + ratio * (current.timestamp - previous.timestamp)
                )
            else:
                crossings.append(current.timestamp)
            is_high = True
        elif is_high and current.value <= threshold - hysteresis:
            is_high = False
        previous = current

    recent = crossings[-max_edges:]
    if len(recent) < 2:
        return None
    elapsed = recent[-1] - recent[0]
    if elapsed <= 0.0:
        return None
    return (len(recent) - 1) / elapsed


class Oscilloscope:
    """Real-time oscilloscope-style plot of the last ``window`` seconds."""

    def __init__(self, reader: TcpSampleReader, window: float, title: str) -> None:
        self._reader = reader
        self._window = window
        self._title = title
        self._frequency: float | None = None
        self._last_print = 0.0

        self._fig, self._ax = plt.subplots()
        self._ax.set_title(title)
        self._ax.set_xlabel("Time received")
        self._ax.set_ylabel("Value")
        self._ax.grid(True, linestyle=":", alpha=0.5)

        (self._line,) = self._ax.plot([], [], linewidth=1.5, color="tab:blue")
        self._status = self._ax.text(
            0.99,
            0.99,
            "",
            transform=self._ax.transAxes,
            ha="right",
            va="top",
            fontsize=9,
            color="gray",
        )

        locator = mdates.AutoDateLocator()
        self._ax.xaxis.set_major_locator(locator)
        self._ax.xaxis.set_major_formatter(mdates.DateFormatter("%H:%M:%S"))
        self._fig.autofmt_xdate()

        self._anim = animation.FuncAnimation(
            self._fig,
            self._update,
            interval=50,
            blit=False,
            cache_frame_data=False,
        )

    def show(self) -> None:
        plt.show()

    def _update(self, _frame: int) -> tuple:
        now = time.time()
        samples = self._reader.snapshot()

        if samples:
            times = [datetime.fromtimestamp(s.timestamp) for s in samples]
            values = [s.value for s in samples]
            self._line.set_data(times, values)

            y_min, y_max = min(values), max(values)
            if math.isclose(y_min, y_max):
                pad = max(abs(y_min) * 0.1, 1.0)
            else:
                pad = (y_max - y_min) * 0.1
            self._ax.set_ylim(y_min - pad, y_max + pad)

            self._frequency = estimate_frequency(samples)
        else:
            self._line.set_data([], [])
            self._ax.set_ylim(-1.0, 1.0)
            self._frequency = None

        if self._frequency is not None and now - self._last_print >= 1.0:
            print(f"frequency: {self._frequency:.3f} Hz", flush=True)
            self._last_print = now

        self._ax.set_xlim(
            datetime.fromtimestamp(now - self._window),
            datetime.fromtimestamp(now),
        )

        state = "connected" if self._reader.connected else "disconnected"
        if self._frequency is None:
            frequency_text = "f = measuring..."
        else:
            frequency_text = f"f = {self._frequency:.3f} Hz"
        self._status.set_text(
            f"{state} | {len(samples)} samples | {frequency_text}"
        )
        return (self._line, self._status)


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Read newline-delimited doubles from a TCP server and plot "
        "them in real time, keeping only the last N seconds visible."
    )
    parser.add_argument("port", type=int, help="TCP port to connect to")
    parser.add_argument(
        "--host", default="127.0.0.1", help="server host (default: 127.0.0.1)"
    )
    parser.add_argument(
        "--window",
        type=float,
        default=10.0,
        metavar="SECONDS",
        help="length of the visible time window in seconds (default: 10)",
    )
    parser.add_argument(
        "--no-reconnect",
        action="store_true",
        help="exit instead of retrying when the connection is lost",
    )
    args = parser.parse_args(argv)

    if not 0 < args.port < 65536:
        parser.error("port must be between 1 and 65535")
    if args.window <= 0:
        parser.error("--window must be positive")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)

    reader = TcpSampleReader(
        host=args.host,
        port=args.port,
        window=args.window,
        reconnect=not args.no_reconnect,
    )
    reader.start()

    scope = Oscilloscope(
        reader=reader,
        window=args.window,
        title=f"TCP {args.host}:{args.port} - last {args.window:g}s",
    )

    try:
        scope.show()
    except KeyboardInterrupt:
        pass
    finally:
        reader.stop()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

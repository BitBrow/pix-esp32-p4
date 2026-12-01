"""Animate the USB desktop for 30 s and measure submitted frames over UART.

Run on the Windows host with Python, pyserial and pywin32 installed.
"""
import argparse
import ctypes
import re
import threading
import time
import tkinter as tk

import serial
import win32api


def usb_work_area():
    for index in range(64):
        try:
            adapter = win32api.EnumDisplayDevices(None, index)
        except win32api.error:
            break
        is_esp_display = re.search(r"VID_303A&PID_298[67](?![0-9A-F])", adapter.DeviceID, re.I)
        if not is_esp_display or not adapter.StateFlags & 1:
            continue
        for monitor, _, _ in win32api.EnumDisplayMonitors():
            info = win32api.GetMonitorInfo(monitor)
            if info["Device"] == adapter.DeviceName and not info["Flags"] & 1:
                return info["Work"]
    raise RuntimeError("The ESP32-P4 must be enabled as an additional extended display.")


def animate(left, top):
    window = tk.Tk()
    window.title("ESP32-P4 / USB motion test")
    window.geometry(f"600x650{left + 50:+d}{top + 100:+d}")
    canvas = tk.Canvas(window, bg="#192b42", highlightthickness=0)
    canvas.pack(fill="both", expand=True)
    canvas.create_text(40, 60, anchor="w", text="USB desktop motion test",
                       font=("Segoe UI", 24), fill="white")
    for x in range(50, 560, 20):
        canvas.create_line(x, 130, x, 565, fill="#304961")
    circles = [canvas.create_oval(1, 1, 2, 2, fill=color, outline="")
               for color in ("#66e6b0", "#f9c56b", "#87bbfa")]
    start = time.perf_counter()

    def update():
        elapsed = time.perf_counter() - start
        for index, circle in enumerate(circles):
            x = 35 + abs(((elapsed * (224 + 40 * index) + 80 * index) % 928) - 464)
            y = 180 + 128 * index
            canvas.coords(circle, x, y, x + 35, y + 35)
        if elapsed < 30:
            window.after(5, update)
        else:
            window.destroy()

    update()
    window.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="Windows UART port, e.g. COM12")
    args = parser.parse_args()
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    left, top, _, _ = usb_work_area()
    port = serial.Serial(port=None, baudrate=115200, timeout=0.2)
    port.port = args.port
    port.dtr = port.rts = False
    samples = []
    stop = threading.Event()

    def read_counts():
        while not stop.is_set():
            line = port.readline().decode("ascii", "replace").strip()
            if line:
                print(line, flush=True)
                match = re.search(r"\((\d+)\) desktop: presented=(\d+)", line)
                if match:
                    samples.append(tuple(map(int, match.groups())))

    with port:
        reader = threading.Thread(target=read_counts)
        reader.start()
        try:
            animate(left, top)
        finally:
            stop.set()
            reader.join()
    if len(samples) < 4:
        raise RuntimeError("Too few board frame counters for a steady-state measurement.")
    start_ms, first = samples[1]  # Discard display wake-up and the first partial interval.
    end_ms, last = samples[-1]
    if any(t1 <= t0 or n1 <= n0 for (t0, n0), (t1, n1) in zip(samples, samples[1:])):
        raise RuntimeError("Board counters restarted during the run.")
    print(f"Submitted frames per second: {(last - first) * 1000 / (end_ms - start_ms):.2f}")


if __name__ == "__main__":
    main()

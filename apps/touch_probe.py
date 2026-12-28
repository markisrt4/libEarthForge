#!/usr/bin/env python3
"""Interactive XInput2 qualification; requires Tk and an XInput2-enabled EarthForge."""

import argparse
import math
import tkinter as tk
from collections import Counter

import earthforge as ef


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--seconds",
        type=int,
        default=0,
        help="Automatically exit after this many seconds (0: manual)",
    )
    args = parser.parse_args()
    if args.seconds < 0:
        parser.error("--seconds must be nonnegative")
    if not ef.xinput2_available:
        parser.error("Rebuild EarthForge with EARTHFORGE_ENABLE_XINPUT2=ON")
    root = tk.Tk()
    root.title("EarthForge Multitouch Qualification")
    root.geometry("700x500")
    canvas = tk.Canvas(root, bg="#182230")
    canvas.pack(fill="both", expand=True)
    label = canvas.create_text(
        350, 220, fill="white", font=("Sans", 16), text="Perform pan, pinch, rotation and tilt"
    )
    root.update()
    source = ef.XInput2TouchSource(canvas.winfo_id())
    recognizer = ef.GestureRecognizer()
    counts: Counter[str] = Counter()
    peak = 0
    totals = [0.0] * 5

    def mouse(_event: tk.Event) -> None:
        counts["Tk mouse"] += 1

    for sequence in ("<ButtonPress-1>", "<B1-Motion>", "<ButtonRelease-1>"):
        canvas.bind(sequence, mouse)

    def poll(touch_source: ef.XInput2TouchSource) -> None:
        nonlocal peak, poll_id
        for event in touch_source.poll():
            counts[str(event.phase)] += 1
            delta = recognizer.update(event)
            peak = max(peak, recognizer.contact_count())
            values = (
                delta.right,
                delta.up,
                delta.zoom,
                math.degrees(delta.rotation),
                math.degrees(delta.pitch),
            )
            for i, value in enumerate(values):
                totals[i] += abs(value)
        canvas.coords(label, canvas.winfo_width() / 2, canvas.winfo_height() / 2)
        canvas.itemconfigure(
            label,
            text=(
                f"Contacts: {recognizer.contact_count()}\n"
                f"Peak contacts: {peak}\n\n"
                f"Pan: {totals[0]:.1f}, {totals[1]:.1f}\n"
                f"Zoom: {totals[2]:.3f}\n"
                f"Rotation: {totals[3]:.1f} degrees\n"
                f"Tilt: {totals[4]:.1f} degrees\n"
                f"Tk mouse events: {counts['Tk mouse']}\n\n"
                "Escape to finish"
            ),
        )
        poll_id = root.after(16, poll, touch_source)

    root.protocol("WM_DELETE_WINDOW", root.quit)
    root.bind("<Escape>", lambda _event: root.quit())
    poll_id = root.after(16, poll, source)
    if args.seconds:
        root.after(args.seconds * 1000, root.quit)
    root.mainloop()
    root.after_cancel(poll_id)
    print("===== Touch qualification =====")
    print("Event counts:", dict(counts))
    print("Tk mouse events:", counts["Tk mouse"])
    print("Peak contacts:", peak)
    print("Remaining contacts:", recognizer.contact_count())
    for name, value in zip(("Pan X", "Pan Y", "Zoom", "Rotation", "Tilt"), totals, strict=True):
        print(f"{name}: {value:.3f}")
    del source
    root.destroy()
    print("Shutdown: PASS")


if __name__ == "__main__":
    main()

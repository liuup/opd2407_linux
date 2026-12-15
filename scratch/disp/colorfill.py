#!/usr/bin/env python3
# fullscreen solid colour (or pattern) window for display debugging: colorfill.py RRGGBB [seconds]
import sys, gi
gi.require_version('Gtk', '3.0')
from gi.repository import Gtk, GLib
c = sys.argv[1]; t = float(sys.argv[2]) if len(sys.argv) > 2 else 30
r, g, b = (int(c[i:i+2], 16) / 255 for i in (0, 2, 4))
w = Gtk.Window(); w.fullscreen(); w.set_keep_above(True)
da = Gtk.DrawingArea(); w.add(da)
def draw(_, cr):
    cr.set_source_rgb(r, g, b); cr.paint()
da.connect('draw', draw)
w.connect('destroy', Gtk.main_quit); w.show_all()
GLib.timeout_add(int(t * 1000), Gtk.main_quit)
Gtk.main()

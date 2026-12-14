"""Finder layout read by dmgbuild."""
import os.path

app = defines["app"]
files = [app]
symlinks = {"Applications": "/Applications"}
icon_locations = {"Orbit Studio.app": (160, 188), "Applications": (480, 188)}
icon = os.path.join(app, "Contents", "Resources", "OrbitPlanet.icns")
background = defines["background"]
window_rect = ((180, 160), (640, 360))
default_view = "icon-view"
show_toolbar = show_status_bar = show_sidebar = show_pathbar = False
icon_size = 112
text_size = 14
format = "ULFO"

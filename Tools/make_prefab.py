#!/usr/bin/env python3
"""Writes Prefabs/Web Browser.catprefab (+ .catprefabasset): a browser window for world space.

    python3 Tools/make_prefab.py        (from the package folder)

Layout, in canvas pixels (Y up, 0, 0 the canvas's centre):
  Window   a world canvas: the toolbar on top, the page, a bar under it to move it by
  Keyboard a world canvas tilted under the window: KeyCount keys the script lays out

Names matter: WebBrowserWindow finds everything by name. IDs are fixed (seeded), so the
prefab regenerates the same.
"""
import os
import random

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PREFAB_HANDLE = 7340591236548021001  # (the scripts know it: WebBrowserWindow.h kWindowPrefab)

PAGE_W, PAGE_H = 1280, 720
TOOLBAR_H, HANDLE_H = 64, 28
WINDOW_W, WINDOW_H = PAGE_W, PAGE_H + TOOLBAR_H + HANDLE_H
WINDOW_PPU = 1400.0  # 1280 px: 0.91 m
KEYBOARD_W, KEYBOARD_H, KEYBOARD_PPU = 1120, 400, 1600.0
KEY_COUNT = 56

rng = random.Random(0xCA7B0A5)


def new_id():
    return rng.getrandbits(63)


def fmt(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        return repr(round(v, 6))
    if isinstance(v, (list, tuple)):
        return "[" + ", ".join(fmt(x) for x in v) + "]"
    if isinstance(v, str):
        return '"' + v.replace('"', '\\"') + '"'
    return str(v)


class Entity:
    def __init__(self, name, active=True):
        self.id = new_id()
        self.name = name
        self.active = active
        self.position = [0.0, 0.0, 0.0]
        self.rotation = [0.0, 0.0, 0.0]
        self.components = []  # (name, [(key, value)])
        self.scripts = []  # (class name)
        self.children = []

    def add(self, name, **fields):
        self.components.append((name, list(fields.items())))
        return self

    def child(self, e):
        self.children.append(e)
        return e

    def write(self, out, indent, parent):
        p = " " * indent
        q = p + "  "
        out.append(f"{p}- Entity: {self.id}")
        out.append(f"{q}TagComponent:\n{q}  Tag: None")
        out.append(f"{q}LayerComponent:\n{q}  Layer: Default\n{q}  RenderLayers: 1")
        out.append(f"{q}NameComponent:\n{q}  Name: {fmt(self.name)}")
        a = fmt(self.active)
        out.append(f"{q}ObjectStateComponent:\n{q}  Locked: false\n{q}  SelfLocked: false\n{q}  HierarchyLocked: false\n"
                   f"{q}  Active: {a}\n{q}  SelfActive: {a}\n{q}  HierarchyActive: true")
        out.append(f"{q}TransformComponent:\n{q}  LocalPosition: {fmt(self.position)}\n{q}  LocalRotation: {fmt(self.rotation)}\n"
                   f"{q}  LocalScale: [1, 1, 1]")
        for name, fields in self.components:
            out.append(f"{q}{name}:")
            for k, v in fields:
                out.append(f"{q}  {k}: {fmt(v)}")
        if self.scripts:
            out.append(f"{q}ScriptComponentContainer:")
            for cls in self.scripts:
                out.append(f"{q}  - ScriptComponent:\n{q}      ScriptID: {fnv(cls)}\n{q}      ClassName: {cls}\n{q}      Fields:\n{q}        []")
        out.append(f"{q}RelationshipComponent:\n{q}  ParentID: {parent}")
        if self.children:
            out.append(f"{q}  Children:")
            for c in self.children:
                c.write(out, indent + 4, self.id)
        else:
            out.append(f"{q}  Children:\n{q}    []")


def fnv(name):
    h = 2166136261
    for c in name.encode() + b"\0":
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


def canvas(e, w, h, ppu):
    return e.add("CanvasComponent", RenderMode=1, SortOrder=0, RenderCamera=0, WorldSize=[w, h], PixelsPerUnit=ppu,
                 ScaleMode=0, ScaleFactor=1, ReferenceResolution=[1920, 1080], ScreenMatchMode=0, MatchWidthOrHeight=0.5)


def rect(e, x, y, w, h):
    return e.add("RectTransformComponent", AnchorPreset=4, AnchorMin=[0.5, 0.5], AnchorMax=[0.5, 0.5], Pivot=[0.5, 0.5],
                 Position=[float(x), float(y)], Size=[float(w), float(h)], Rotation=0)


def panel(name, x, y, w, h, color, active=True):
    e = Entity(name, active)
    rect(e, x, y, w, h)
    e.add("PanelComponent", Color=color, Texture=0, RaycastTarget=True, Atlas=0, AtlasRegion="")
    return e


def label(text, size=26, color=(0.92, 0.94, 0.98, 1.0), align=1):
    e = Entity("Label")
    e.add("RectTransformComponent", AnchorPreset=9, AnchorMin=[0, 0], AnchorMax=[1, 1], Pivot=[0.5, 0.5], Position=[0.0, 0.0],
          Size=[-12.0, 0.0], Rotation=0)
    e.add("TextComponent", Text=text, Font=0, FontSize=size, AutoSize=False, MinFontSize=10, MaxFontSize=72, Color=list(color),
          Alignment=align, VerticalAlignment=1, Wrap=False, LineSpacing=1, CharacterSpacing=0, RaycastTarget=False)
    return e


def button(name, text, x, y, w, h):
    b = panel(name, x, y, w, h, [0.22, 0.25, 0.31, 1.0])
    b.child(label(text))
    return b


root = Entity("Web Browser")
root.scripts.append("WebBrowserWindow")

window = root.child(Entity("Window"))
canvas(window, WINDOW_W, WINDOW_H, WINDOW_PPU)
top = WINDOW_H / 2
bar_y = top - TOOLBAR_H / 2
window.child(panel("Toolbar", 0, bar_y, WINDOW_W, TOOLBAR_H, [0.10, 0.11, 0.14, 1.0]))
left = -WINDOW_W / 2
window.child(button("Button: Back", "<", left + 36, bar_y, 56, 48))
window.child(button("Button: Forward", ">", left + 100, bar_y, 56, 48))
window.child(button("Button: Reload", "R", left + 164, bar_y, 56, 48))
address = window.child(panel("Address", -24, bar_y, 816, 48, [0.17, 0.19, 0.24, 1.0]))
address.child(label("", 24, align=0))
right = WINDOW_W / 2
window.child(button("Button: Keyboard", "Keys", right - 196, bar_y, 88, 48))
window.child(button("Button: New", "+", right - 112, bar_y, 56, 48))
window.child(button("Button: Close", "X", right - 44, bar_y, 56, 48))
page_y = top - TOOLBAR_H - PAGE_H / 2
window.child(panel("Page", 0, page_y, PAGE_W, PAGE_H, [1.0, 1.0, 1.0, 1.0]))
window.child(panel("Handle", 0, -WINDOW_H / 2 + HANDLE_H / 2, 360, 16, [0.55, 0.58, 0.64, 0.9]))

keyboard = root.child(Entity("Keyboard", active=False))
keyboard.position = [0.0, -WINDOW_H / 2 / WINDOW_PPU - 0.16, 0.14]
keyboard.rotation = [-0.6, 0.0, 0.0]  # (tilted back, toward someone standing in front)
canvas(keyboard, KEYBOARD_W, KEYBOARD_H, KEYBOARD_PPU)
keyboard.child(panel("Backing", 0, 0, KEYBOARD_W, KEYBOARD_H, [0.08, 0.09, 0.11, 0.95]))
for i in range(KEY_COUNT):
    key = keyboard.child(panel(f"Key {i}", 0, 0, 80, 64, [0.22, 0.25, 0.31, 1.0]))
    key.child(label("", 28))

out = ["Prefab: CatEngine Prefab", "Entities:"]
root.write(out, 2, 0)
os.makedirs(os.path.join(ROOT, "Prefabs"), exist_ok=True)
with open(os.path.join(ROOT, "Prefabs", "Web Browser.catprefab"), "w") as f:
    f.write("\n".join(out) + "\n")
with open(os.path.join(ROOT, "Prefabs", "Web Browser.catprefabasset"), "w") as f:
    f.write(f"Handle: {PREFAB_HANDLE}\nName: Web Browser\nFilePath: Packages/WebBrowser/Prefabs/Web Browser.catprefabasset\n"
            "SourceFilePath: Packages/WebBrowser/Prefabs/Web Browser.catprefab\nType: Prefab\nVersion: 1")
print("wrote Prefabs/Web Browser.catprefab")

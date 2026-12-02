#!/usr/bin/env python3
"""Writes the package's prefabs (run from anywhere):

  Prefabs/Web Browser.catprefab                   the Web Browser UI element (any canvas)
  Addons/XRBrowser/Prefabs/XR Browser.catprefab   the XR Browser addon's window: the same element
                                                  on a world canvas, a bar to move it by, and the
                                                  keyboard on a canvas of its own, tilted

Both are built from the same pieces, so the element and the XR window stay alike. Names and
actions matter: the scripts find their parts by them. IDs are seeded: the output is the same
every run.
"""
import os
import random

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ELEMENT_HANDLE = 7340591236548021001  # (WebBrowser.h kElementPrefab)
XR_HANDLE = 7340591236548021002

PAGE_W, PAGE_H, TOOLBAR_H = 1280, 720, 64
ELEMENT_W, ELEMENT_H = PAGE_W, PAGE_H + TOOLBAR_H
KEYBOARD_W, KEYBOARD_H, KEY_COUNT = 1120, 400, 56
XR_HANDLE_H, XR_PPU, XR_KEYBOARD_PPU = 28, 1400.0, 1600.0

rng = random.Random(0xCA7B0A5)


def fnv(name):
    h = 2166136261
    for c in name.encode() + b"\0":
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


def fmt(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        return repr(round(v, 6))
    if isinstance(v, (list, tuple)):
        return "[" + ", ".join(fmt(x) for x in v) + "]"
    if isinstance(v, str):
        return '"' + v.replace("\\", "\\\\").replace('"', '\\"') + '"'
    return str(v)


class Field:
    """A script field's value as the scene format stores it."""

    def __init__(self, type_name, size, value):
        self.type_name, self.size, self.value = type_name, size, value


def field(value):
    if isinstance(value, bool):
        return Field("Bool", 1, value)
    if isinstance(value, str):
        return Field("String", 32, value)
    raise TypeError(value)


def prefab_field(handle):
    return Field("Prefab", 8, handle)


class Entity:
    def __init__(self, name, active=True):
        self.id = rng.getrandbits(63)
        self.name, self.active = name, active
        self.position, self.rotation = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
        self.components, self.scripts, self.children = [], [], []

    def add(self, name, **fields):
        self.components.append((name, list(fields.items())))
        return self

    def script(self, cls, **fields):
        self.scripts.append((cls, fields))
        return self

    def child(self, e):
        self.children.append(e)
        return e

    def write(self, out, indent, parent):
        p, q = " " * indent, " " * (indent + 2)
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
            for cls, fields in self.scripts:
                out.append(f"{q}  - ScriptComponent:\n{q}      ScriptID: {fnv(cls)}\n{q}      ClassName: {cls}\n{q}      Fields:")
                if not fields:
                    out.append(f"{q}        []")
                for name, f in fields.items():
                    out.append(f"{q}        - FieldID: {fnv(name)}\n{q}          FieldName: {name}\n{q}          FieldType: {f.type_name}\n"
                               f"{q}          FieldSize: {f.size}\n{q}          IsVector: false\n{q}          Value: {fmt(f.value)}")
        out.append(f"{q}RelationshipComponent:\n{q}  ParentID: {parent}")
        if self.children:
            out.append(f"{q}  Children:")
            for c in self.children:
                c.write(out, indent + 4, self.id)
        else:
            out.append(f"{q}  Children:\n{q}    []")


def rect(e, x, y, w, h):
    return e.add("RectTransformComponent", AnchorPreset=4, AnchorMin=[0.5, 0.5], AnchorMax=[0.5, 0.5], Pivot=[0.5, 0.5],
                 Position=[float(x), float(y)], Size=[float(w), float(h)], Rotation=0)


def panel(name, x, y, w, h, color, active=True):
    e = Entity(name, active)
    rect(e, x, y, w, h)
    e.add("PanelComponent", Color=list(color), Texture=0, RaycastTarget=True, Atlas=0, AtlasRegion="")
    return e


def label(text, size=26, align=1):
    e = Entity("Label")
    e.add("RectTransformComponent", AnchorPreset=9, AnchorMin=[0, 0], AnchorMax=[1, 1], Pivot=[0.5, 0.5], Position=[0.0, 0.0],
          Size=[-12.0, 0.0], Rotation=0)
    e.add("TextComponent", Text=text, Font=0, FontSize=size, AutoSize=False, MinFontSize=10, MaxFontSize=72,
          Color=[0.92, 0.94, 0.98, 1.0], Alignment=align, VerticalAlignment=1, Wrap=False, LineSpacing=1, CharacterSpacing=0,
          RaycastTarget=False)
    return e


def control(name, action, text, x, y, w, h, color=(0.22, 0.25, 0.31, 1.0), size=26, align=1):
    c = panel(name, x, y, w, h, color)
    c.script("WebBrowserControl", Action=field(action))
    c.child(label(text, size, align))
    return c


def keyboard(name, x, y, active=False):
    k = panel(name, x, y, KEYBOARD_W, KEYBOARD_H, (0.08, 0.09, 0.11, 0.95), active)
    k.script("WebKeyboard")
    for i in range(KEY_COUNT):
        k.child(control(f"Key {i}", "key", "", 0, 0, 84, 64, size=28))
    return k


def browser(x=0.0, y=0.0, own_keyboard=True, **fields):
    """The Web Browser element: the toolbar over the page (and its keyboard over the page's bottom)."""
    b = panel("Web Browser", x, y, ELEMENT_W, ELEMENT_H, (0.10, 0.11, 0.14, 1.0))
    b.script("WebBrowser", **fields)
    bar_y, left, right = ELEMENT_H / 2 - TOOLBAR_H / 2, -ELEMENT_W / 2, ELEMENT_W / 2
    b.child(control("Back", "back", "<", left + 36, bar_y, 56, 48))
    b.child(control("Forward", "forward", ">", left + 100, bar_y, 56, 48))
    b.child(control("Reload", "reload", "R", left + 164, bar_y, 56, 48))
    b.child(control("Address", "address", "", -24, bar_y, 816, 48, (0.17, 0.19, 0.24, 1.0), 24, 0))
    b.child(control("Keyboard", "keyboard", "Keys", right - 196, bar_y, 88, 48))
    b.child(control("New Window", "new", "+", right - 112, bar_y, 56, 48))
    b.child(control("Close", "close", "X", right - 44, bar_y, 56, 48))
    page = b.child(panel("Page", 0, ELEMENT_H / 2 - TOOLBAR_H - PAGE_H / 2, PAGE_W, PAGE_H, (1.0, 1.0, 1.0, 1.0)))
    page.script("WebView")
    if own_keyboard:
        b.child(keyboard("On-Screen Keyboard", 0, -ELEMENT_H / 2 + KEYBOARD_H / 2 + 8))
    return b


def canvas(e, w, h, ppu):
    return e.add("CanvasComponent", RenderMode=1, SortOrder=0, RenderCamera=0, WorldSize=[w, h], PixelsPerUnit=ppu,
                 ScaleMode=0, ScaleFactor=1, ReferenceResolution=[1920, 1080], ScreenMatchMode=0, MatchWidthOrHeight=0.5)


def write(entity, folder, name, handle, package):
    out = ["Prefab: CatEngine Prefab", "Entities:"]
    entity.write(out, 2, 0)
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, name + ".catprefab"), "w") as f:
        f.write("\n".join(out) + "\n")
    with open(os.path.join(folder, name + ".catprefabasset"), "w") as f:
        f.write(f"Handle: {handle}\nName: {name}\nFilePath: Packages/{package}/Prefabs/{name}.catprefabasset\n"
                f"SourceFilePath: Packages/{package}/Prefabs/{name}.catprefab\nType: Prefab\nVersion: 1")
    print("wrote", os.path.relpath(os.path.join(folder, name + ".catprefab"), ROOT))


# The element.
write(browser(), os.path.join(ROOT, "Prefabs"), "Web Browser", ELEMENT_HANDLE, "WebBrowser")

# The XR window: the element on a world canvas with a bar under it, and the keyboard on its own.
xr = Entity("XR Browser")
xr.script("XRBrowser")
window_h = ELEMENT_H + XR_HANDLE_H
window = xr.child(Entity("Window"))
canvas(window, ELEMENT_W, window_h, XR_PPU)
window.child(browser(0, window_h / 2 - ELEMENT_H / 2, own_keyboard=False, KeyboardWhenTyping=field(True),
                     WindowPrefab=prefab_field(XR_HANDLE)))
window.child(panel("Handle", 0, -window_h / 2 + XR_HANDLE_H / 2, 360, 16, (0.55, 0.58, 0.64, 0.9)))
keys = xr.child(Entity("Keyboard Canvas"))
keys.position = [0.0, -window_h / 2 / XR_PPU - 0.16, 0.14]
keys.rotation = [-0.6, 0.0, 0.0]  # (tilted back, toward someone standing in front)
canvas(keys, KEYBOARD_W, KEYBOARD_H, XR_KEYBOARD_PPU)
keys.child(keyboard("On-Screen Keyboard", 0, 0))
write(xr, os.path.join(ROOT, "Addons", "XRBrowser", "Prefabs"), "XR Browser", XR_HANDLE, "XRBrowser")

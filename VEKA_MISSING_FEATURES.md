# Veka missing features for KrampusEngine

Latest SDK checked: [v0.31.0-261211.4](https://github.com/TheMiniBoss/Veka/releases/tag/v0.31.0-261211.4), `veka.h` read on 2026-12-11.

Status: **WindowControls needs a host-mode command API.**

## Summary

The two phase 2 step 0 findings from v0.18.0 and the right- and middle-button drag finding are resolved. Veka v0.26.0 also supports mouse cursor shapes requested by a custom gizmo. The retests used a single SFML 3 window and an OpenGL context.

| # | Finding | Status | Used by KrampusEngine | Closest Veka API |
|---|---|---|---|---|
| 1 | Detach actions must keep panels inside the host | Resolved | `EditorLayer.cpp:58,199`, `CurveEditor.cpp:400–401` | `dock.Space(allowNativeWindows: false)` through `veka_plugin_view` |
| 2 | Activate and focus a docked or floating panel by its stable ID | Resolved | `CurveEditor.cpp:386–406`, `EditorLayer.cpp:263`, `ContentPanel.cpp:600`, `ViewportTools.cpp:327` | `veka_plugin_call_text("dock.activate", …)`, `dock.Space(focused:)`, `veka_focused` |
| 3 | Camera pan with secondary and middle mouse-button drags | Resolved | `EditorCamera.cpp:48–100`, `EditorViewport.cpp:508–509` | `veka_drag_gesture_buttons`, `veka_context_menu_on_release` |
| 4 | Choose the pointer shape over a custom gizmo handle | Resolved | `EditorGizmo.cpp:127–143` | `veka_cursor_at`, `veka_host_cursor`, `VEKA_CURSOR_RESIZE_ALL` |
| 5 | Run WindowControls commands on the main SFML host window | Open | `KEngine/Editor/Source/VekaUI/TitleBar.cpp:112–169` | `veka_window_controls`, `veka_host_set_window_callback` |

## 1. Single-window docking mode

In v0.18.0, double-clicking a docked tab generated a native `float` layout entry and removed the panel from the SFML render target. In v0.19.0 with `allowNativeWindows: false`, the same gesture created an internal `overlay` entry, and the panel remained visible in the SFML render target. Loading a saved native `float` also displayed it inside SFML. It could be redocked, and the updated layout contained no native `float` entry. The host received zero native window-open requests in both tests. [Released docking documentation](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/plugins/dock/README.md).

## 2. Panel activation and focus by ID

In v0.18.0, setting the keyboard focus state left an inactive dock tab hidden. With v0.19.0, `veka_plugin_call_text("dock.activate", …)` selected that tab in its existing zone, reopened it after closure, and selected and raised its floating group above an overlapping group. The optional `focused:` binding reported the clicked panel ID. For a programmatic activation, the host updated that binding and used `veka_focused` after the target field was mounted. A text event reached the Curve Editor field, and the Hierarchy field retained its previous value. [C plugin call](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/crates/veka-ffi/include/veka.h#L2660-L2666) · [Dock activation and focus](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/plugins/dock/README.md#functions).

## 3. Viewport panning with secondary and middle buttons

- **What KrampusEngine needs** — Start a camera pan from the Viewport with either the right or middle mouse button, track motion through release, and retain the velocity for the optional camera throw. A stationary right click opens the Viewport context menu. Space plus a primary-button drag is an additional binding.
- **Where it is used** — `KEngine/Editor/Source/Tools/EditorCamera.cpp:48–81` starts the pan and distinguishes a drag from a stationary click. `KEngine/Editor/Source/Tools/EditorCamera.cpp:86–100` applies relative motion and measures velocity. The Viewport help describes the bindings at `KEngine/Editor/Source/Tools/EditorViewport.cpp:508–509`.
- **What Veka offers today** — `veka_drag_gesture_buttons` accepts a button mask and reports the initiating button in `VekaDragValue.button`. `veka_context_menu_on_release` opens the menu on a stationary right release. [Released C header](https://github.com/TheMiniBoss/Veka/blob/v0.25.0-261209.16/crates/veka-ffi/include/veka.h).
- **Previous result (v0.19.0)** — The primary drag produced three motion callbacks and one release callback. The right and middle buttons produced zero callbacks on the same path. [Previous button filter](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/crates/veka-ui/src/views/gestures.rs#L416-L421).
- **Retest (v0.25.0)** — With the secondary and middle buttons enabled, each drag produced three motion callbacks with nonzero velocity and one release callback. The view was 220 points wide and the callback reported a release at local x=265. Neither drag opened a context menu. A stationary right click opened one menu. A left drag was excluded by the mask.
- **Blocking** — Resolved in the released C SDK.

## 4. Cursor feedback on custom gizmo handles

- **What KrampusEngine needs** — The canvas hit test chooses the native pointer for each handle. The rotation ring asks for the hand, the X and Y move handles ask for left/right and up/down arrows, and the free move and scale handles ask for the four-direction size cursor. The cursor follows the same hit regions as the handles, including when their axes rotate.
- **Where it is used** — `KEngine/Editor/Source/Tools/EditorGizmo.cpp:127–142` tests the handle shapes in local or world space. `KEngine/Editor/Source/Tools/EditorGizmo.cpp:143` picks the corresponding cursor, including `ImGuiMouseCursor_ResizeAll`. The Veka editor applies the SDK's requested pointer through `veka_host_cursor` in `KEngine/Editor/Source/VekaUI/EditorLayer.cpp`.
- **What Veka offers today** — `veka_cursor_at` receives pointer coordinates relative to the view. Its callback can return `VEKA_CURSOR_RESIZE_ALL`, the cursors for the individual axes, the hand, or `VEKA_CURSOR_DEFAULT` to leave the surrounding cursor in effect. The SFML host still reads the result through `veka_host_cursor`. [C cursor API](https://github.com/TheMiniBoss/Veka/blob/v0.26.0-261210.1/crates/veka-ffi/include/veka.h#L2203-L2212) · [C pointer shapes](https://github.com/TheMiniBoss/Veka/blob/v0.26.0-261210.1/crates/veka-ffi/include/veka.h#L393-L411).
- **Previous result (v0.25.0)** — The SDK had no way to specify a custom canvas cursor and no four-direction shape. The SFML host returned `VEKA_CURSOR_ARROW` for the custom drag view. The generic modifier factory rejected `cursor` and `mouseCursor`. [Previous cursor enum](https://github.com/TheMiniBoss/Veka/blob/v0.25.0-261209.16/crates/veka-foundation/src/cursor.rs).
- **Retest (v0.26.0)** — A single custom SFML view returned the four-direction shape over its center, horizontal and vertical shapes over its axis handles, and the hand over its rotation ring. It returned the normal arrow away from the handles and outside the view. Primary, secondary and middle drags, the Escape key, and the stationary right-click menu still passed.
- **Blocking** — Resolved in the released C SDK.

## 5. WindowControls in an embedded SFML window

- **What KrampusEngine needs** — Run minimize, maximize or restore, and close on the title bar's SFML window. A close request must enter the editor's existing window-close flow.
- **Where it is used** — `KEngine/Editor/Source/VekaUI/TitleBar.cpp:112–127` sends the window commands. `TitleBar.cpp:147–169` builds the bar. `KEngine/Editor/Source/VekaUI/EditorLayer.cpp:51` creates the embedded Veka host.
- **What Veka offers today** — `veka_window_controls()` builds the three system-styled buttons in the C SDK. `veka_host_set_window_callback` reports lifecycle changes for separately declared floating windows. [Released C header](https://github.com/TheMiniBoss/Veka/blob/v0.31.0-261211.4/crates/veka-ffi/include/veka.h) · [Host mode](https://github.com/TheMiniBoss/Veka/blob/v0.31.0-261211.4/Docs/HOST_MODE.md).
- **Retest (v0.31.0)** — An SFML 3 / OpenGL C host rendered the 138 × 32 point control group. Each button captured a primary-pointer press and release. After a render and SFML event pump, Windows reported no minimized or maximized window, SFML received no close event, and the Veka host window callback fired zero times.
- **Suggested API** — Expose a callback or command queue for the main host's window controls with close, minimize, and maximize or restore commands. Let the host supply its maximized state so Veka can update the icon and accessibility label.
- **Blocking** — The stock control group cannot yet replace the working SFML title-bar buttons.

## Covered capabilities

| ImGui capability | Veka replacement | Evidence |
|---|---|---|
| Load docking into a C host | `veka_plugin_load` or `veka_plugins_load`, then `veka_plugin_view` for `dock.Space` and `dock.Panel` | Verified the installed header, plugin manifest and DLL. Loaded the released package and rendered its views in SFML. |
| Initial splits, tab selection, and saved layout | `dock.Space(layout:)` backed by a string state read and written using `veka_state_get_string` and `veka_state_set_string` | Exercised split and tab layouts and restored a floating group in SFML. The documented layout can express the editor's nested first-run splits. |
| Closable panels and reopening a closed panel | `dock.Panel(closable:)`, `dock.close` and `dock.activate` through `veka_plugin_call_text` | Closed a panel by ID, verified that its contents disappeared, then reopened it by ID. |
| Reorder tabs within a bar and across bars | Drop on a `dock.Space` tab bar at its insertion marker | Both gestures changed the tab order in the layout in SFML. [Released docking documentation](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/plugins/dock/README.md). |
| Float, redock, group and restore internal panels | Internal `overlay` groups in `dock.Space` with `allowNativeWindows: false` | Exercised floating inside SFML, adding a tab to a group, restoring a saved group, and redocking it. |
| Save and restore resized table columns | `veka_table_on_column_resize` provides `VekaTableColumnSize`. The host saves `width` for fixed columns and `weight` for stretching columns and restores them in `VekaTableColumn` passed to `veka_table`. | In SFML, a resize callback reported a fixed column going from 160 to 220 points. A new host restored the divider at 220 and reported the next resize to 250. [VekaTableColumnSize](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/crates/veka-ffi/include/veka.h#L1133-L1145) · [Resize modifier](https://github.com/TheMiniBoss/Veka/blob/v0.19.0-261209.10/crates/veka-ffi/include/veka.h#L2750-L2755). |
| Preview and cancel an asset placement | `veka_draggable`, `veka_drop_destination`, `veka_on_drop_move`, `veka_drag_cancel`, `veka_keyboard_shortcut` | In SFML with v0.25.0, move callbacks delivered the custom asset payload and local coordinates before release. Release delivered the drop and cleared targeting. `veka_drag_cancel` from a move callback cancelled the drop. Registering `escape` as a shortcut on the host's root made Escape reach Veka without a focused control, clear targeting and prevent the drop. [Released C header](https://github.com/TheMiniBoss/Veka/blob/v0.25.0-261209.16/crates/veka-ffi/include/veka.h#L1799-L1871). |
| Select on press and track a selection rectangle | `veka_drag_gesture_buttons`, `veka_canvas`, `veka_on_any_key`, `veka_keyboard_shortcut` | The zero-threshold primary gesture fired at press with the local origin and Shift modifier. It tracked through release outside the view and delivered the Escape key. The separate right and middle gestures and the stationary right-click menu still passed. |
| Choose context actions from the actor under the pointer | `veka_on_right_click`, `veka_context_menu_on_release`, `veka_context_menu` | The SFML host changed the menu from one to two actions as the context menu opened and invoked the actor-specific action. A subsequent right click on the background invoked the scene action. The same transition was verified in the Veka editor. |

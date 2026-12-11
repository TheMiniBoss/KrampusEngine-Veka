# KrampusEngine Veka migration

The `KRAMPUS_EDITOR_UI` CMake option selects one editor backend per build. `Imgui` is the default. `Veka` requires the released SDK v0.26.0 or newer and produces `Krampus Engine Veka.exe` in the `EditorVeka` binary directory.

| Panel or tool | Status | Veka API |
|---|---|---|
| Title bar, main menu, status bar and dock layout | Shell running. The Veka title bar shows the project name and the window controls. Windows handles caption dragging, edge resizing and the maximized work area. Default splits, internal detach, layout save and restoration are verified in the Veka editor. | `veka_on_geometry_change`, `veka_canvas`, `veka_button`, `veka_menu`, `veka_help`, `veka_plugin_view`, `veka_plugin_call_text` |
| Viewport | Scene picture, camera navigation, zoom controls and bookmarks, grid, Play controls, actor selection, billboard drawing, actor/scene framing, actor gizmo, and camera resolution preview are integrated. The Show panel filters overlays by name or group and saves the existing project preferences. The canvas draws actor names, pivots, bounds, camera frames, audio ranges, distances, help and performance statistics. Navigation debug draws through the engine. The Modes menu provides actor isolation, an immersive Viewport that restores the dock, a measure tool with draggable endpoints and point snapping, and HUD editing with selection and transform handles in HUD coordinates. Asset placement is pending. | `veka_texture_from_native`, `veka_host_passthrough`, `veka_canvas`, `veka_cursor_at`, `veka_drag_gesture_buttons`, `veka_context_menu_on_release`, `veka_popover`, `veka_picker`, `veka_int_field`, `veka_number_field`, `veka_sheet`, `veka_text_field`, `veka_scroll_view`, `veka_toggle`, `veka_menu`, `veka_on_key_press` |
| Hierarchy | Dock placeholder | `veka_outline_group_ex`, `veka_draggable`, `veka_drop_destination` |
| Inspector | Dock placeholder | `veka_number_field`, `veka_int_field`, `veka_slider_exact_entry`, `veka_picker`, `veka_help` |
| Content | Dock placeholder | `veka_lazy_vgrid`, `veka_draggable`, `veka_host_external_drag` |
| Console | Dock placeholder | `veka_default_scroll_anchor`, `veka_text_field`, `veka_text_selection` |
| Profiler | Dock placeholder | `veka_chart_ex`, `veka_table`, `veka_table_on_column_resize` |
| Network | Dock placeholder | `veka_table`, `veka_table_grid_lines` |
| History | Undo and Redo work from the Edit menu and shortcuts. The docked history panel is pending. | `veka_table`, `veka_button`, `veka_keyboard_shortcut` |
| Plugins window | Dock placeholder | `veka_table`, `veka_table_on_column_resize`, `veka_toggle` |
| Settings | Dock placeholder | `veka_picker`, `veka_number_field`, `veka_toggle`, `veka_help` |
| Shortcuts | Dock placeholder | `veka_shortcut_recorder`, `veka_key_label` |
| Command Palette | Dock placeholder | `veka_text_field`, `veka_keyboard_shortcut` |
| Animation Editor | Dock placeholder | `veka_canvas`, `veka_drag_gesture`, `veka_menu` |
| Animation Graph | Dock placeholder | `veka_canvas`, `veka_drag_gesture`, `veka_menu` |
| Shape Editor | Dock placeholder | `veka_canvas`, `veka_drag_gesture`, `veka_context_menu_on_release` |
| Sprite Editor | Dock placeholder | `veka_canvas`, `veka_image_texture_region`, `veka_drag_gesture` |
| Curve Editor | Dock placeholder | `veka_canvas`, `veka_drag_gesture`, `veka_focused`, `veka_keyboard_shortcut` |
| Shader Editor | Dock placeholder | `veka_text_editor`, `veka_canvas`, `veka_image_texture` |
| Input Mapping Editor | Dock placeholder | `veka_outline_group_ex`, `veka_table`, `veka_table_on_column_resize` |
| Input Debugger | Dock placeholder | `veka_table`, `veka_table_on_column_resize` |
| Object asset editors | Dock placeholder | `veka_picker`, `veka_number_field`, `veka_help` |
| Gameplay Tags | Dock placeholder | `veka_outline_group_ex`, `veka_text_field` |
| Notifications | Pending | `veka_zstack`, `veka_text` |
| Scene-safety and quit dialogs | Pending | `veka_sheet`, `veka_interactive_dismiss_disabled` |
| Editor plugin contributions | Pending | `VekaBodyFn`, `veka_plugin_view`, `veka_menu` |
| Theme and fonts | Pending | `veka_theme_set_color`, `veka_font_register_file`, `veka_font_merge`, `veka_font_custom` |

## Milestone 1 validation

- Both backends built the Debug Editor, Game, KrampusGame and EngineTests targets, and the Ship Package target. EngineTests passed all 71 cases for each backend.
- Both executables opened their respective test copies of the project. In Veka, the default splits rendered, Hierarchy floated inside the SFML window, and the saved overlay was restored on restart. The Veka link command excludes the ImGui library.

## Milestone 2 validation in progress

- The SFML host retest with Veka `v0.25.0-261209.16` confirmed secondary and middle drags, velocity, capture through release outside the picture, and the stationary right-click menu. See [the capability report](VEKA_MISSING_FEATURES.md#3-viewport-panning-with-secondary-and-middle-buttons).
- In the running Veka editor, wheel zoom changed the zoom level from 100% to 115% under the pointer, and the right-click camera menu reset the view. The Grid menu toggled the grid and saved the preference in the isolated test project. Play ran the level, Pause and Next Frame returned to the paused state, and Stop restored the scene and the `MainMenu` status label.
- An independent C SDK host test verified the payload and local coordinates needed for an asset preview and cancellation with Escape. Asset placement in KrampusEngine still needs the Viewport and Content panel integration.
- Both backends built the Debug Editor, Game, KrampusGame and EngineTests targets and the Ship Package target. EngineTests passed all 71 cases on each backend.
- In the Veka editor, actor clicking and rectangle selection produced selection outlines. Releasing the rectangle in the neighboring Inspector panel still selected the actors. A stationary right-click selected the sprite and offered **Focus Actor**, which framed it. The background menu offered **Frame Scene**, which fitted the level. The ImGui fallback also opened the isolated MainMenu scene.
- The v0.26.0 SFML retest resolved the gizmo cursor finding and passed primary, secondary and middle drags, Escape and right-click context actions. See [finding 4](VEKA_MISSING_FEATURES.md#4-cursor-feedback-on-custom-gizmo-handles).
- With the rebuilt Veka editor objects running in an isolated SFML window, a free drag moved the test actor from `(663, 330)` to `(835, 422)`. Undo and Redo restored both positions. Rotation and X scaling each produced one undoable edit. Escape restored an in-progress move. Alt-drag increased the scene from five actors to six without moving the original. Undo and Escape each removed the extra actor in their respective tests.
- The Veka editor started with the staged v0.26.0 DLL. The Debug Editor, Game, KrampusGame and EngineTests targets and the Ship Package target built. All 71 engine tests passed.
- The custom title bar was verified in a separate editor process. Dragging the caption moved the window, the resize corner relaid out the docked Viewport, and the window controls passed minimize, maximize, restore and close checks. The maximized client matched the monitor work area.
- The Veka resolution popover applied the 640 × 360 preset and a custom 768 × 720 frame with its 90% safe area. The custom size survived a restart, the narrower toolbar stayed usable, and the frame returned after Stop. With object snapping enabled, the isolated runtime moved the test actor's edge from x=497.551 to the preview edge at x=339.200 after an unsnapped request at x=345.460.
- The Veka editor drew the complete shell and scene with six existing camera bookmarks. An isolated SFML test verified creation, recall, and cycling with Ctrl+1–9, 1–9, period, and comma. The Veka menu added and deleted a temporary slot, and a renamed bookmark was still present after relaunch. The six old names and an entry belonging to another scene survived the edits.
- The zoom popover applied the 200% preset, a custom 137.5% using Enter, and 76.25% using Apply. Escape preserved the current zoom and Ctrl+0 restored 100%. The camera center stayed fixed during these operations.
- Reloading the module from the earlier diagnostic build triggered an access violation in the NVIDIA OpenGL driver. On the rebuilt Veka preview, three consecutive reloads returned to `MainMenu` and the editor stayed responsive. The Debug targets and Ship Package built and all 71 engine tests passed.
- The Veka Show panel scrolled, filtered `Actors,-Pivots` to Names and Bounds, and saved the Default, Minimal and Everything presets to `EditorSettings.cfg`. A restarted SFML test loaded those preferences. The test rendered actor bounds, names, pivot crosses, the scene camera frame, both spatial audio ranges, performance stats, and distances from the selected actor to the origin with Alt. Play hid the editor overlays and navigation debug, and Stop restored them.
- In an isolated SFML scene, pressing `I` kept the selected parent and child visible, and the original actor visibility settings survived exiting isolation. Play suspended the mask, Stop restored the same isolated actors from the scene snapshot, and deleting the last isolated parent cleared the mode. F11 expanded the Viewport, and Escape closed Show before restoring the dock. The Exit Immersive button also restored the dock, with the custom layout file unchanged.
- Alt initially caused a stack overflow when the distance canvas queried the host during its own render. The corrected canvas reads keyboard focus recorded outside rendering. The retest verified the duplicate count going from five actors to six, then back to five after Undo or Escape, with the original transform intact.
- The Veka measure tool drew distances, X/Y offsets and angles with `M`. The SFML retest verified grid snapping, an actor pivot taking precedence over the grid, endpoint editing, cancellation with Escape, and secondary-button removal of one line. A secondary drag panned without deleting the measurement. Exiting the tool or starting Play cleared the temporary lines.
- **Modes → Edit HUD** selected the front of two overlapping widgets. The selected widget followed the pointer in both the standard HUD view and a custom SFML viewport. Undo and Redo restored the moved widget. Rotation, X scaling, Escape rollback and Play input passthrough passed. The actor gizmo and measure tool passed their regression tests. The Veka Debug targets and Ship Package built, all 71 engine tests passed, and the staged editor opened `MainMenu` and closed cleanly.

# Using WindowingPlugin

Enable WindowingPlugin in an Unreal Engine 5.8 Win64 project and build the project. In Blueprint, get the **Wp Windowing Subsystem** from the current GameInstance.

## Open and manage a panel

Use **Open Panel Window** with a User Widget class and creation options. On success, store **Out Handle** for later operations. With a concrete widget class selected, **Out Widget** uses that class so you can call its Blueprint functions directly. **Get Widget From Handle** resolves an open handle to its widget. Bind **On Window Closed** to observe the end of the panel's lifetime.

Use **Set Window Title** to change a panel's title and **Request Close Window** to close it. Set a unique placement key if the window should restore its floating bounds on a later open. Each new open creates a fresh widget. A presentation transfer keeps the existing widget.

## Use CommonUI actions in floating windows

1. Copy `Integrations/WindowingCommonUI` from the repository into your project's `Plugins` folder beside `WindowingPlugin`. The release sample ZIP already includes the companion.
2. Enable **WindowingPlugin CommonUI** in the project and rebuild. The companion targets Unreal Engine 5.8 on Win64.
3. Configure the project's game viewport client to use `CommonGameViewportClient` or a subclass for docked CommonUI input. If you have a custom class, use that subclass in the configuration below.

```ini
[/Script/Engine.Engine]
GameViewportClientClassName=/Script/CommonUI.CommonGameViewportClient
```

Open the panel with **Open Panel Window** and pass the local player's controller as the owning player. Activate the `CommonActivatableWidget` through your project's CommonUI flow and give a widget in the panel keyboard or gamepad focus. Docked and redocked panels route through the game viewport. A standalone floating panel or a panel in a floating group forwards unhandled key presses, repeats, and releases to the owning player's CommonUI action router when its active widget is in that native window.

### Run the CommonUI regression

From the repository root in PowerShell, run the acceptance suite with docking enabled.

```powershell
.\Tests\Run-M1Acceptance.ps1 -Configuration Development -IncludeDocking
```

The runner prints the report directory. Check `Development-commonui.txt` for `PASS`. The scenario sends simulated keyboard and gamepad events through Slate and verifies navigation, focused button activation, and a single registered callback per press and release while docked, floating, redocked, and in a floating group. Its sample configuration uses **TriggerClick** and `CommonUI.ShouldVirtualAcceptSimulateMouseButton=0` for direct gamepad button activation.

## Identify panels with layout keys

Set **Layout Key** in the creation options to a stable Name such as `Tool.Inventory`. Use **Find Window By Layout Key** to resolve the current open handle and **Get Window Layout Key** to read an open panel's key. Docking, undocking, and renaming preserve the key. After closing and reopening a panel with the same key, lookup returns its new handle.

Keys are case-insensitive and unique within each GameInstance. Opening the same key twice returns **Duplicate Layout Key**, including during widget construction and while the previous panel is closing. Lookup returns an invalid handle for a missing, creating, or closing panel. **Get Window Layout Key** returns **None** for an invalid or closing handle.

Leave **Layout Key** at **None** to open multiple panels without named identities. **Placement Key** controls floating-window bounds restoration independently.

## Capture the workspace layout

Call **Capture Workspace Layout** on the **Wp Windowing Subsystem** and check the returned result. On success, the snapshot contains the current GameInstance's keyed floating panels and dock groups. It records group titles, dock sides, the current collapse state, split weights, and each floating window's normal bounds in desktop pixels. A maximized window also carries its maximized state.

With a registered **Dock Layout Panel**, the snapshot includes its preferred edge sizes in Slate units and whether Top owns the top-right corner. An empty workspace captures successfully. Panels with **Layout Key** set to **None** and groups with no keyed panels are omitted.

Each group's **Nodes** array follows the visual split order. The root has **Parent Index** `-1`. A split node has an empty **Layout Key** and an axis set by **Horizontal**. A panel node has its assigned key. **Weight** is the node's relative share among siblings, and **Collapsed** records the panel's current state. **Capture Workspace Layout** returns data in memory for inspection.

## Save and inspect named layouts

Use the **Wp Windowing Subsystem** nodes to work with named presets.

- **Save Workspace Layout Preset** captures the current workspace and saves it under the supplied name. Saving the same name replaces that preset and keeps the others.
- **List Workspace Layout Presets** returns names in alphabetical order. A project with no preset file returns an empty list.
- **Read Workspace Layout Preset** returns the saved snapshot for inspection. Check the result before using the snapshot. An unknown name returns **Not Found**.

Names are case-insensitive, and the nodes trim surrounding whitespace. Presets are shared by GameInstances in the same project and stored in versioned JSON at `Saved/WindowingPlugin/WorkspaceLayouts.json`. Reads validate the file and layout before returning data. An invalid file or unsupported version returns an error and stays on disk unchanged.

## Apply a saved layout during play

Register the workspace before restoring a preset with docked groups. A preset captured with a **Dock Layout Panel** also needs that panel to restore the preferred sizes and corner ownership.

Bind **On Layout Panel Requested** on the **Wp Windowing Subsystem** before calling **Apply Workspace Layout Preset**. The event provides a layout key. Choose the associated widget class in the host, then use **Open Panel Window** with that key in the creation options. Opening it synchronously lets the same apply call continue. If opening takes longer, use **Out Missing Keys** from the **Not Found** result and retry after those panels finish opening. Panels the host opens while handling the event remain open if the apply fails.

On success, existing keyed panels keep their handles and widgets. Restored groups receive new group IDs, which you can read from **On Window Presentation Changed**. If an unrelated group occupies a required dock edge, its remaining panels move together into a floating group. If a destination cannot be prepared, existing panel presentations and dock preferences stay in place.

## Configure a dock workspace

Create a Widget Blueprint derived from **Wp Dock Workspace**. The inherited bindings require **LeftDock** and **RightDock** to be Vertical Boxes, and **TopDock** and **BottomDock** to be Horizontal Boxes. Leave the four boxes empty in the Designer.

For drag resizing and bounded viewport sizing, put the four boxes and a widget named **Center** directly inside a **Dock Layout Panel** that fills the workspace. The panel exposes the preferred edge sizes and the minimum center size in Slate units. Add the workspace to the viewport, then call **Register Dock Workspace** with that instance.

To dock a floating panel, open its Settings menu and choose **Dock Left**, **Dock Right**, **Dock Top**, or **Dock Bottom**. A host can also call **Dock Window** in Blueprint. Dragging the native title bar moves the floating window. The Settings menu on a docked panel offers **Undock Panel**. The group Settings menu can float the whole group, return it to the workspace, or rename it. Use the panel or group header to collapse and expand it where the command is available. Docked panels remain open, and their handles and widget references remain valid during transfers.

With the **Dock Layout Panel** set to **Visible**, drag a floating panel by its plugin title to an exposed viewport edge. Release over the blue preview to create a docker or append the panel to the group on that edge.

To place the panel beside a specific grouped panel, drag over the left, right, top, or bottom part of that panel's body. The **Moving** card follows the pointer, and the outline shows the insertion side. A drop across the current split axis creates a nested split. This works with docked groups and groups already in a floating window. The outer viewport bands remain available for whole-edge drops.

To create a floating group, drop one individually floating panel onto the highlighted side of another floating panel. The group opens at the target's normal window bounds and keeps both live widgets. Use the group gear to choose its first available dock edge. **Has Dock Side** in the presentation snapshot tells Blueprint when **Side** is set.

To undock a grouped panel, drag its managed title into the registered workspace center or onto exposed Windows desktop. Release when the card says **Float** to open its own window near the pointer. Press Escape to keep it in the group. **Undock Panel** in the gear menu remains available.

Once a docker contains a panel, drag the grey line on the edge facing **Center** to resize the whole region. For a Top docker, drag its bottom edge up or down. Drag the line between expanded panels to resize the panels within their group. Both lines are 2 Slate units wide, with a 6-unit drag target. Scroll along the group's axis when the panels need more space. Use **Expand Right** or **Restore Right Corner** in the docked Top group's Settings to choose which edge owns the top-right corner.

In Blueprint, call **Nest Adjacent Dock Panels** with two neighboring panel handles in the same split to create a child split on the perpendicular axis. The group keeps the existing panel widgets, handles, and order. Floating the group and returning it preserves the nested layout.

## Style managed headers at runtime

Get the **Wp Windowing Subsystem** from your GameInstance and call **Get Header Appearance**. Use **Set Members in Wp Header Appearance** on a copy to change the fields you need, then pass the copy to **Set Header Appearance**. For example, set **Bar Color** to an opaque blue, **Title Size** to 18, and **Button Size** to 32. Check the returned result code and display its message if the settings were rejected.

The profile applies to the plugin's panel and group headers in that GameInstance, including docked and floating windows that are already open. It controls the bar background, title font and color, control icon color, minimum height, padding, button size and spacing, and icon size. The size fields use Slate units. Allow at least four units between icon and button sizes, and keep the bar color alpha at 1.

Leave **Title Font** empty to use the default font, or select a Runtime Font asset. Include any selectable font assets in the packaged build. For example, store references in a cooked asset used by your settings UI, or configure the cooker to include the font directory.

To set the gear, collapse/expand, and close button backgrounds, enable **Override Button Colors** and set **Button Normal Color**, **Button Hovered Color**, and **Button Pressed Color** on the appearance profile. Turn the override off to restore the default button style while keeping the other settings. Disabled controls use the Slate disabled style.

Call **Reset Header Appearance** to restore the defaults during play. Use **Save Header Appearance** to write the current profile to the project's Saved directory at `Saved/WindowingPlugin/HeaderAppearance.json`.

Call **Load Header Appearance** during play or once in your startup graph to apply the saved profile to the current GameInstance. If the file is missing, load applies the defaults. If the file or its font cannot be loaded, the current appearance stays in place and the result reports the error. Applying or resetting changes the live profile. Save to store those changes for the next launch.

The widget's own design controls its content styling, and Windows draws the native caption.

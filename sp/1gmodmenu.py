from pathlib import Path
import shutil

# 1. Configure your folders and target filenames
ROOT_DIR = Path(__file__).parent.resolve()
TARGET_SUBDIR = ROOT_DIR / "src"

# Exact .cpp, .h, and .vpc filenames needed for the GMod Spawnmenu & VTF Icon Baker
TARGET_FILES = {
    # --- VGUI Controls & Interfaces ---
    "EditablePanel.h",
    "PanelListPanel.h",
    "ScrollBar.h",
    "TreeView.h",
    "ImagePanel.h",
    "Button.h",
    "Menu.h",
    "TextEntry.h",
    "Slider.h",
    "CheckButton.h",
    "ISurface.h",
    "IInput.h",

    # --- 3D Rendering, Studio Models & VTF/VMT Baking ---
    "vtf.h",
    "imaterialsystem.h",
    "itexture.h",
    "istudiorender.h",
    "ivmodelinfo.h",
    "filesystem.h",

    # --- Client Hooks, Input & Viewport ---
    "clientmode_shared.h",
    "clientmode_shared.cpp",
    "in_main.cpp",
    "iinput.h",
    "in_buttons.h",
    "view_shared.h",

    # --- Server Spawning & Player Commands ---
    "player.cpp",

    # --- EZ2 / Episodic VPC Project Files ---
    "client_ez2.vpc",
    "client_episodic.vpc",
    "server_ez2.vpc",
}


def export_targeted_files():
    if not TARGET_SUBDIR.exists() or not TARGET_SUBDIR.is_dir():
        print(f"Error: Subdirectory '{TARGET_SUBDIR}' not found.")
        return

    # Normalize target names to lowercase for reliable matching on Windows
    target_names_lower = {name.lower() for name in TARGET_FILES}
    copied_count = 0

    # 2. Recursively search the subdirectory and all child folders
    for file_path in TARGET_SUBDIR.rglob("*"):
        if file_path.is_file() and file_path.name.lower() in target_names_lower:
            # Create the new .txt filename (e.g., player.cpp -> player.cpp.txt)
            new_filename = f"{file_path.name}.txt"
            dest_path = ROOT_DIR / new_filename

            # 3. Prevent overwriting if multiple subfolders contain a matching filename
            counter = 1
            while dest_path.exists():
                dest_path = ROOT_DIR / f"{file_path.name}_{counter}.txt"
                counter += 1

            # 4. Copy the file to the root folder
            shutil.copy2(file_path, dest_path)
            print(f"Copied: {file_path.relative_to(ROOT_DIR)} -> {dest_path.name}")
            copied_count += 1

    print(f"\nDone! Exported {copied_count} files to {ROOT_DIR}")


if __name__ == "__main__":
    export_targeted_files()

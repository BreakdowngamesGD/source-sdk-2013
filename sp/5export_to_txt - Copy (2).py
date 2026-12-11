from pathlib import Path
import shutil

# 1. Configure your folders and target filenames
ROOT_DIR = Path(__file__).parent.resolve()
TARGET_SUBDIR = ROOT_DIR / "src"

# Exact .cpp, .h, and .vpc filenames needed for AI + Player-Drivable T-72 Tank
TARGET_FILES = {
    # --- Core Vehicle & APC Reference Files (Server) ---
    "vehicle_apc.cpp",
    "vehicle_apc.h",
    "vehicle_base.cpp",
    "vehicle_base.h",
    "vehicle_baseserver.cpp",
    "fourwheelvehiclephysics.cpp",
    "fourwheelvehiclephysics.h",
    "npc_apcdriver.cpp",
    "npc_apcdriver.h",

    # --- Heavy Turret / Cannon NPC Reference Files (Server) ---
    "npc_combine_cannon.cpp",
    "npc_strider.h",

    # --- Core NPC, Animation & Entity Headers ---
    "ai_basenpc.h",
    "baseanimating.h",
    "baseentity.h",
    "player.h",

    # --- Client Vehicle Camera & View Smoothing ---
    "c_prop_vehicle.cpp",
    "c_prop_vehicle.h",

    # --- Shared / Public Vehicle & Physics Interfaces ---
    "ivehicle.h",
    "vphysics_interface.h",
    "vehicle_viewblend_shared.h",

    # --- EZ2 / Episodic VPC Project Files ---
    "client_ez2.vpc",
    "client_episodic.vpc",
    "server_ez2.vpc",
    "server_episodic.vpc",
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
            # Create the new .txt filename (e.g., vehicle_apc.cpp -> vehicle_apc.cpp.txt)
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

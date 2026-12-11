from pathlib import Path
import shutil

# 1. Configure your folders and output directory
ROOT_DIR = Path(__file__).parent.resolve()
TARGET_SUBDIR = ROOT_DIR / "src"
EXPORT_DIR = ROOT_DIR / "exported_modelpack_npc_files"

# Exact filenames (case-insensitive) to export
EXACT_FILES = {
    # --- Combine & Combine Variant NPCs ---
    "npc_combine.h",
    "npc_combine.cpp",
    "npc_combines.h",
    "npc_combines.cpp",

    # --- Metropolice / Metrocop NPCs ---
    "npc_metropolice.h",
    "npc_metropolice.cpp",

    # --- Base NPC, Spawning & Model/Skin Logic ---
    "ai_basenpc.h",
    "ai_basenpc.cpp",
    "ai_basenpc_squad.h",
    "ai_basenpc_squad.cpp",
    "basecombatcharacter.h",
    "basecombatcharacter.cpp",
    "baseanimating.h",
    "baseanimating.cpp",
    "c_baseanimating.h",
    "c_baseanimating.cpp",
    "c_ai_basenpc.h",
    "c_ai_basenpc.cpp",
    "c_npc_combine.cpp",
    "c_npc_metropolice.cpp",

    # --- KeyValues / ConVars / Shared Helpers ---
    "keyvalues.h",
    "convar.h",
    "baseparticleentity.h",

    # --- Client / VGUI / Menu Files (adjust if your menu uses custom names) ---
    "vgui_helpers.h",
    "vgui_helpers.cpp",
    "gameui_interface.h",
    "gameui_interface.cpp",

    # --- EZ2 / Episodic / HL2 VPC Project Files ---
    "client_ez2.vpc",
    "client_episodic.vpc",
    "client_hl2mp.vpc",
    "server_ez2.vpc",
    "server_episodic.vpc",
    "server_hl2mp.vpc",
}

# Optional: match any file whose lowercase name contains any of these substrings
# Set USE_KEYWORD_MATCH = False if you only want EXACT_FILES
USE_KEYWORD_MATCH = True
KEYWORD_SUBSTRINGS = (
    "skinpack",
    "modelpack",
    "combine",
    "metropolice",
    "metrocop",
)

# Optional: skip huge build/intermediate/third-party folders if present inside src
SKIP_DIR_NAMES = {
    ".git",
    ".vs",
    "obj",
    "debug",
    "release",
    "thirdparty",
    "detour",
    "recast",
}


def should_skip_path(file_path: Path) -> bool:
    parts_lower = {part.lower() for part in file_path.parts}
    return any(skip in parts_lower for skip in SKIP_DIR_NAMES)


def matches_target(file_path: Path, exact_lower: set[str]) -> bool:
    name_lower = file_path.name.lower()
    if name_lower in exact_lower:
        return True
    if USE_KEYWORD_MATCH and any(kw in name_lower for kw in KEYWORD_SUBSTRINGS):
        return True
    return False


def export_targeted_files():
    if not TARGET_SUBDIR.exists() or not TARGET_SUBDIR.is_dir():
        print(f"Error: Subdirectory '{TARGET_SUBDIR}' not found.")
        return

    EXPORT_DIR.mkdir(parents=True, exist_ok=True)
    exact_lower = {name.lower() for name in EXACT_FILES}
    copied_count = 0

    for file_path in TARGET_SUBDIR.rglob("*"):
        if not file_path.is_file():
            continue
        if should_skip_path(file_path):
            continue
        if matches_target(file_path, exact_lower):
            base_name = f"{file_path.name}.txt"
            dest_path = EXPORT_DIR / base_name

            counter = 1
            while dest_path.exists():
                dest_path = EXPORT_DIR / f"{file_path.name}_{counter}.txt"
                counter += 1

            shutil.copy2(file_path, dest_path)
            print(f"Copied: {file_path.relative_to(ROOT_DIR)} -> {dest_path.relative_to(ROOT_DIR)}")
            copied_count += 1

    print(f"\nDone! Exported {copied_count} files to {EXPORT_DIR}")


if __name__ == "__main__":
    export_targeted_files()
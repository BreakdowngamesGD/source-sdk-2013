from pathlib import Path
import shutil

# 1. Configure your folders and search keyword
ROOT_DIR = Path(__file__).parent.resolve()
TARGET_SUBDIR = ROOT_DIR / "src"  # <-- Change this
KEYWORD = "rvb"


def export_matching_files():
    if not TARGET_SUBDIR.exists() or not TARGET_SUBDIR.is_dir():
        print(f"Error: Subdirectory '{TARGET_SUBDIR}' not found.")
        return

    keyword_lower = KEYWORD.lower()
    copied_count = 0

    # 2. Recursively search the subdirectory and all child folders
    for file_path in TARGET_SUBDIR.rglob("*"):
        # Check if 'rvb' is anywhere in the filename (ignoring extension)
        if file_path.is_file() and keyword_lower in file_path.stem.lower():

            # Create the new .txt filename (e.g., rvb_base.cpp -> rvb_base.cpp.txt)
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
    export_matching_files()

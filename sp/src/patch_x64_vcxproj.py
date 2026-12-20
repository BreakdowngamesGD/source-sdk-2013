#!/usr/bin/env python3
"""
Repeatable script to add Release|x64 configurations to the 9 ez2-sdk .vcxproj
files, linking against engine-core's x64 libraries and ez2-sdk's x64 static libs.
"""
import copy
import os
import re
import xml.etree.ElementTree as ET

NS = "http://schemas.microsoft.com/developer/msbuild/2003"
ET.register_namespace("", NS)

SRC = r"D:\SourceWorkspace\ez2-sdk\sp\src"
ENG = r"D:\SourceWorkspace\engine-core"

STATIC_LIB_PROJS = [
    (r"mathlib\mathlib.vcxproj", r"..\lib\public\x64\mathlib.lib"),
    (r"raytrace\raytrace.vcxproj", r"..\lib\public\x64\raytrace.lib"),
    (r"tier1\tier1.vcxproj", r"..\lib\public\x64\tier1.lib"),
    (r"vgui2\vgui_controls\vgui_controls.vcxproj", r"..\..\lib\public\x64\vgui_controls.lib"),
    (r"vscript\vscript.vcxproj", r"..\lib\public\x64\vscript.lib"),
    (r"responserules\runtime\responserules.vcxproj", r"..\..\lib\public\x64\responserules.lib"),
]

CLIENT_X64_LIBS = [
    r"..\..\lib\public\x64\mathlib.lib",
    r"..\..\lib\public\x64\raytrace.lib",
    r"..\..\lib\public\x64\tier1.lib",
    r"..\..\lib\public\x64\vgui_controls.lib",
    r"..\..\lib\public\x64\vscript.lib",
    r"..\..\thirdparty\protobuf-2.3.0\vsprojects\x64\Release\libprotobuf.lib",
    ENG + r"\build\tier0\tier0.lib",
    ENG + r"\build\vstdlib\vstdlib.lib",
    ENG + r"\build\tier2\tier2.lib",
    ENG + r"\build\tier3\tier3.lib",
    ENG + r"\build\bitmap\bitmap.lib",
    ENG + r"\build\choreoobjects\choreoobjects.lib",
    ENG + r"\build\dmxloader\dmxloader.lib",
    ENG + r"\build\particles\particles.lib",
    ENG + r"\build\vgui2\matsys_controls\matsys_controls.lib",
    ENG + r"\build\vtf\vtf.lib",
    ENG + r"\build\stub_steam\steam_api.lib",
    ENG + r"\lib\win32\amd64\libjpeg.lib",
    ENG + r"\lib\win32\amd64\libpng.lib",
    ENG + r"\lib\win32\amd64\libz.lib",
]

SERVER_X64_LIBS = [
    r"..\..\lib\public\x64\mathlib.lib",
    r"..\..\lib\public\x64\tier1.lib",
    r"..\..\lib\public\x64\vscript.lib",
    r"..\..\lib\public\x64\responserules.lib",
    r"..\..\thirdparty\protobuf-2.3.0\vsprojects\x64\Release\libprotobuf.lib",
    ENG + r"\build\tier0\tier0.lib",
    ENG + r"\build\vstdlib\vstdlib.lib",
    ENG + r"\build\tier2\tier2.lib",
    ENG + r"\build\tier3\tier3.lib",
    ENG + r"\build\choreoobjects\choreoobjects.lib",
    ENG + r"\build\dmxloader\dmxloader.lib",
    ENG + r"\build\particles\particles.lib",
    ENG + r"\build\stub_steam\steam_api.lib",
]

EXCLUDE_X64_FILES = {
    "pointeroverride.asm",
    "workshop_publish.cpp",
    "workshop_mount.cpp",
    "mapbase_rpc.cpp",
    "in_steaminput_client.cpp",
    "3dnow.cpp",
}

def tag(name):
    return f"{{{NS}}}{name}"

def has_x64_config(root):
    for pc in root.findall(f".//{tag('ProjectConfiguration')}"):
        if pc.attrib.get("Include") == "Release|x64":
            return True
    return False

def patch_preproc(text, is_client_or_server):
    # Remove Win32-only defines and disabled features
    toks = [t for t in text.split(";") if t]
    out = []
    for t in toks:
        if t in ("COMPILER_MSVC32", "MAPBASE_RPC", "STEAM_INPUT", "GAMEPADUI"):
            continue
        out.append(t)
    for add in ("COMPILER_MSVC64", "PLATFORM_64BITS", "X64BITS", "_WIN64"):
        if add not in out:
            out.append(add)
    return ";".join(out)

def patch_vpc_project(rel_path, out_file=None, x64_libs=None, is_dll=False):
    full_path = os.path.join(SRC, rel_path)
    tree = ET.parse(full_path)
    root = tree.getroot()

    if has_x64_config(root):
        print(f"Already has Release|x64: {rel_path}")
        return

    cond_w32 = "'$(Configuration)|$(Platform)'=='Release|Win32'"
    cond_x64 = "'$(Configuration)|$(Platform)'=='Release|x64'"

    # 1. ProjectConfigurations
    ig_cfg = root.find(f"{tag('ItemGroup')}[@Label='ProjectConfigurations']")
    pc = ET.SubElement(ig_cfg, tag("ProjectConfiguration"), {"Include": "Release|x64"})
    ET.SubElement(pc, tag("Configuration")).text = "Release"
    ET.SubElement(pc, tag("Platform")).text = "x64"

    # 2. Clone PropertyGroup[@Label='Configuration'] and ImportGroup[@Label='PropertySheets']
    children = list(root)
    for idx, elem in enumerate(children):
        if elem.attrib.get("Condition") == cond_w32 and elem.tag in (tag("PropertyGroup"), tag("ImportGroup")):
            cloned = copy.deepcopy(elem)
            cloned.attrib["Condition"] = cond_x64
            root.insert(list(root).index(elem) + 1, cloned)

    # 3. Clone OutDir/IntDir/etc. inside unconditioned PropertyGroup
    for pg in root.findall(tag("PropertyGroup")):
        if "Condition" in pg.attrib or "Label" in pg.attrib:
            continue
        for child in list(pg):
            if child.attrib.get("Condition") == cond_w32:
                c2 = copy.deepcopy(child)
                c2.attrib["Condition"] = cond_x64
                if child.tag == tag("OutDir"):
                    if is_dll:
                        c2.text = r".\Release_mod_ez2_x64\\"
                    else:
                        c2.text = os.path.dirname(out_file) + "\\"
                elif child.tag == tag("IntDir"):
                    if is_dll:
                        c2.text = r".\Release_mod_ez2_x64\\"
                    else:
                        c2.text = r".\Release_x64\\"
                elif child.tag in (tag("PreBuildEventUseInBuild"), tag("PostBuildEventUseInBuild")):
                    c2.text = "false"
                pg.append(c2)

    # 4. Clone ItemDefinitionGroup for Release|Win32 -> Release|x64
    for idg in list(root.findall(tag("ItemDefinitionGroup"))):
        if idg.attrib.get("Condition") != cond_w32:
            continue
        idg64 = copy.deepcopy(idg)
        idg64.attrib["Condition"] = cond_x64

        # Disable PreBuildEvent (vpc crc2) and PostBuildEvent (publish to x86 mod_ez2/bin)
        for ev in (tag("PreBuildEvent"), tag("PostBuildEvent")):
            e = idg64.find(ev)
            if e is not None:
                idg64.remove(e)

        cc = idg64.find(tag("ClCompile"))
        if cc is not None:
            pp = cc.find(tag("PreprocessorDefinitions"))
            if pp is not None and pp.text:
                pp.text = patch_preproc(pp.text, is_dll)
            # Remove SSE2 flag (not valid on x64 MSVC)
            eis = cc.find(tag("EnableEnhancedInstructionSet"))
            if eis is not None:
                cc.remove(eis)
            # Don't treat warnings as errors during x64 port
            twae = cc.find(tag("TreatWarningAsError"))
            if twae is not None:
                twae.text = "false"
            else:
                ET.SubElement(cc, tag("TreatWarningAsError")).text = "false"

        lib = idg64.find(tag("Lib"))
        if lib is not None:
            if out_file:
                of = lib.find(tag("OutputFile"))
                if of is not None:
                    of.text = out_file
            tm = lib.find(tag("TargetMachine"))
            if tm is None:
                ET.SubElement(lib, tag("TargetMachine")).text = "MachineX64"
            else:
                tm.text = "MachineX64"

        lnk = idg64.find(tag("Link"))
        if lnk is not None:
            tm = lnk.find(tag("TargetMachine"))
            if tm is None:
                ET.SubElement(lnk, tag("TargetMachine")).text = "MachineX64"
            else:
                tm.text = "MachineX64"
            of = lnk.find(tag("OutputFile"))
            if of is not None and out_file:
                of.text = out_file
            # Remove fixed BaseAddress (32-bit address fails on x64)
            ba = lnk.find(tag("BaseAddress"))
            if ba is not None:
                lnk.remove(ba)
            # Remove /SAFESEH or x86-only options if present; allow duplicate inline/lib mathlib+utlstring symbols
            ao = lnk.find(tag("AdditionalOptions"))
            if ao is not None and ao.text:
                ao.text = ao.text.replace("/SAFESEH:NO", "").replace("/SAFESEH", "")
                if "/FORCE:MULTIPLE" not in ao.text:
                    ao.text = (ao.text.strip() + " /FORCE:MULTIPLE").strip()
            else:
                ET.SubElement(lnk, tag("AdditionalOptions")).text = "/FORCE:MULTIPLE %(AdditionalOptions)"

        root.insert(list(root).index(idg) + 1, idg64)

    # 5. Clone per-file ClCompile / CustomBuild metadata from Release|Win32 -> Release|x64
    for ig in root.findall(tag("ItemGroup")):
        for item in list(ig):
            inc = item.attrib.get("Include", "")
            base = os.path.basename(inc).lower()
            if item.tag in (tag("ClCompile"), tag("CustomBuild")):
                if base in EXCLUDE_X64_FILES:
                    ex = ET.SubElement(item, tag("ExcludedFromBuild"), {"Condition": cond_x64})
                    ex.text = "true"
                else:
                    for sub in list(item):
                        if sub.attrib.get("Condition") == cond_w32:
                            s2 = copy.deepcopy(sub)
                            s2.attrib["Condition"] = cond_x64
                            if s2.tag == tag("PreprocessorDefinitions") and s2.text:
                                s2.text = patch_preproc(s2.text, is_dll)
                            item.append(s2)
            elif item.tag == tag("Library") and x64_libs is not None:
                # Restrict existing Win32 libs to Win32 only
                if "Condition" not in item.attrib:
                    item.attrib["Condition"] = "'$(Platform)'=='Win32'"

    # 6. Add x64 Library ItemGroup for DLL projects
    if x64_libs is not None:
        ig64 = ET.SubElement(root, tag("ItemGroup"), {"Condition": "'$(Platform)'=='x64'"})
        for lp in x64_libs:
            ET.SubElement(ig64, tag("Library"), {"Include": lp})

    tree.write(full_path, encoding="utf-8", xml_declaration=True)
    print(f"Patched Release|x64: {rel_path}")

def patch_libprotobuf():
    full_path = os.path.join(SRC, r"thirdparty\protobuf-2.3.0\vsprojects\libprotobuf.vcxproj")
    txt = open(full_path, "r", encoding="utf-8").read()
    changed = False
    if "<PlatformToolset>v110_xp</PlatformToolset>" in txt:
        txt = txt.replace("<PlatformToolset>v110_xp</PlatformToolset>", "<PlatformToolset>v143</PlatformToolset>")
        changed = True
    if "_SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS" not in txt:
        txt = txt.replace("LIBPROTOBUF_EXPORTS;", "LIBPROTOBUF_EXPORTS;_SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS;")
        changed = True
    if changed:
        open(full_path, "w", encoding="utf-8").write(txt)
        print("Updated libprotobuf.vcxproj (v143 + _SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS)")
    else:
        print("libprotobuf.vcxproj already updated")

def main():
    os.makedirs(os.path.join(SRC, r"lib\public\x64"), exist_ok=True)
    patch_libprotobuf()
    for rel, out_lib in STATIC_LIB_PROJS:
        patch_vpc_project(rel, out_file=out_lib, is_dll=False)
    patch_vpc_project(r"game\client\client_ez2.vcxproj", out_file=r".\Release_mod_ez2_x64\client.dll", x64_libs=CLIENT_X64_LIBS, is_dll=True)
    patch_vpc_project(r"game\server\server_ez2.vcxproj", out_file=r".\Release_mod_ez2_x64\server.dll", x64_libs=SERVER_X64_LIBS, is_dll=True)

if __name__ == "__main__":
    main()

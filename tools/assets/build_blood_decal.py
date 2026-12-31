"""Builds only M_VDS_BloodDecal, without re-importing audio or resetting the other materials."""
import os, sys, unreal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_crash_assets as assets
assets.ensure_dir(assets.MAT_DEST)
if not assets.build_blood_decal():
    raise RuntimeError("M_VDS_BloodDecal failed to save")
unreal.log("[VDS] M_VDS_BloodDecal saved")

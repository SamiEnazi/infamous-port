"""Build and run test_vk_msaa_layout on Windows: the layouts of the multisampled images (no GPU, no window).

    python -I test_vk_msaa_layout_win.py [--out <dir>]
"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_vk_clear_load_win as cl  # noqa: E402

if __name__ == "__main__":
    cl.main("vk_msaa_layout", "PS3RECOMP_MSAA_LAYOUT", "PS3RECOMP_MSAA_OWNREAD", ("0", "1", "2"))

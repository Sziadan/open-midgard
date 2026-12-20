"""Rebuild the four Vulkan SMAA modules from their HLSL entry points."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "src/render3d"
source = root / "shaders/vulkan_post_smaa.hlsl"
lines = ["#pragma once", "", "#include <cstddef>", "#include <cstdint>", ""]
with tempfile.TemporaryDirectory() as work:
    module = Path(work) / "smaa.spv"
    for stage, entry, suffix in [
        ("vert", "VSMainPost", "Vs"),
        ("frag", "PSMainSMAAEdge", "EdgePs"),
        ("frag", "PSMainSMAABlendWeight", "BlendWeightPs"),
        ("frag", "PSMainSMAANeighborhood", "NeighborhoodPs"),
    ]:
        subprocess.run(["glslangValidator", "-V", "-D", "-S", stage, "-e", entry,
                        "-Os", source, "-o", module], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.0", module], check=True)
        data = module.read_bytes()
        name = f"kVulkanPostSmaa{suffix}Spirv"
        lines.append(f"static const uint8_t {name}[] = {{")
        for i in range(0, len(data), 12):
            lines.append("    " + ", ".join(f"0x{v:02X}" for v in data[i:i+12]) + ",")
        lines.extend(["};", f"static const size_t {name}Size = sizeof({name});", ""])
(root / "VulkanSmaaShaders.generated.h").write_bytes("\n".join(lines).encode())

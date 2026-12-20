"""Generate the optional Vulkan 1.1 fullscreen fragment shaders."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "src/render3d"
lines = ["#pragma once", "#include <cstdint>", ""]
with tempfile.TemporaryDirectory() as work:
    module = Path(work) / "post.spv"
    for name, source, options in [
        ("kQuadEdge", "vulkan_post_smaa.hlsl", ["-D", "-S", "frag", "-e", "PSMainSMAAEdge"]),
        ("kQuadScreen", "vulkan_post_ssao.frag", []),
    ]:
        subprocess.run(["glslangValidator", "--target-env", "vulkan1.1", "-DQUAD_TAPS",
                        "-Os", *options, root/"shaders"/source, "-o", module], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.1", module], check=True)
        data = module.read_bytes()
        lines.append(f"static const uint8_t {name}[] = {{")
        for i in range(0, len(data), 16):
            lines.append("    " + ", ".join(f"0x{v:02X}" for v in data[i:i+16]) + ",")
        lines.extend(["};", ""])
(root/"VulkanQuadShaders.generated.h").write_bytes("\n".join(lines).encode())

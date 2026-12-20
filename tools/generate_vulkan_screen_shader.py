"""Regenerate the Vulkan scene-effects module with the Vulkan SDK."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "src/render3d"
with tempfile.TemporaryDirectory() as work:
    module = Path(work) / "screen.spv"
    subprocess.run(["glslangValidator", "-V", "-Os", root/"shaders/vulkan_post_ssao.frag", "-o", module], check=True)
    subprocess.run(["spirv-val", "--target-env", "vulkan1.0", module], check=True)
    data = module.read_bytes()
lines = ["#pragma once", "#include <cstddef>", "#include <cstdint>",
         "static const uint8_t kVulkanPostSsaoPsSpirv[] = {"]
for i in range(0, len(data), 16):
    lines.append("    " + ", ".join(f"0x{v:02X}" for v in data[i:i+16]) + ",")
lines.extend(["};", "static const size_t kVulkanPostSsaoPsSpirvSize = sizeof(kVulkanPostSsaoPsSpirv);"])
(root/"VulkanSsaoShaders.generated.h").write_bytes(("\n".join(lines)+"\n").encode())

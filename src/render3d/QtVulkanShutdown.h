#pragma once

// The offscreen Qt renderer borrows the device. The native window owns
// the surface and borrows the instance. Release both borrowers first.
void FinishQtVulkanShutdown();

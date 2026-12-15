#pragma once

// Shared by the native window procedure, controllers and Qt input bridge.
// Dismissal owns the whole click, including its release over the world.
namespace contextMenuInput {
bool DismissOutside(int logicalX, int logicalY);
bool ConsumeRelease();
}

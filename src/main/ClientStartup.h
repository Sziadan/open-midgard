#pragma once

namespace ro {
enum class PointerAction { LeftDown, LeftUp, DoubleClick, RightDown, RightUp, Move, Wheel };
void DispatchClientPointer(PointerAction action, int x, int y, int delta = 0);
bool InitClientSystems();
bool RunPronteraBenchmark();
void RegisterClientArchives(bool skipBase);
void RegisterClientResources();
bool InitializeClientUiAndLua();
}

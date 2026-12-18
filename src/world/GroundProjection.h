#pragma once
class C3dGround;
struct matrix;

// CPU only. The render pass rechecks the camera and tile range after UI events.
void PrepareGroundProjection(const C3dGround& ground, const matrix& view);

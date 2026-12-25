#pragma once

void LatteOverlay_init();
void LatteOverlay_render(bool pad_view);
// draws the touch screen pointer of a gamepad playing as a GamePad over the game's picture
void LatteOverlay_renderPointer(sint32 imageX, sint32 imageY, sint32 imageWidth, sint32 imageHeight);
void LatteOverlay_updateStats(double fps, sint32 drawcalls, sint32 fastDrawcalls);

void LatteOverlay_pushNotification(const std::string& text, sint32 duration);
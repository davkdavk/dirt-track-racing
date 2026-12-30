// What the parts of the PC version need of each other.
#pragma once
#include <string>

struct SDL_Window;
union SDL_Event;

// The window and its settings (system_pc.cpp).
SDL_Window* pcOpenWindow(bool& inStep);// with OpenGL 3.3; inStep: the screen shows 60 pictures a second, as the game draws them
void pcEvents();// once a frame, before the keys and pads are read
void pcSavePicture(int width, int height);// writes a file if F12 was pressed; the finished window can be read

// Keys and pads (pad_pc.cpp).
void pcInputEvent(const SDL_Event& event);

// While something is typed, letters are letters and Enter is done.
void pcTyping(bool on);
std::string pcTyped();// since the last call; '\b' for Backspace

#pragma once

namespace sleepCheck {
enum class Request { None, Light, Deep, DeepTimer, IdleDeep };
Request readCommand();
void reportWake();
void run(Request request, const char *deviceName);
}

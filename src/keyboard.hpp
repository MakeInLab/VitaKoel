#pragma once
#include "screen.hpp"

void initKeyboard();
void closeKeyboard();
std::string showKeyboard(Input field, const std::string &value);
bool pollKeyboard(std::string &value, bool &accepted);

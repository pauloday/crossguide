#pragma once

// The Wi-Fi tile of the quick settings. The screens that need Wi-Fi join and leave by themselves; this keeps it on
// between them, until it is switched off, one of them leaves, or the reader sleeps.
namespace wifiswitch {

bool isOn();
// The switch turned it on, not a screen that is using it.
bool turnedOn();

enum class Start { Ok, NoNetwork, Failed };
// Joins the network used last in the background. NoNetwork: none is saved.
Start turnOn();
void turnOff();

}  // namespace wifiswitch

// Host test: votes_test.cpp on Buzzerboard rev 1, whose column has 24 LEDs
// and whose centre key has one LED.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/votes_rev1_test.cpp -lmbedcrypto -o /tmp/vt1 && /tmp/vt1
#define BUZZERBOARD_REV 1
#include "votes_test.cpp"

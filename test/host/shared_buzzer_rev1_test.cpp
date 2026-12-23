// Host test: shared_buzzer_test.cpp on Buzzerboard rev 1, whose ring has 4
// LEDs, one per quarter.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/shared_buzzer_rev1_test.cpp -lmbedcrypto -o /tmp/sb1 && /tmp/sb1
#define BUZZERBOARD_REV 1
#include "shared_buzzer_test.cpp"

#include "embedded.hpp"
static_assert(vanta::web::test_payloadSize == 3);
static_assert(vanta::web::test_payload[0] == 'A');
static_assert(vanta::web::test_payload[1] == ';');
static_assert(vanta::web::test_payload[2] == 'Z');
int main() { return 0; }

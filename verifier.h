#pragma once
#include "program.h"

namespace mjvm {
// Called only after structural verification of every method.
void verifyControlFlow(const Program& p);
}

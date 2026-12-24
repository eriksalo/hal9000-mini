// The mini's standing connection to HAL for its eye, open outside conversations too.
//
// Brings the eye stream (see hal_eye.h) and dashboard commands, and reports how the
// eye is doing. The other end is hal9000/backend_pipecat/hal/device/eye_link.py.
#pragma once

class HalEye;

// Start the link task and the sound detector. Later calls do nothing. Call once the
// device has booted: the address and token come from HAL's OTA reply.
void StartHalLink(HalEye* eye);

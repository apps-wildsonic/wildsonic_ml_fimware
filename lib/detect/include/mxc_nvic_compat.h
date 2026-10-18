/**
 * @file mxc_nvic_compat.h
 *
 * ai8xize-generated code (lib/detect/src/cnn.c) calls MXC_NVIC_SetVector(),
 * a naming convention from a newer MaximSDK release than the one this
 * project pins (externals/maxim/ai8x-synthesis's nested `sdk` submodule) -
 * the pinned SDK's nvic_table.h only provides the unprefixed
 * NVIC_SetVector() with the exact same signature. This is a genuine,
 * expected cross-version naming gap between the ai8xize toolchain's
 * generated-code assumptions and this project's pinned SDK version, not a
 * sign of a wrong/substitute SDK - keep this file; it is not a temporary
 * workaround to be reverted once "the real SDK" is in place (this is
 * running against the real, correct, pinned SDK already).
 *
 * Force-included project-wide (see build/max78000.core.mk) since this
 * Makefile has no simple per-directory CFLAGS mechanism - harmless
 * elsewhere, as nothing outside cnn.c calls MXC_NVIC_SetVector(). cnn.c
 * is generated ("do not edit") so the fix belongs here, not there.
 */
#ifndef LIB_DETECT_MXC_NVIC_COMPAT_H
#define LIB_DETECT_MXC_NVIC_COMPAT_H

#ifndef MXC_NVIC_SetVector
#define MXC_NVIC_SetVector(irqn, handler) NVIC_SetVector((irqn), (handler))
#endif

#endif /* LIB_DETECT_MXC_NVIC_COMPAT_H */

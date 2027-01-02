// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>

#include <volk.h>

#define VMA_ASSERT(expression)       WG_ASSERT(expression)
#define VMA_STATIC_VULKAN_FUNCTIONS  0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_STATS_STRING_ENABLED     0
#define VMA_VULKAN_VERSION           1003000

#include <vk_mem_alloc.h>
